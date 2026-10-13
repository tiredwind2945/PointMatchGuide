#include "masterstationpointmatchstore.h"
#include "store/metadata/storeschema.h"

#include <QDebug>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QTimeZone>
#include <QRegularExpression>
#include <QMap>
#include <limits>

namespace {
QDateTime utcDateTime(const QVariant &value)
{
    auto text = value.toString();
    if (text.isEmpty()) return {};
    static const QRegularExpression offset(QStringLiteral("[+-]\\d{2}:?\\d{2}$"));
    // Parse a bare SQLite timestamp as UTC before any local DST normalization.
    if (!text.endsWith(QLatin1Char('Z'), Qt::CaseInsensitive) && !offset.match(text).hasMatch())
        text += QLatin1Char('Z');
    return QDateTime::fromString(text, Qt::ISODateWithMs).toUTC();
}
const QVector<StoreSchema::TableColumns> &requiredTables()
{
    static const QVector<StoreSchema::TableColumns> tables{
        {"master_station_child_binding", {"master_point_id","project_id","rcd_merged_member_id"}},
        {"master_station_point_match_run", {"id","project_id","started_at","finished_at","state","task_id","operator_name","basis_json"}},
        {"master_station_task_point", {"id","run_id","position","master_point_id","ioa","point_type","point_name","ied_name","reference","mapping_id","child_member_id","diagnostic"}},
        {"master_station_task_event", {"id","run_id","action","operator_name","sequence","event_timestamp","reason"}},
        {"master_station_point_match_result", {"id","run_id","project_id","sequence","retry_of_sequence","mapping_id","master_point_id","child_member_id","ioa","point_type","point_name","ied_name","reference","received_value","converted_value","quality","point_timestamp","status","reason","created_at"}}
    };
    return tables;
}
QMap<QString, QString> protectionTriggers()
{
    QMap<QString, QString> triggers;
    triggers.insert("master_station_run_basis_immutable",
        "CREATE TRIGGER master_station_run_basis_immutable BEFORE UPDATE OF id,project_id,started_at,task_id,operator_name,basis_json ON master_station_point_match_run BEGIN SELECT RAISE(ABORT,'station task basis is immutable'); END");
    triggers.insert("master_station_run_no_delete",
        "CREATE TRIGGER master_station_run_no_delete BEFORE DELETE ON master_station_point_match_run BEGIN SELECT RAISE(ABORT,'station tasks cannot be deleted'); END");
    for (const auto &table : {QStringLiteral("master_station_task_point"), QStringLiteral("master_station_task_event"), QStringLiteral("master_station_point_match_result")})
        for (const auto &operation : {QStringLiteral("UPDATE"), QStringLiteral("DELETE")}) {
            const auto name=table+"_no_"+operation.toLower();
            triggers.insert(name,QStringLiteral("CREATE TRIGGER %1 BEFORE %2 ON %3 BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END").arg(name,operation,table));
        }
    return triggers;
}
QString normalizedTrigger(QString sql)
{
    sql=sql.toUpper();
    sql.remove(QRegularExpression(QStringLiteral("\\s+")));
    sql.remove(QStringLiteral("IFNOTEXISTS"));
    while(sql.endsWith(QLatin1Char(';')))sql.chop(1);
    return sql;
}
bool checkpoint(QSqlDatabase db, const QString &name, bool success)
{
    QSqlQuery q(db);
    if (!success) q.exec("ROLLBACK TO " + name);
    return q.exec("RELEASE " + name) && success;
}
QString actor(const QString &name)
{
    return name.trimmed().isEmpty() ? QStringLiteral("本地操作员") : name;
}
MasterStationPointMatchRunStatus runStatus(const QSqlQuery &query)
{
    MasterStationPointMatchRunStatus run;
    run.id = query.value(0).toInt();
    run.projectId = query.value(1).toInt();
    run.startedAt = utcDateTime(query.value(2));
    run.finishedAt = utcDateTime(query.value(3));
    run.state = query.value(4).toString();
    run.taskId = query.value(5).toString();
    run.operatorName = query.value(6).toString();
    run.lastSequence = query.value(7).toULongLong();
    return run;
}
}

MasterStationPointMatchRunSummary summarizeMasterStationRun(const MasterStationPointMatchRunRecord &run)
{
    MasterStationPointMatchRunSummary summary;
    static_cast<MasterStationPointMatchRunStatus &>(summary) = run;
    summary.pointCount = run.points.size();
    summary.hasFrozenBasis = !run.basis.isEmpty();
    for (const auto &point : run.points)
        if (gatewayNetworkTarget(point.reference).isValid())
            summary.communicationPointIds.insert(point.masterPointId);
    return summary;
}

bool MasterStationPointMatchStore::validateSchema(const QSqlDatabase &db, QString *error)
{
    if (!StoreSchema::validateColumns(db, requiredTables(), false, error)) return false;
    const auto expected=protectionTriggers();
    QSqlQuery query(db);
    if (!query.exec("SELECT name,sql FROM sqlite_master WHERE type='trigger'")) {
        if(error)*error=query.lastError().text();
        return false;
    }
    QSet<QString> found;
    while(query.next()) {
        const auto name=query.value(0).toString();
        if(expected.contains(name) && normalizedTrigger(query.value(1).toString())==normalizedTrigger(expected.value(name))) found.insert(name);
    }
    QStringList missing;
    for(auto it=expected.cbegin();it!=expected.cend();++it)if(!found.contains(it.key()))missing.append(it.key());
    if(missing.isEmpty())return true;
    const auto message=QStringLiteral("工程数据库缺少或损坏主厂站任务保护触发器：%1。请使用当前版本新建工程。").arg(missing.join(QStringLiteral("、")));
    if(error)*error=message;else qWarning().noquote()<<message;
    return false;
}
bool MasterStationPointMatchStore::createTables(QString *error)
{
    if (!StoreSchema::validateColumns(m_db, requiredTables(), true, error)) return false;
    const QStringList statements{
        R"SQL(CREATE TABLE IF NOT EXISTS master_station_child_binding (
master_point_id INTEGER PRIMARY KEY REFERENCES master_point(id) ON DELETE CASCADE,
project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
rcd_merged_member_id INTEGER NOT NULL REFERENCES rcd_merged_member(id) ON DELETE CASCADE))SQL",
        "CREATE INDEX IF NOT EXISTS idx_master_station_child_binding_project ON master_station_child_binding(project_id)",
        R"SQL(CREATE TABLE IF NOT EXISTS master_station_point_match_run (
id INTEGER PRIMARY KEY AUTOINCREMENT,
project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
started_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
finished_at DATETIME, state VARCHAR(32) NOT NULL DEFAULT 'RUNNING',
task_id TEXT NOT NULL, operator_name TEXT NOT NULL, basis_json TEXT NOT NULL))SQL",
        "CREATE INDEX IF NOT EXISTS idx_master_station_run_project ON master_station_point_match_run(project_id, started_at)",
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_task_id ON master_station_point_match_run(task_id)",
        R"SQL(CREATE TABLE IF NOT EXISTS master_station_task_point (
id INTEGER PRIMARY KEY AUTOINCREMENT,
run_id INTEGER NOT NULL REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,
position INTEGER NOT NULL, master_point_id INTEGER NOT NULL, ioa INTEGER NOT NULL,
point_type INTEGER NOT NULL, point_name TEXT, ied_name TEXT, reference TEXT,
mapping_id INTEGER, child_member_id INTEGER, diagnostic TEXT))SQL",
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_task_point_position ON master_station_task_point(run_id, position)",
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_task_point_identity ON master_station_task_point(run_id, master_point_id)",
        R"SQL(CREATE TABLE IF NOT EXISTS master_station_task_event (
id INTEGER PRIMARY KEY AUTOINCREMENT,
run_id INTEGER NOT NULL REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,
action TEXT NOT NULL, operator_name TEXT NOT NULL, sequence INTEGER NOT NULL CHECK(sequence >= 0),
event_timestamp DATETIME NOT NULL, reason TEXT))SQL",
        "CREATE INDEX IF NOT EXISTS idx_master_station_task_event_run ON master_station_task_event(run_id, id)",
        R"SQL(CREATE TABLE IF NOT EXISTS master_station_point_match_result (
id INTEGER PRIMARY KEY AUTOINCREMENT,
run_id INTEGER NOT NULL REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,
project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
sequence INTEGER NOT NULL CHECK(sequence > 0),
retry_of_sequence INTEGER NOT NULL DEFAULT 0 CHECK(retry_of_sequence >= 0 AND retry_of_sequence < sequence),
mapping_id INTEGER, master_point_id INTEGER, child_member_id INTEGER,
ioa INTEGER NOT NULL, point_type INTEGER NOT NULL, point_name TEXT,
ied_name TEXT, reference TEXT, received_value TEXT, converted_value TEXT,
quality INTEGER NOT NULL DEFAULT 0, point_timestamp DATETIME,
status VARCHAR(32) NOT NULL, reason TEXT, created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP))SQL",
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_result_sequence ON master_station_point_match_result(run_id, sequence)",
        R"SQL(CREATE TRIGGER IF NOT EXISTS master_station_run_basis_immutable BEFORE UPDATE OF id,project_id,started_at,task_id,operator_name,basis_json ON master_station_point_match_run BEGIN SELECT RAISE(ABORT,'station task basis is immutable'); END)SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS master_station_run_no_delete BEFORE DELETE ON master_station_point_match_run BEGIN SELECT RAISE(ABORT,'station tasks cannot be deleted'); END)SQL"
    };
    QSqlQuery q(m_db);
    for (const auto &statement : statements)
        if (!StoreSchema::execute(q, statement, error)) return false;
    for (const auto &table : {QStringLiteral("master_station_task_point"), QStringLiteral("master_station_task_event"), QStringLiteral("master_station_point_match_result")}) {
        for (const auto &operation : {QStringLiteral("UPDATE"), QStringLiteral("DELETE")}) {
            const auto statement = QStringLiteral("CREATE TRIGGER IF NOT EXISTS %1_no_%2 BEFORE %3 ON %1 BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END")
                .arg(table, operation.toLower(), operation);
            if (!StoreSchema::execute(q, statement, error)) return false;
        }
    }
    return validateSchema(m_db,error);
}

QHash<int, int> MasterStationPointMatchStore::loadChildBindings(int projectId, QString *error) const
{
    QHash<int, int> bindings;
    QSqlQuery query(m_db);
    query.prepare("SELECT master_point_id,rcd_merged_member_id "
                  "FROM master_station_child_binding WHERE project_id=?");
    query.addBindValue(projectId);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return bindings;
    }
    while (query.next())
        bindings.insert(query.value(0).toInt(), query.value(1).toInt());
    return bindings;
}

bool MasterStationPointMatchStore::selectChild(int projectId, int masterPointId, int memberId)
{
    if (projectId <= 0 || masterPointId <= 0 || memberId < 0)
        return false;
    if (memberId == 0) {
        QSqlQuery remove(m_db);
        remove.prepare("DELETE FROM master_station_child_binding WHERE project_id=? AND master_point_id=?");
        remove.addBindValue(projectId);
        remove.addBindValue(masterPointId);
        return remove.exec();
    }
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO master_station_child_binding"
                  "(master_point_id,project_id,rcd_merged_member_id) "
                  "SELECT mp.id,mp.project_id,mm.id FROM master_point mp,rcd_merged_member mm "
                  "WHERE mp.id=? AND mp.project_id=? AND mm.id=? AND mm.project_id=mp.project_id "
                  "AND (NOT EXISTS (SELECT 1 FROM point_mapping pm WHERE pm.master_point_id=mp.id) "
                  "OR EXISTS (SELECT 1 FROM point_mapping pm WHERE pm.master_point_id=mp.id "
                  "AND pm.rcd_point_id=mm.rcd_point_id)) "
                  "ON CONFLICT(master_point_id) DO UPDATE SET "
                  "rcd_merged_member_id=excluded.rcd_merged_member_id");
    query.addBindValue(masterPointId);
    query.addBindValue(projectId);
    query.addBindValue(memberId);
    return query.exec() && query.numRowsAffected() == 1;
}

int MasterStationPointMatchStore::beginRun(int projectId, const QJsonObject &basis,
    const QVector<MasterStationTaskPoint> &points, const QString &operatorName)
{
    if (projectId <= 0 || !validateSchema(m_db)) return 0;
    QSqlQuery q(m_db);
    if (!q.exec("SAVEPOINT station_begin")) return 0;
    q.prepare("INSERT INTO master_station_point_match_run(project_id,task_id,operator_name,basis_json) VALUES(?,?,?,?)");
    q.addBindValue(projectId);
    q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
    q.addBindValue(actor(operatorName));
    q.addBindValue(QString::fromUtf8(QJsonDocument(basis).toJson(QJsonDocument::Compact)));
    bool ok = q.exec();
    const int runId = ok ? q.lastInsertId().toInt() : 0;
    QSet<int> identities;
    for (int i = 0; ok && i < points.size(); ++i) {
        const auto &p = points[i];
        if (p.masterPointId <= 0 || identities.contains(p.masterPointId)) { ok = false; break; }
        identities.insert(p.masterPointId);
        q.prepare("INSERT INTO master_station_task_point(run_id,position,master_point_id,ioa,point_type,point_name,ied_name,reference,mapping_id,child_member_id,diagnostic) VALUES(?,?,?,?,?,?,?,?,?,?,?)");
        q.addBindValue(runId); q.addBindValue(i); q.addBindValue(p.masterPointId);
        q.addBindValue(p.ioa); q.addBindValue(p.pointType); q.addBindValue(p.pointName);
        q.addBindValue(p.iedName); q.addBindValue(p.reference); q.addBindValue(p.mappingId);
        q.addBindValue(p.childMemberId); q.addBindValue(p.diagnostic);
        ok = q.exec();
    }
    if (ok) ok = appendEvent(runId, {"START", actor(operatorName), 0, QDateTime::currentDateTimeUtc(), {}});
    return checkpoint(m_db, "station_begin", ok) ? runId : 0;
}

bool MasterStationPointMatchStore::appendEvent(int runId, const MasterStationTaskEvent &event)
{
    if (runId <= 0 || event.action.trimmed().isEmpty() || event.operatorName.trimmed().isEmpty()
        || !event.timestamp.isValid() || event.sequence > quint64(std::numeric_limits<qint64>::max())) return false;
    if (!validateSchema(m_db)) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO master_station_task_event(run_id,action,operator_name,sequence,event_timestamp,reason) SELECT id,?,?,?,?,? FROM master_station_point_match_run WHERE id=? AND ?<=(SELECT COALESCE(MAX(sequence),0) FROM master_station_point_match_result WHERE run_id=?)");
    q.addBindValue(event.action); q.addBindValue(event.operatorName);
    q.addBindValue(static_cast<qint64>(event.sequence));
    q.addBindValue(event.timestamp.toUTC().toString(Qt::ISODateWithMs)); q.addBindValue(event.reason);
    q.addBindValue(runId);
    // SQLite scalar comparisons have no column affinity; unsigned QVariant values can bind as text.
    // The checked SQLite range allows a signed numeric binding for both the record and this guard.
    q.addBindValue(static_cast<qint64>(event.sequence));
    q.addBindValue(runId);
    return q.exec() && q.numRowsAffected() == 1;
}

bool MasterStationPointMatchStore::resumeRun(int runId, const QJsonObject &basis,
    const QString &operatorName, QString *error)
{
    const auto run = loadRun(runId, error);
    if (!run.isValid()) { if(error && error->isEmpty()) *error = QStringLiteral("未找到可继验任务。"); return false; }
    if (run.state != "INTERRUPTED" && run.state != "STOPPED" && run.state != "INCOMPLETE" && run.state != "PERSISTENCE_FAILED") {
        if(error) *error = QStringLiteral("只能继续已中断或尚未完成的任务。"); return false;
    }
    if (run.basis != basis || run.points.isEmpty()) {
        if(error) *error = QStringLiteral("工程文件、映射、子信号、IED 或通道依据已变化，不能继验；请新建任务。"); return false;
    }
    QSqlQuery q(m_db);
    if (!q.exec("SAVEPOINT station_resume")) return false;
    q.prepare("UPDATE master_station_point_match_run SET state='RUNNING',finished_at=NULL WHERE id=? AND state=?");
    q.addBindValue(runId); q.addBindValue(run.state);
    bool ok = q.exec() && q.numRowsAffected() == 1;
    if (ok) ok = appendEvent(runId, {"RESUME", actor(operatorName), run.lastSequence, QDateTime::currentDateTimeUtc(), {}});
    return checkpoint(m_db, "station_resume", ok);
}

bool MasterStationPointMatchStore::finishRun(int runId, const QString &state, const QString &operatorName)
{
    if (runId <= 0 || !QStringList{"STOPPED","INTERRUPTED","COMPLETED","INCOMPLETE","PERSISTENCE_FAILED"}.contains(state)) return false;
    const auto run = loadRunStatus(runId);
    if (!run.isValid() || run.state != "RUNNING") return false;
    QSqlQuery q(m_db);
    if (!q.exec("SAVEPOINT station_finish")) return false;
    q.prepare("UPDATE master_station_point_match_run SET state=?,finished_at=CURRENT_TIMESTAMP WHERE id=? AND state='RUNNING'");
    q.addBindValue(state); q.addBindValue(runId);
    bool ok = q.exec() && q.numRowsAffected() == 1;
    if (ok) ok = appendEvent(runId, {state, operatorName.trimmed().isEmpty() ? run.operatorName : operatorName, run.lastSequence, QDateTime::currentDateTimeUtc(), {}});
    return checkpoint(m_db, "station_finish", ok);
}

bool MasterStationPointMatchStore::saveResult(int runId, int projectId,
    const MasterStationPointMatchResult &result)
{
    if (runId <= 0 || projectId <= 0 || !result.sequence
        || result.sequence > quint64(std::numeric_limits<qint64>::max())
        || result.retryOfSequence >= result.sequence
        || (result.status == "OUT_OF_SCOPE" && result.retryOfSequence)) return false;
    const auto run = loadRunStatus(runId);
    if (!run.isValid() || run.projectId != projectId || run.state != "RUNNING" || result.sequence <= run.lastSequence) return false;
    // The run and frozen identities are immutable. Indexed existence checks enforce
    // the same scope contract without reparsing the basis or loading every point.
    QSqlQuery scope(m_db);
    scope.prepare("SELECT EXISTS(SELECT 1 FROM master_station_task_point WHERE run_id=?),"
                  "EXISTS(SELECT 1 FROM master_station_task_point WHERE run_id=? AND master_point_id=? AND point_type=? AND ioa=?)");
    scope.addBindValue(runId); scope.addBindValue(runId);
    scope.addBindValue(result.masterPointId); scope.addBindValue(result.pointType); scope.addBindValue(result.ioa);
    if (!scope.exec() || !scope.next()) return false;
    const bool hasFrozenPoints = scope.value(0).toBool();
    if (hasFrozenPoints && result.masterPointId <= 0) {
        if (result.retryOfSequence || !QStringList{"UNMAPPED","AMBIGUOUS","PAUSED","INVALID_VALUE","OUT_OF_SCOPE"}.contains(result.status)) return false;
    }
    if (hasFrozenPoints && result.masterPointId > 0 && !scope.value(1).toBool()
        && (result.status != "OUT_OF_SCOPE" || result.retryOfSequence)) return false;
    if (result.retryOfSequence) {
        QSqlQuery source(m_db);
        source.prepare("SELECT master_point_id,point_type,ioa FROM master_station_point_match_result WHERE run_id=? AND sequence=?");
        source.addBindValue(runId); source.addBindValue(static_cast<qint64>(result.retryOfSequence));
        if (!source.exec() || !source.next() || source.value(0).toInt() != result.masterPointId
            || source.value(1).toInt() != result.pointType || source.value(2).toUInt() != result.ioa) return false;
    }
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO master_station_point_match_result(run_id,project_id,sequence,retry_of_sequence,mapping_id,master_point_id,child_member_id,ioa,point_type,point_name,ied_name,reference,received_value,converted_value,quality,point_timestamp,status,reason) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    query.addBindValue(runId); query.addBindValue(projectId);
    query.addBindValue(static_cast<qint64>(result.sequence)); query.addBindValue(static_cast<qint64>(result.retryOfSequence));
    query.addBindValue(result.mappingId > 0 ? QVariant(result.mappingId) : QVariant());
    query.addBindValue(result.masterPointId > 0 ? QVariant(result.masterPointId) : QVariant());
    query.addBindValue(result.childMemberId > 0 ? QVariant(result.childMemberId) : QVariant());
    query.addBindValue(result.ioa); query.addBindValue(result.pointType); query.addBindValue(result.pointName);
    query.addBindValue(result.iedName); query.addBindValue(result.reference); query.addBindValue(result.receivedValue);
    query.addBindValue(result.convertedValue); query.addBindValue(result.quality); query.addBindValue(result.timestamp);
    query.addBindValue(result.status); query.addBindValue(result.reason);
    if (!query.exec()) { qWarning() << "Save station task result failed:" << query.lastError().text(); return false; }
    return true;
}

MasterStationPointMatchRunStatus MasterStationPointMatchStore::loadRunStatus(int runId, QString *error) const
{
    if (!validateSchema(m_db, error)) return {};
    QSqlQuery query(m_db);
    query.prepare("SELECT id,project_id,started_at,finished_at,state,task_id,operator_name,"
                  "(SELECT COALESCE(MAX(sequence),0) FROM master_station_point_match_result WHERE run_id=r.id) "
                  "FROM master_station_point_match_run r WHERE id=?");
    query.addBindValue(runId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return {}; }
    return query.next() ? runStatus(query) : MasterStationPointMatchRunStatus{};
}

QVector<MasterStationPointMatchRunSummary> MasterStationPointMatchStore::loadRunSummaries(int projectId, QString *error) const
{
    QVector<MasterStationPointMatchRunSummary> summaries;
    if (!validateSchema(m_db, error)) return summaries;
    QSqlQuery query(m_db);
    query.prepare("SELECT id,project_id,started_at,finished_at,state,task_id,operator_name,"
                  "(SELECT COALESCE(MAX(sequence),0) FROM master_station_point_match_result WHERE run_id=r.id),"
                  "(SELECT COUNT(*) FROM master_station_task_point WHERE run_id=r.id),basis_json<>'{}' "
                  "FROM master_station_point_match_run r WHERE project_id=? ORDER BY id DESC");
    query.addBindValue(projectId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return {}; }
    QHash<int, int> positions;
    while (query.next()) {
        MasterStationPointMatchRunSummary summary;
        static_cast<MasterStationPointMatchRunStatus &>(summary) = runStatus(query);
        summary.pointCount = query.value(8).toInt();
        summary.hasFrozenBasis = query.value(9).toBool();
        positions.insert(summary.id, summaries.size());
        summaries.append(std::move(summary));
    }
    // Ordinary point identities are not needed for the list. Retain only Gate
    // points to preserve recovery admission while their receivers are disabled.
    query.prepare("SELECT p.run_id,p.master_point_id,p.reference FROM master_station_task_point p "
                  "JOIN master_station_point_match_run r ON r.id=p.run_id "
                  "WHERE r.project_id=? AND p.reference LIKE 'Gate.LD0.%'");
    query.addBindValue(projectId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return {}; }
    while (query.next()) {
        const auto position = positions.constFind(query.value(0).toInt());
        if (position != positions.cend() && gatewayNetworkTarget(query.value(2).toString()).isValid())
            summaries[position.value()].communicationPointIds.insert(query.value(1).toInt());
    }
    return summaries;
}

MasterStationPointMatchRunRecord MasterStationPointMatchStore::loadRun(int runId, QString *error) const
{
    MasterStationPointMatchRunRecord run;
    if (!validateSchema(m_db, error)) return run;
    QSqlQuery q(m_db);
    q.prepare("SELECT id,project_id,started_at,finished_at,state,task_id,operator_name,basis_json,(SELECT COALESCE(MAX(sequence),0) FROM master_station_point_match_result WHERE run_id=r.id) FROM master_station_point_match_run r WHERE id=?");
    q.addBindValue(runId);
    if (!q.exec()) { if(error) *error = q.lastError().text(); return run; }
    if (!q.next()) return run;
    run.id=q.value(0).toInt(); run.projectId=q.value(1).toInt(); run.startedAt=utcDateTime(q.value(2));
    run.finishedAt=utcDateTime(q.value(3)); run.state=q.value(4).toString(); run.taskId=q.value(5).toString();
    run.operatorName=q.value(6).toString(); run.lastSequence=q.value(8).toULongLong();
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(q.value(7).toByteArray(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if(error) *error = QStringLiteral("任务冻结依据 JSON 无效。"); return {};
    }
    run.basis=document.object();
    q.prepare("SELECT master_point_id,ioa,point_type,point_name,ied_name,reference,mapping_id,child_member_id,diagnostic FROM master_station_task_point WHERE run_id=? ORDER BY position");
    q.addBindValue(runId);
    if (!q.exec()) { if(error) *error=q.lastError().text(); return {}; }
    while(q.next()) run.points.append({q.value(0).toInt(),q.value(1).toUInt(),q.value(2).toInt(),q.value(3).toString(),q.value(4).toString(),q.value(5).toString(),q.value(6).toInt(),q.value(7).toInt(),q.value(8).toString()});
    return run;
}
MasterStationPointMatchRunRecord MasterStationPointMatchStore::loadLatestRun(int projectId, QString *error) const
{
    if (!validateSchema(m_db,error)) return {};
    QSqlQuery q(m_db); q.prepare("SELECT MAX(id) FROM master_station_point_match_run WHERE project_id=?"); q.addBindValue(projectId);
    if(!q.exec() || !q.next()){if(error)*error=q.lastError().text();return {};}
    return loadRun(q.value(0).toInt(),error);
}
QVector<MasterStationPointMatchResult> MasterStationPointMatchStore::loadResults(int runId, QString *error) const
{
    QVector<MasterStationPointMatchResult> results;
    if (!validateSchema(m_db,error)) return results;
    QSqlQuery query(m_db);
    query.prepare("SELECT sequence,mapping_id,master_point_id,child_member_id,ioa,point_type,point_name,ied_name,reference,received_value,converted_value,quality,point_timestamp,status,reason,retry_of_sequence FROM master_station_point_match_result WHERE run_id=? ORDER BY sequence");
    query.addBindValue(runId);
    if (!query.exec()) { if(error) *error=query.lastError().text(); return results; }
    while (query.next()) {
        MasterStationPointMatchResult result;
        result.sequence=query.value(0).toULongLong(); result.mappingId=query.value(1).toInt();
        result.masterPointId=query.value(2).toInt(); result.childMemberId=query.value(3).toInt();
        result.ioa=query.value(4).toUInt(); result.pointType=query.value(5).toInt();
        result.pointName=query.value(6).toString(); result.iedName=query.value(7).toString(); result.reference=query.value(8).toString();
        result.receivedValue=query.value(9).toString(); result.convertedValue=query.value(10).toString();
        result.quality=static_cast<quint8>(query.value(11).toUInt()); result.timestamp=query.value(12).toDateTime();
        result.status=query.value(13).toString(); result.reason=query.value(14).toString(); result.retryOfSequence=query.value(15).toULongLong();
        results.append(result);
    }
    return results;
}
QVector<MasterStationPointMatchResult> MasterStationPointMatchStore::loadLatestResults(int projectId, QString *error) const
{
    const auto run=loadLatestRun(projectId,error);
    return run.isValid() ? loadResults(run.id,error) : QVector<MasterStationPointMatchResult>{};
}
QVector<MasterStationTaskEvent> MasterStationPointMatchStore::loadEvents(int runId, QString *error) const
{
    QVector<MasterStationTaskEvent> out;
    if (!validateSchema(m_db,error)) return out;
    QSqlQuery q(m_db);
    q.prepare("SELECT action,operator_name,sequence,event_timestamp,reason FROM master_station_task_event WHERE run_id=? ORDER BY id"); q.addBindValue(runId);
    if(!q.exec()){if(error)*error=q.lastError().text();return out;}
    while(q.next())out.append({q.value(0).toString(),q.value(1).toString(),q.value(2).toULongLong(),utcDateTime(q.value(3)),q.value(4).toString()});
    return out;
}
bool MasterStationPointMatchStore::recoverInterruptedRuns(int projectId, const QString &operatorName)
{
    QString error;
    if (!validateSchema(m_db, &error)) return false;
    QSqlQuery running(m_db);
    running.prepare("SELECT id,(SELECT COALESCE(MAX(sequence),0) FROM master_station_point_match_result WHERE run_id=r.id) "
                    "FROM master_station_point_match_run r WHERE project_id=? AND state='RUNNING'");
    running.addBindValue(projectId);
    if (!running.exec()) return false;
    QVector<QPair<int, quint64>> runs;
    while (running.next()) runs.append({running.value(0).toInt(), running.value(1).toULongLong()});
    running.finish();
    QSqlQuery q(m_db); if(!q.exec("SAVEPOINT station_recover"))return false;
    bool ok=true;
    for(const auto &run:runs)if(ok){
        // The actual interruption time is unknown; only the detection receives a timestamp.
        q.prepare("UPDATE master_station_point_match_run SET state='INTERRUPTED',finished_at=NULL WHERE id=? AND state='RUNNING'"); q.addBindValue(run.first);
        ok=q.exec() && q.numRowsAffected()==1;
        if(ok)ok=appendEvent(run.first,{"RECOVERED",actor(operatorName),run.second,QDateTime::currentDateTimeUtc(),QStringLiteral("检测到上次未结束任务；实际中断时间未知。")});
    }
    return checkpoint(m_db,"station_recover",ok);
}
