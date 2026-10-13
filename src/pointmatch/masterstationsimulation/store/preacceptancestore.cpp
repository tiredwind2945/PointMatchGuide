#include "store/metadata/reacceptancestore.h"
#include "preacceptancestore.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include "store/metadata/storeschema.h"
namespace
{
QString text(const QDateTime& time)
{
    return time.isValid() ? time.toString(Qt::ISODateWithMs) : QString();
}
QString encode(const QVector<MasterPointRecord>& points)
{
    QJsonArray a;
    for (const auto& p : points)
        a.append(QJsonObject { { "id", p.id }, { "type", p.pointType }, { "ioa", p.ioa },
            { "number", p.masterPointNo }, { "name", p.name }, { "ratio", p.ratio },
            { "description", p.description }, { "asdu", p.asdu }, { "remark", p.remark },
            { "bayId", p.bayId }, { "bayName", p.bayName } });
    return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact));
}
PreAcceptanceRun record(QSqlQuery& q)
{
    PreAcceptanceRun r;
    r.id = q.value(0).toInt();
    r.state = q.value(1).toString();
    r.startedAt = QDateTime::fromString(q.value(2).toString(), Qt::ISODateWithMs);
    r.finishedAt = QDateTime::fromString(q.value(3).toString(), Qt::ISODateWithMs);
    r.operatorName = q.value(4).toString();
    r.channel = q.value(5).toInt();
    r.endpoint = q.value(6).toString();
    for (const auto& v : QJsonDocument::fromJson(q.value(7).toByteArray()).array())
    {
        const auto o = v.toObject();
        MasterPointRecord p;
        p.id = o["id"].toInt();
        p.pointType = o["type"].toInt();
        p.ioa = o["ioa"].toInt();
        p.masterPointNo = o["number"].toInt();
        p.name = o["name"].toString();
        p.ratio = o["ratio"].toDouble();
        p.description = o["description"].toString(); p.asdu = o["asdu"].toInt(); p.remark = o["remark"].toString();
        p.bayId = o["bayId"].toInt(); p.bayName = o["bayName"].toString();
        r.points.append(p);
    }
    r.files = QJsonDocument::fromJson(q.value(8).toByteArray()).array().toVariantList();
    for (const auto& v : QJsonDocument::fromJson(q.value(9).toByteArray()).array())
        r.validationSummary.append(v.toString());
    r.channels = QJsonDocument::fromJson(q.value(10).toByteArray()).array().toVariantList();
    r.comparisonWindowMs = q.value(11).toInt();
    r.ycTolerancePct = q.value(12).toDouble();
    return r;
}

const QMap<QString,QString>& protectionTriggers()
{static const QMap<QString,QString> definitions{{"master_simulation_basis_immutable",R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_basis_immutable BEFORE UPDATE OF id,project_id,points_json,files_json,validation_json,started_at,operator_name,channel,endpoint,channels_json,comparison_window_ms,yc_tolerance_pct ON master_simulation_run BEGIN SELECT RAISE(ABORT,'preacceptance basis is immutable'); END)SQL"},
{"master_simulation_event_no_update",R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_event_no_update BEFORE UPDATE ON master_simulation_event BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL"},
{"master_simulation_event_no_delete",R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_event_no_delete BEFORE DELETE ON master_simulation_event BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL"},
{"master_simulation_confirmation_no_update",R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_confirmation_no_update BEFORE UPDATE ON master_simulation_confirmation BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL"},
{"master_simulation_confirmation_no_delete",R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_confirmation_no_delete BEFORE DELETE ON master_simulation_confirmation BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL"}};return definitions;}
const char* columns
    = "id,state,started_at,finished_at,operator_name,channel,endpoint,points_json,files_json,validation_json,channels_json,comparison_window_ms,yc_tolerance_pct";
}
bool PreAcceptanceStore::validateProtection(const QSqlDatabase &db,QString *error)
{return StoreSchema::validateTriggers(db,protectionTriggers(),error);}
bool PreAcceptanceStore::createTables(QString *error)
{
    const QStringList statements = {
        R"SQL(CREATE TABLE IF NOT EXISTS master_simulation_run (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id INTEGER NOT NULL REFERENCES project(id),
    state TEXT NOT NULL CHECK(state IN ('RUNNING','COMPLETED','INCOMPLETE','INTERRUPTED')),
    started_at TEXT NOT NULL,
    finished_at TEXT,
    operator_name TEXT NOT NULL,
    channel INTEGER NOT NULL CHECK(channel BETWEEN 0 AND 3),
    endpoint TEXT NOT NULL,
    points_json TEXT NOT NULL,
    files_json TEXT NOT NULL,
    validation_json TEXT NOT NULL,
    channels_json TEXT NOT NULL,
    comparison_window_ms INTEGER NOT NULL CHECK(comparison_window_ms BETWEEN 10 AND 300000),
    yc_tolerance_pct REAL NOT NULL CHECK(yc_tolerance_pct BETWEEN 0 AND 10)
))SQL",
        R"SQL(CREATE TABLE IF NOT EXISTS master_simulation_event (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id INTEGER NOT NULL REFERENCES master_simulation_run(id),
    sequence INTEGER NOT NULL CHECK(sequence > 0),
    point_type INTEGER NOT NULL CHECK(point_type BETWEEN 0 AND 4),
    ioa INTEGER NOT NULL CHECK(ioa BETWEEN 0 AND 16777215),
    kind TEXT NOT NULL CHECK(kind IN ('RECEIVE','COMMAND','LIFECYCLE')),
    channel INTEGER NOT NULL CHECK(channel BETWEEN 0 AND 3),
    value TEXT NOT NULL,
    quality INTEGER NOT NULL CHECK(quality BETWEEN 0 AND 255),
    success INTEGER NOT NULL CHECK(success IN (0,1)),
    protocol_time TEXT,
    received_at TEXT NOT NULL,
    note TEXT NOT NULL,
    CHECK((kind='LIFECYCLE' AND point_type=0 AND ioa=0) OR (kind!='LIFECYCLE' AND point_type BETWEEN 1 AND 4 AND ioa>0)),
    UNIQUE(run_id, sequence)
))SQL",
        R"SQL(CREATE TABLE IF NOT EXISTS master_simulation_confirmation (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id INTEGER NOT NULL REFERENCES master_simulation_run(id),
    point_type INTEGER NOT NULL CHECK(point_type BETWEEN 1 AND 4),
    ioa INTEGER NOT NULL CHECK(ioa BETWEEN 1 AND 16777215),
    sample_sequence INTEGER,
    status TEXT NOT NULL CHECK(status IN ('PASS','FAIL','UNTESTED')),
    note TEXT NOT NULL,
    operator_name TEXT NOT NULL,
    accepted_at TEXT NOT NULL,
    FOREIGN KEY(run_id,sample_sequence) REFERENCES master_simulation_event(run_id,sequence)
))SQL",
        R"SQL(CREATE INDEX IF NOT EXISTS idx_master_simulation_confirmation ON master_simulation_confirmation(run_id,point_type,ioa,id))SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_basis_immutable BEFORE UPDATE OF id,project_id,points_json,files_json,validation_json,started_at,operator_name,channel,endpoint,channels_json,comparison_window_ms,yc_tolerance_pct ON master_simulation_run BEGIN SELECT RAISE(ABORT,'preacceptance basis is immutable'); END)SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_event_no_update BEFORE UPDATE ON master_simulation_event BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_event_no_delete BEFORE DELETE ON master_simulation_event BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_confirmation_no_update BEFORE UPDATE ON master_simulation_confirmation BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS master_simulation_confirmation_no_delete BEFORE DELETE ON master_simulation_confirmation BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END)SQL"
    };
    QSqlQuery q(m_db);
    for (const auto& s : statements)
        if (!q.exec(s))
            {if(error)*error=q.lastError().text();return false;}
    return validateProtection(m_db,error);
}
bool PreAcceptanceStore::recoverInterrupted()
{
    if(!validateProtection(m_db))return false;
    QString error;
    const auto all = runs(false, &error);
    if (!error.isEmpty()) return false;
    for (const auto& r : all)
        if (r.state == "RUNNING" && !lifecycle(r.id, "RECOVER_INTERRUPTED", QStringLiteral("系统（检测到遗留运行，记录时间非实际中断时间）"))) return false;
    QSqlQuery q(m_db);
    q.prepare("UPDATE master_simulation_run SET state='INTERRUPTED',finished_at=? WHERE state='RUNNING'");
    q.addBindValue(text(QDateTime::currentDateTimeUtc()));
    return q.exec();
}
int PreAcceptanceStore::lastSequence(int id, QString* error) const
{
    if(!validateProtection(m_db,error))return {};
    QSqlQuery q(m_db);
    q.prepare("SELECT COALESCE(MAX(sequence),0) FROM master_simulation_event WHERE run_id=?");
    q.addBindValue(id);
    if (!q.exec() || !q.next()) {
        if (error) *error = q.lastError().text();
        return 0;
    }
    return q.value(0).toInt();
}
bool PreAcceptanceStore::lifecycle(int id, const QString& action, const QString& operatorName)
{
    if(!validateProtection(m_db))return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO master_simulation_event(run_id,sequence,point_type,ioa,kind,channel,value,quality,success,received_at,note) "
              "SELECT id,(SELECT COALESCE(MAX(sequence),0)+1 FROM master_simulation_event WHERE run_id=?),0,0,'LIFECYCLE',channel,?,0,1,?,? "
              "FROM master_simulation_run WHERE id=? AND state='RUNNING'");
    q.addBindValue(id); q.addBindValue(action); q.addBindValue(text(QDateTime::currentDateTimeUtc()));
    q.addBindValue(operatorName); q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}
bool PreAcceptanceStore::resume(int id, const QString& operatorName)
{
    if(!validateProtection(m_db))return false;
    QSqlQuery q(m_db);
    q.prepare("UPDATE master_simulation_run SET state='RUNNING',finished_at=NULL WHERE id=? AND state IN ('INTERRUPTED','INCOMPLETE')");
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1 && lifecycle(id, "RESUME", operatorName);
}
int PreAcceptanceStore::begin(const PreAcceptanceRun& r)
{
    if(!validateProtection(m_db))return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO "
              "master_simulation_run(project_id,state,started_at,operator_name,channel,endpoint,points_json,"
              "files_json,validation_json,channels_json,comparison_window_ms,yc_tolerance_pct) VALUES(1,'RUNNING',?,?,?,?,?,?,?,?,?,?)");
    q.addBindValue(text(r.startedAt));
    q.addBindValue(r.operatorName);
    q.addBindValue(r.channel);
    q.addBindValue(r.endpoint);
    q.addBindValue(encode(r.points));
    q.addBindValue(QString::fromUtf8(
        QJsonDocument(QJsonArray::fromVariantList(r.files)).toJson(QJsonDocument::Compact)));
    QJsonArray validation;
    for (const auto& v : r.validationSummary)
        validation.append(v);
    q.addBindValue(QString::fromUtf8(QJsonDocument(validation).toJson(QJsonDocument::Compact)));
    q.addBindValue(QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(r.channels)).toJson(QJsonDocument::Compact)));
    q.addBindValue(r.comparisonWindowMs);
    q.addBindValue(r.ycTolerancePct);
    return q.exec() ? q.lastInsertId().toInt() : 0;
}
bool PreAcceptanceStore::saveEvent(int runId, const PreAcceptanceEvent& e)
{
    if(!validateProtection(m_db))return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO "
              "master_simulation_event(run_id,sequence,point_type,ioa,kind,value,quality,success,protocol_"
              "time,received_at,note,channel) SELECT ?,?,?,?,?,?,?,?,?,?,?,? WHERE EXISTS(SELECT 1 FROM "
              "master_simulation_run WHERE id=? AND state='RUNNING')");
    for (const auto& v : QVariantList { runId, e.sequence, e.type, e.ioa, e.kind, e.value, int(e.quality),
             e.success, e.protocolTime.isValid() ? QVariant(text(e.protocolTime)) : QVariant(),
             text(e.receivedAt), e.note.isNull() ? QStringLiteral("") : e.note, e.channel, runId })
        q.addBindValue(v);
    return q.exec() && q.numRowsAffected() == 1;
}
bool PreAcceptanceStore::confirm(int runId, const PreAcceptanceConfirmation& c)
{
    if(!validateProtection(m_db))return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO "
              "master_simulation_confirmation(run_id,point_type,ioa,sample_sequence,status,note,operator_"
              "name,accepted_at) SELECT ?,?,?,?,?,?,?,? WHERE EXISTS(SELECT 1 FROM master_simulation_run "
              "WHERE id=? AND state='RUNNING')");
    for (const auto& v : QVariantList { runId, c.type, c.ioa,
             c.sampleSequence > 0 ? QVariant(c.sampleSequence) : QVariant(), c.status,
             c.note.isNull() ? QStringLiteral("") : c.note, c.operatorName, text(c.acceptedAt), runId })
        q.addBindValue(v);
    return q.exec() && q.numRowsAffected() == 1
        && ReacceptanceStore::recordManual(m_db,q.lastInsertId().toLongLong(),runId,c.type,c.ioa,c.status);
}
bool PreAcceptanceStore::finish(int id, const QString& state, const QString& operatorName)
{
    if(!validateProtection(m_db))return false;
    if (state != "COMPLETED" && state != "INCOMPLETE" && state != "INTERRUPTED")
        return false;
    if (!lifecycle(id, state, operatorName)) return false;
    QSqlQuery q(m_db);
    q.prepare("UPDATE master_simulation_run SET state=?,finished_at=? WHERE id=? AND state='RUNNING'");
    q.addBindValue(state);
    q.addBindValue(text(QDateTime::currentDateTimeUtc()));
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}
QVector<PreAcceptanceRun> PreAcceptanceStore::runs(bool terminalOnly, QString* error) const
{
    if(!validateProtection(m_db,error))return {};
    QVector<PreAcceptanceRun> out;
    QSqlQuery q(m_db);
    if (!q.exec(QString("SELECT ") + columns + " FROM master_simulation_run"
            + (terminalOnly ? " WHERE state!='RUNNING'" : "") + " ORDER BY id DESC"))
    {
        if (error)
            *error = q.lastError().text();
        return out;
    }
    while (q.next())
        out.append(record(q));
    return out;
}
PreAcceptanceRun PreAcceptanceStore::run(int id, QString* error) const
{
    if(!validateProtection(m_db,error))return {};
    QSqlQuery q(m_db);
    q.prepare(QString("SELECT ") + columns + " FROM master_simulation_run WHERE id=?");
    q.addBindValue(id);
    if (!q.exec())
    {
        if (error)
            *error = q.lastError().text();
        return { };
    }
    return q.next() ? record(q) : PreAcceptanceRun { };
}
QVector<PreAcceptanceEvent> PreAcceptanceStore::events(int id, QString* error) const
{
    if(!validateProtection(m_db,error))return {};
    QVector<PreAcceptanceEvent> out;
    QSqlQuery q(m_db);
    q.prepare("SELECT sequence,point_type,ioa,kind,value,quality,success,protocol_time,received_at,note,channel FROM "
              "master_simulation_event WHERE run_id=? ORDER BY sequence");
    q.addBindValue(id);
    if (!q.exec())
    {
        if (error)
            *error = q.lastError().text();
        return out;
    }
    while (q.next())
    {
        PreAcceptanceEvent e;
        e.sequence = q.value(0).toInt();
        e.type = q.value(1).toInt();
        e.ioa = q.value(2).toUInt();
        e.kind = q.value(3).toString();
        e.value = q.value(4).toString();
        e.quality = q.value(5).toUInt();
        e.success = q.value(6).toBool();
        e.protocolTime = QDateTime::fromString(q.value(7).toString(), Qt::ISODateWithMs);
        e.receivedAt = QDateTime::fromString(q.value(8).toString(), Qt::ISODateWithMs);
        e.note = q.value(9).toString();
        e.channel = q.value(10).toInt();
        out.append(e);
    }
    return out;
}
QVector<PreAcceptanceConfirmation> PreAcceptanceStore::confirmations(int id, QString* error) const
{
    if(!validateProtection(m_db,error))return {};
    QVector<PreAcceptanceConfirmation> out;
    QSqlQuery q(m_db);
    q.prepare("SELECT c.point_type,c.ioa,c.sample_sequence,c.status,c.note,c.operator_name,c.accepted_at "
              "FROM master_simulation_confirmation c WHERE c.run_id=? AND c.id=(SELECT MAX(x.id) FROM "
              "master_simulation_confirmation x WHERE x.run_id=c.run_id AND x.point_type=c.point_type AND "
              "x.ioa=c.ioa) ORDER BY c.id");
    q.addBindValue(id);
    if (!q.exec())
    {
        if (error)
            *error = q.lastError().text();
        return out;
    }
    while (q.next())
    {
        PreAcceptanceConfirmation c;
        c.type = q.value(0).toInt();
        c.ioa = q.value(1).toUInt();
        c.sampleSequence = q.value(2).toInt();
        c.status = q.value(3).toString();
        c.note = q.value(4).toString();
        c.operatorName = q.value(5).toString();
        c.acceptedAt = QDateTime::fromString(q.value(6).toString(), Qt::ISODateWithMs);
        out.append(c);
    }
    return out;
}
