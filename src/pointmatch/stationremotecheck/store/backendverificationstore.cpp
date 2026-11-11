#include "backendverificationstore.h"

#include <QSqlQuery>
#include <QVariant>
#include <QSqlError>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonParseError>
#include <QMap>
#include <QSet>
#include <QRegularExpression>
#include <QUuid>
#include <functional>
#include <algorithm>
#include "store/metadata/storeschema.h"

namespace {
QJsonObject contextJson(const BackendVerificationContext &context)
{
    QJsonArray points, channels, ioas;
    for(const auto &p:context.mappings) points.append(QJsonObject{{"id",p.id},{"masterId",p.masterPointId},
        {"rcdId",p.rcdPointId},{"rcdNo",p.rcdPointNo},{"rcdType",p.rcdPointType},
        {"masterName",p.masterPointName},{"masterNo",p.masterPointNo},{"masterType",p.masterPointType},{"masterIoa",p.masterIoa},
        {"scdId",p.scdPointId},{"scdType",p.scdPointType},{"scdReference",p.scdReference},{"ied",p.iedName},
        {"negative",p.rcdNegative},{"composite",p.rcdComposite},{"rcdName",p.rcdPointName},{"rcdReference",p.rcdReference},
        {"bayId",p.bayId},{"bayName",p.bayName},{"baySource",p.baySource},{"masterBayId",p.masterBayId},{"masterBayName",p.masterBayName}});
    for(int channel:context.channels) channels.append(channel);
    for(quint32 ioa:context.expectedIoas) ioas.append(qint64(ioa));
    return {{"sourceKind",context.sourceKind},{"sourceRunId",context.sourceRunId},{"operatorName",context.operatorName},
        {"basis",context.basis},{"mappings",points},{"channels",channels},{"expectedIoas",ioas}};
}
BackendVerificationContext contextValue(const QJsonObject &json)
{
    BackendVerificationContext c; c.sourceKind=json.value("sourceKind").toString();
    c.sourceRunId=json.value("sourceRunId").toString();c.operatorName=json.value("operatorName").toString();
    c.basis=json.value("basis").toObject();
    for(const auto &v:json.value("mappings").toArray()) {const auto p=v.toObject();PointMappingRecord m;
        m.id=p.value("id").toInt();m.masterPointId=p.value("masterId").toInt();m.rcdPointId=p.value("rcdId").toInt();
        m.rcdPointNo=p.value("rcdNo").toInt();m.rcdPointType=p.value("rcdType").toInt();
        m.masterPointName=p.value("masterName").toString();m.rcdPointName=p.value("rcdName").toString();
        m.masterPointNo=p.value("masterNo").toInt();m.masterPointType=p.value("masterType").toInt();m.masterIoa=p.value("masterIoa").toInt();
        m.scdPointId=p.value("scdId").toInt();m.scdPointType=p.value("scdType").toInt();m.scdReference=p.value("scdReference").toString();
        m.iedName=p.value("ied").toString();m.rcdNegative=p.value("negative").toInt();m.rcdComposite=p.value("composite").toBool();
        m.rcdReference=p.value("rcdReference").toString();m.bayId=p.value("bayId").toInt();m.bayName=p.value("bayName").toString();
        m.baySource=p.value("baySource").toString();m.masterBayId=p.value("masterBayId").toInt();m.masterBayName=p.value("masterBayName").toString();c.mappings.append(m);}
    for(const auto &v:json.value("channels").toArray())c.channels.append(v.toInt());
    for(const auto &v:json.value("expectedIoas").toArray())c.expectedIoas.append(quint32(v.toInteger()));
    return c;
}
QString dateText(const QDateTime &value)
{
    return value.isValid() ? value.toString(Qt::ISODateWithMs) : QString();
}

QDateTime dateValue(const QVariant &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}
}

namespace {
const QStringList &tableSql()
{
    static const QStringList sql{
R"SQL(CREATE TABLE IF NOT EXISTS backend_verify_run (
id INTEGER PRIMARY KEY AUTOINCREMENT, project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
state TEXT NOT NULL DEFAULT 'RUNNING', source_file TEXT, started_at TEXT NOT NULL, finished_at TEXT,
source_kind TEXT NOT NULL DEFAULT '', source_run_id TEXT NOT NULL DEFAULT '', context_json TEXT NOT NULL DEFAULT '{}',
check_kind TEXT NOT NULL DEFAULT 'LOG', name_threshold REAL NOT NULL DEFAULT 0.5, window_seconds INTEGER NOT NULL DEFAULT 60,
tolerance_ms INTEGER NOT NULL DEFAULT 0, finish_reason TEXT NOT NULL DEFAULT '',
current_history_id INTEGER REFERENCES backend_history_revision(id), current_check_id INTEGER REFERENCES backend_check_revision(id)))SQL",
"CREATE INDEX IF NOT EXISTS idx_backend_run_project ON backend_verify_run(project_id,id)",
R"SQL(CREATE TABLE IF NOT EXISTS backend_master_yx_event (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
event_index INTEGER NOT NULL, ioa INTEGER NOT NULL, value INTEGER NOT NULL, quality INTEGER NOT NULL,
source_time TEXT, received_time TEXT NOT NULL, channel INTEGER NOT NULL DEFAULT 0, type_id INTEGER NOT NULL DEFAULT 0,
cause INTEGER NOT NULL DEFAULT 0, has_full_timestamp INTEGER NOT NULL DEFAULT 0, stage TEXT NOT NULL DEFAULT '',
capture_started_at TEXT, UNIQUE(run_id,event_index)))SQL",
R"SQL(CREATE TABLE IF NOT EXISTS backend_history_revision (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision INTEGER NOT NULL CHECK(revision>0), created_at TEXT NOT NULL, operator_name TEXT NOT NULL,
source_file TEXT NOT NULL, sha256 TEXT NOT NULL, UNIQUE(run_id,revision)))SQL",
R"SQL(CREATE TABLE IF NOT EXISTS backend_history_event (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision_id INTEGER NOT NULL REFERENCES backend_history_revision(id), event_index INTEGER NOT NULL,
seq INTEGER, level TEXT, event_time TEXT NOT NULL, station TEXT, bay TEXT, device TEXT, object TEXT NOT NULL, action TEXT,
source_line INTEGER NOT NULL DEFAULT 0, evidence_json TEXT NOT NULL DEFAULT '{}',
UNIQUE(run_id,revision_id,event_index)))SQL",
R"SQL(CREATE TABLE IF NOT EXISTS backend_check_revision (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision INTEGER NOT NULL CHECK(revision>0), history_revision_id INTEGER NOT NULL REFERENCES backend_history_revision(id),
source_event_count INTEGER NOT NULL CHECK(source_event_count>=0), created_at TEXT NOT NULL, operator_name TEXT NOT NULL,
check_kind TEXT NOT NULL, name_threshold REAL NOT NULL, window_seconds INTEGER NOT NULL, tolerance_ms INTEGER NOT NULL,
UNIQUE(run_id,revision)))SQL",
R"SQL(CREATE TABLE IF NOT EXISTS backend_verify_result (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision_id INTEGER NOT NULL REFERENCES backend_check_revision(id), result_index INTEGER NOT NULL,
mapping_id INTEGER, master_event_index INTEGER, backend_event_index INTEGER, master_name TEXT, ioa INTEGER, master_value TEXT,
source_time TEXT, received_time TEXT, backend_time TEXT, backend_station TEXT, backend_bay TEXT, backend_device TEXT,
backend_object TEXT, backend_action TEXT, status TEXT NOT NULL, note TEXT, channel INTEGER NOT NULL DEFAULT 0,
delta_ms INTEGER NOT NULL DEFAULT 0, has_delta INTEGER NOT NULL DEFAULT 0, time_quality TEXT NOT NULL DEFAULT '',
stage TEXT NOT NULL DEFAULT '', UNIQUE(run_id,revision_id,result_index)))SQL",
R"SQL(CREATE TABLE IF NOT EXISTS backend_lifecycle_event (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
action TEXT NOT NULL, state TEXT NOT NULL, operator_name TEXT NOT NULL, event_timestamp TEXT NOT NULL,
source_event_count INTEGER NOT NULL CHECK(source_event_count>=0), reason TEXT NOT NULL))SQL",
"CREATE INDEX IF NOT EXISTS idx_backend_lifecycle_run ON backend_lifecycle_event(run_id,id)"
    };
    return sql;
}
const QVector<StoreSchema::TableColumns> &requiredTables()
{
    static const QVector<StoreSchema::TableColumns> tables{
        {"backend_verify_run",{"id","project_id","state","source_file","started_at","finished_at","source_kind","source_run_id","context_json","check_kind","name_threshold","window_seconds","tolerance_ms","finish_reason","current_history_id","current_check_id"}},
        {"backend_master_yx_event",{"id","run_id","event_index","ioa","value","quality","source_time","received_time","channel","type_id","cause","has_full_timestamp","stage","capture_started_at"}},
        {"backend_history_revision",{"id","run_id","revision","created_at","operator_name","source_file","sha256"}},
        {"backend_history_event",{"id","run_id","revision_id","event_index","seq","level","event_time","station","bay","device","object","action","source_line","evidence_json"}},
        {"backend_check_revision",{"id","run_id","revision","history_revision_id","source_event_count","created_at","operator_name","check_kind","name_threshold","window_seconds","tolerance_ms"}},
        {"backend_verify_result",{"id","run_id","revision_id","result_index","mapping_id","master_event_index","backend_event_index","master_name","ioa","master_value","source_time","received_time","backend_time","backend_station","backend_bay","backend_device","backend_object","backend_action","status","note","channel","delta_ms","has_delta","time_quality","stage"}},
        {"backend_lifecycle_event",{"id","run_id","action","state","operator_name","event_timestamp","source_event_count","reason"}}
    };
    return tables;
}
QMap<QString,QString> protections()
{
    QMap<QString,QString> triggers;
    triggers.insert("backend_run_context_immutable","CREATE TRIGGER backend_run_context_immutable BEFORE UPDATE OF id,project_id,started_at,source_kind,source_run_id,context_json,check_kind ON backend_verify_run BEGIN SELECT RAISE(ABORT,'backend capture context is immutable'); END");
    triggers.insert("backend_run_no_delete","CREATE TRIGGER backend_run_no_delete BEFORE DELETE ON backend_verify_run BEGIN SELECT RAISE(ABORT,'backend runs cannot be deleted'); END");
    for(const auto &table:{QStringLiteral("backend_master_yx_event"),QStringLiteral("backend_history_revision"),QStringLiteral("backend_history_event"),QStringLiteral("backend_check_revision"),QStringLiteral("backend_verify_result"),QStringLiteral("backend_lifecycle_event")})
        for(const auto &operation:{QStringLiteral("UPDATE"),QStringLiteral("DELETE")}) {
            const auto name=table+"_no_"+operation.toLower();
            triggers.insert(name,QStringLiteral("CREATE TRIGGER %1 BEFORE %2 ON %3 BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END").arg(name,operation,table));
        }
    return triggers;
}
QString normalized(QString sql)
{
    sql=sql.toUpper();sql.remove(QRegularExpression(QStringLiteral("\\s+")));sql.remove("IFNOTEXISTS");
    while(sql.endsWith(';'))sql.chop(1);return sql;
}
bool atomic(const QSqlDatabase &db,const std::function<bool()> &operation,QString *error=nullptr)
{
    const auto name="backend_"+QUuid::createUuid().toString(QUuid::Id128);QSqlQuery q(db);
    if(!q.exec("SAVEPOINT "+name)){if(error)*error=q.lastError().text();return false;}
    const bool success=operation();
    if(!success)q.exec("ROLLBACK TO "+name);
    const bool released=q.exec("RELEASE "+name);
    if(!released && error && error->isEmpty())*error=q.lastError().text();
    return success && released;
}
QString actor(const QString &name){return name.trimmed().isEmpty()?QStringLiteral("本地操作员"):name;}
QString notNull(const QString &text){return text.isNull()?QStringLiteral(""):text;}
}

bool BackendVerificationStore::validateSchema(const QSqlDatabase &db,QString *error)
{
    if(!StoreSchema::validateColumns(db,requiredTables(),false,error))return false;
    const auto expected=protections();QSqlQuery q(db);QSet<QString> found;
    if(!q.exec("SELECT name,sql FROM sqlite_master WHERE type='trigger'")){if(error)*error=q.lastError().text();return false;}
    while(q.next()) {const auto name=q.value(0).toString();
        if(expected.contains(name) && normalized(q.value(1).toString())==normalized(expected.value(name)))found.insert(name);}
    QStringList broken;for(auto it=expected.cbegin();it!=expected.cend();++it)if(!found.contains(it.key()))broken.append(it.key());
    if(broken.isEmpty())return true;
    if(error)*error=QStringLiteral("后台全过程记录保护触发器缺失或损坏：%1。请使用当前版本新建工程。").arg(broken.join(QStringLiteral("、")));
    return false;
}
bool BackendVerificationStore::createTables(QString *error)
{
    if(!StoreSchema::validateColumns(m_db,requiredTables(),true,error))return false;
    return atomic(m_db,[&]{QSqlQuery q(m_db);
        for(const auto &sql:tableSql())if(!StoreSchema::execute(q,sql,error))return false;
        for(const auto &sql:protections()){auto create=sql;create.replace("CREATE TRIGGER ","CREATE TRIGGER IF NOT EXISTS ");if(!StoreSchema::execute(q,create,error))return false;}
        return validateSchema(m_db,error);
    });
}
bool BackendVerificationStore::appendLifecycle(int runId,const QString &action,const QString &state,const QString &reason,const QString &name,QString *error)
{
    QSqlQuery q(m_db);
    if(!q.prepare("INSERT INTO backend_lifecycle_event(run_id,action,state,operator_name,event_timestamp,source_event_count,reason) SELECT ?,?,?,?,?,COUNT(*),? FROM backend_master_yx_event WHERE run_id=?")){
        if(error)*error=q.lastError().text();return false;
    }
    q.addBindValue(runId);q.addBindValue(action);q.addBindValue(state);q.addBindValue(actor(name));
    q.addBindValue(dateText(QDateTime::currentDateTimeUtc()));q.addBindValue(notNull(reason));q.addBindValue(runId);
    if(!q.exec()){if(error)*error=q.lastError().text();return false;}
    return true;
}
int BackendVerificationStore::beginRun(int projectId,const BackendVerificationContext &context)
{
    if(!validateSchema(m_db))return -1;int id=-1;
    const bool saved=atomic(m_db,[&]{QSqlQuery q(m_db);
        q.prepare("INSERT INTO backend_verify_run(project_id,state,started_at,context_json,source_kind,source_run_id) VALUES(?,'RUNNING',?,?,?,?)");
        q.addBindValue(projectId);q.addBindValue(dateText(QDateTime::currentDateTimeUtc()));
        q.addBindValue(QString::fromUtf8(QJsonDocument(contextJson(context)).toJson(QJsonDocument::Compact)));
        q.addBindValue(notNull(context.sourceKind));q.addBindValue(notNull(context.sourceRunId));
        if(!q.exec())return false;id=q.lastInsertId().toInt();return appendLifecycle(id,"START","RUNNING","",context.operatorName);
    });return saved?id:-1;
}
bool BackendVerificationStore::appendAutomaticResult(int runId,const QString &resultJson,const QString &operatorName)
{
    return appendAutomaticResults(runId,{resultJson},operatorName);
}
bool BackendVerificationStore::appendAutomaticResults(int runId,const QVector<QString> &resultsJson,
                                                      const QString &operatorName,QString *error)
{
    if(error)error->clear();
    return atomic(m_db,[&]{
        QString metadataError;
        const auto metadata=loadMetadata(runId,&metadataError);
        if(!metadataError.isEmpty()){if(error)*error=metadataError;return false;}
        if(metadata.state!="RUNNING" || metadata.context.sourceKind!="STATION_AUTO_YX"){
            if(error)*error=QStringLiteral("自动任务状态或来源不允许追加点结果。");return false;
        }
        QSet<int> masterIds;
        for(const auto &point:metadata.context.mappings)masterIds.insert(point.masterPointId);
        // Validate the complete batch before writing any lifecycle event.
        for(const auto &json:resultsJson){
            const auto result=QJsonDocument::fromJson(json.toUtf8()).object();
            const int masterId=result.value("masterId").toInt();
            if(masterId<=0 || !masterIds.contains(masterId) || result.value("status").toString().isEmpty()){
                if(error)*error=QStringLiteral("点结果无效或不属于本轮冻结点集。");return false;
            }
        }
        if(resultsJson.isEmpty())return true;
        QSqlQuery q(m_db);
        if(!q.prepare("SELECT COUNT(*) FROM backend_master_yx_event WHERE run_id=?")){
            if(error)*error=q.lastError().text();return false;
        }
        q.addBindValue(runId);
        if(!q.exec()){if(error)*error=q.lastError().text();return false;}
        if(!q.next()){if(error)*error=QStringLiteral("无法确定采集证据数量。");return false;}
        const auto eventCount=q.value(0).toInt();
        const auto timestamp=dateText(QDateTime::currentDateTimeUtc());
        if(!q.prepare("INSERT INTO backend_lifecycle_event(run_id,action,state,operator_name,event_timestamp,source_event_count,reason) VALUES(?,?,?,?,?,?,?)")){
            if(error)*error=q.lastError().text();return false;
        }
        for(const auto &json:resultsJson){
            q.bindValue(0,runId);q.bindValue(1,QStringLiteral("AUTO_RESULT"));q.bindValue(2,QStringLiteral("RUNNING"));
            q.bindValue(3,actor(operatorName));q.bindValue(4,timestamp);
            q.bindValue(5,eventCount);q.bindValue(6,notNull(json));
            if(!q.exec()){if(error)*error=q.lastError().text();return false;}
        }
        return true;
    },error);
}
int BackendVerificationStore::beginSoeRun(int projectId,const BackendVerificationContext &context)
{
    if(!validateSchema(m_db))return -1;int id=-1;
    const bool saved=atomic(m_db,[&]{QSqlQuery q(m_db);
        q.prepare("INSERT INTO backend_verify_run(project_id,state,started_at,source_kind,source_run_id,context_json,check_kind) VALUES(?,'RUNNING',?,?,?,?,'SOE')");
        q.addBindValue(projectId);q.addBindValue(dateText(QDateTime::currentDateTimeUtc()));q.addBindValue(context.sourceKind);q.addBindValue(context.sourceRunId);
        q.addBindValue(QString::fromUtf8(QJsonDocument(contextJson(context)).toJson(QJsonDocument::Compact)));
        if(!q.exec())return false;id=q.lastInsertId().toInt();return appendLifecycle(id,"START","RUNNING","",context.operatorName);
    });return saved?id:-1;
}
bool BackendVerificationStore::matchesContext(int runId,const BackendVerificationContext &context) const
{
    const auto snapshot=loadMetadata(runId);if(!snapshot.error.isEmpty() || snapshot.checkKind!="SOE")return false;
    auto saved=contextJson(snapshot.context),current=contextJson(context);saved.remove("operatorName");current.remove("operatorName");return saved==current;
}
bool BackendVerificationStore::resumeSoeRun(int runId,const QString &name)
{
    if(!validateSchema(m_db))return false;
    return atomic(m_db,[&]{QSqlQuery q(m_db);
        q.prepare("UPDATE backend_verify_run SET state='RUNNING',finished_at=NULL,finish_reason='',current_check_id=NULL WHERE id=? AND check_kind='SOE'");q.addBindValue(runId);
        return q.exec() && q.numRowsAffected()==1 && appendLifecycle(runId,"RESUME","RUNNING","原始事件和旧核对修订保留；当前结论失效",name);
    });
}
bool BackendVerificationStore::finishCapture(int runId,bool completed,const QString &reason,const QString &name,QString *error)
{
    if(error)error->clear();
    const auto metadata=loadMetadata(runId,error);if(!metadata.error.isEmpty())return false;
    return atomic(m_db,[&]{QSqlQuery q(m_db);
        if(!q.prepare("UPDATE backend_verify_run SET state=?,finished_at=?,finish_reason=? WHERE id=? AND state='RUNNING'")){
            if(error)*error=q.lastError().text();return false;
        }
        const auto state=completed?QStringLiteral("CAPTURED"):QStringLiteral("INTERRUPTED");
        q.addBindValue(state);q.addBindValue(dateText(QDateTime::currentDateTimeUtc()));q.addBindValue(notNull(reason));q.addBindValue(runId);
        if(!q.exec()){if(error)*error=q.lastError().text();return false;}
        if(q.numRowsAffected()!=1){if(error)*error=QStringLiteral("采集轮次状态不允许结束。");return false;}
        return appendLifecycle(runId,completed?"CAPTURE_COMPLETE":"INTERRUPT",state,reason,name.isEmpty()?metadata.context.operatorName:name,error);
    },error);
}
bool BackendVerificationStore::finishRun(int runId)
{
    if(!validateSchema(m_db))return false;
    const auto metadata=loadMetadata(runId);if(!metadata.error.isEmpty())return false;
    return atomic(m_db,[&]{QSqlQuery q(m_db);q.prepare("UPDATE backend_verify_run SET state='CAPTURED',finished_at=? WHERE id=?");
        q.addBindValue(dateText(QDateTime::currentDateTimeUtc()));q.addBindValue(runId);
        return q.exec() && q.numRowsAffected()==1 && appendLifecycle(runId,"CAPTURE_COMPLETE","CAPTURED","",metadata.context.operatorName);
    });
}
bool BackendVerificationStore::appendMasterEvent(int runId,const MasterStationYxEvent &event)
{
    return appendMasterEvents(runId, {event});
}
bool BackendVerificationStore::appendMasterEvents(int runId,const QVector<MasterStationYxEvent> &events,QString *error)
{
    if(error)error->clear();
    if(!validateSchema(m_db,error))return false;
    return atomic(m_db,[&]{
        QSqlQuery q(m_db);
        if(!q.prepare("SELECT COALESCE(MAX(event_index),-1)+1 FROM backend_master_yx_event WHERE run_id=?")){
            if(error)*error=q.lastError().text();return false;
        }
        q.addBindValue(runId);
        if(!q.exec()){if(error)*error=q.lastError().text();return false;}
        if(!q.next()){if(error)*error=QStringLiteral("无法确定采集证据序号。");return false;}
        int next=q.value(0).toInt();
        if(!q.prepare("INSERT INTO backend_master_yx_event(run_id,event_index,ioa,value,quality,source_time,received_time,channel,type_id,cause,has_full_timestamp,stage,capture_started_at) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)")){
            if(error)*error=q.lastError().text();return false;
        }
        for(const auto &event:events){
            q.bindValue(0,runId);q.bindValue(1,next++);q.bindValue(2,event.ioa);q.bindValue(3,event.value?1:0);
            q.bindValue(4,event.quality);q.bindValue(5,dateText(event.sourceTime));q.bindValue(6,dateText(event.receivedTime));
            q.bindValue(7,event.channel);q.bindValue(8,event.typeId);q.bindValue(9,event.cause);q.bindValue(10,event.hasFullTimestamp?1:0);
            q.bindValue(11,notNull(event.stage));q.bindValue(12,dateText(event.captureStartedAt));
            if(!q.exec()){if(error)*error=q.lastError().text();return false;}
        }
        return true;
    },error);
}
bool BackendVerificationStore::replaceHistoryEvents(int runId,const QVector<BackendHistoryEventRecord> &events,
    const QString &file,bool invalidateResults,const QString &sha256,const QString &name)
{
    Q_UNUSED(invalidateResults);
    if(!validateSchema(m_db))return false;
    const auto metadata=loadMetadata(runId);if(!metadata.error.isEmpty())return false;
    return atomic(m_db,[&]{QSqlQuery rev(m_db);
        rev.prepare("INSERT INTO backend_history_revision(run_id,revision,created_at,operator_name,source_file,sha256) SELECT ?,COALESCE(MAX(revision),0)+1,?,?,?,? FROM backend_history_revision WHERE run_id=?");
        rev.addBindValue(runId);rev.addBindValue(dateText(QDateTime::currentDateTimeUtc()));rev.addBindValue(actor(name.isEmpty()?metadata.context.operatorName:name));
        rev.addBindValue(notNull(file));rev.addBindValue(notNull(sha256));rev.addBindValue(runId);if(!rev.exec())return false;
        const int id=rev.lastInsertId().toInt();QSqlQuery q(m_db);
        q.prepare("INSERT INTO backend_history_event(run_id,revision_id,event_index,seq,level,event_time,station,bay,device,object,action,source_line,evidence_json) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)");
        for(int i=0;i<events.size();++i){const auto &e=events[i];q.bindValue(0,runId);q.bindValue(1,id);q.bindValue(2,i);q.bindValue(3,e.seq);
            q.bindValue(4,e.level);q.bindValue(5,dateText(e.time));q.bindValue(6,e.station);q.bindValue(7,e.bay);q.bindValue(8,e.device);q.bindValue(9,e.object);q.bindValue(10,e.action);
            q.bindValue(11,e.sourceLine);q.bindValue(12,QString::fromUtf8(QJsonDocument(e.evidence).toJson(QJsonDocument::Compact)));if(!q.exec())return false;}
        q.prepare("UPDATE backend_verify_run SET source_file=?,state='CAPTURED',current_history_id=?,current_check_id=NULL WHERE id=?");
        q.addBindValue(file);q.addBindValue(id);q.addBindValue(runId);
        return q.exec() && q.numRowsAffected()==1 && appendLifecycle(runId,"IMPORT_LOG","CAPTURED",QStringLiteral("新增日志修订 %1，当前核对失效，旧记录保留").arg(id),name.isEmpty()?metadata.context.operatorName:name);
    });
}
bool BackendVerificationStore::replaceResults(int runId,const QVector<BackendVerifyResult> &values,
    const QString &kind,double threshold,int window,int tolerance,const QString &name)
{
    if(!validateSchema(m_db))return false;
    const auto metadata=loadMetadata(runId);if(!metadata.error.isEmpty() || metadata.historyRevisionId<=0 || metadata.checkKind!=kind)return false;
    return atomic(m_db,[&]{QSqlQuery q(m_db);
        q.prepare("INSERT INTO backend_check_revision(run_id,revision,history_revision_id,source_event_count,created_at,operator_name,check_kind,name_threshold,window_seconds,tolerance_ms) SELECT ?,COALESCE(MAX(revision),0)+1,?,(SELECT COUNT(*) FROM backend_master_yx_event WHERE run_id=?),?,?,?,?,?,? FROM backend_check_revision WHERE run_id=?");
        q.addBindValue(runId);q.addBindValue(metadata.historyRevisionId);q.addBindValue(runId);q.addBindValue(dateText(QDateTime::currentDateTimeUtc()));
        q.addBindValue(actor(name.isEmpty()?metadata.context.operatorName:name));q.addBindValue(kind);q.addBindValue(threshold);q.addBindValue(window);q.addBindValue(tolerance);q.addBindValue(runId);
        if(!q.exec())return false;const int id=q.lastInsertId().toInt();
        q.prepare("INSERT INTO backend_verify_result(run_id,revision_id,result_index,mapping_id,master_event_index,backend_event_index,master_name,ioa,master_value,source_time,received_time,backend_time,backend_station,backend_bay,backend_device,backend_object,backend_action,status,note,channel,delta_ms,has_delta,time_quality,stage) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
        for(int i=0;i<values.size();++i){const auto &r=values[i];q.bindValue(0,runId);q.bindValue(1,id);q.bindValue(2,i);q.bindValue(3,r.mappingId);q.bindValue(4,r.masterEventIndex);q.bindValue(5,r.backendEventIndex);
            q.bindValue(6,r.name);q.bindValue(7,r.ioa);q.bindValue(8,r.sent);q.bindValue(9,dateText(r.sourceTime));q.bindValue(10,dateText(r.receivedTime));q.bindValue(11,dateText(r.backendTime));
            q.bindValue(12,r.backendStation);q.bindValue(13,r.backendBay);q.bindValue(14,r.backendDevice);q.bindValue(15,r.backendObject);q.bindValue(16,r.backendAction);q.bindValue(17,r.status);q.bindValue(18,r.note);
            q.bindValue(19,r.channel);q.bindValue(20,r.deltaMs);q.bindValue(21,r.hasDelta?1:0);q.bindValue(22,notNull(r.timeQuality));q.bindValue(23,notNull(r.stage));if(!q.exec())return false;}
        q.prepare("UPDATE backend_verify_run SET state='VERIFIED',current_check_id=?,name_threshold=?,window_seconds=?,tolerance_ms=? WHERE id=?");
        q.addBindValue(id);q.addBindValue(threshold);q.addBindValue(window);q.addBindValue(tolerance);q.addBindValue(runId);
        return q.exec() && q.numRowsAffected()==1 && appendLifecycle(runId,"VERIFY","VERIFIED",QStringLiteral("新增核对修订 %1，日志修订 %2").arg(id).arg(metadata.historyRevisionId),name.isEmpty()?metadata.context.operatorName:name);
    });
}
namespace {
int lastRun(const QSqlDatabase &db,int projectId,const QString &kind,QString *error)
{
    if(!BackendVerificationStore::validateSchema(db,error))return -1;QSqlQuery q(db);
    q.prepare("SELECT id FROM backend_verify_run WHERE project_id=?"+(kind.isEmpty()?QString():QStringLiteral(" AND check_kind=?"))+" ORDER BY id DESC LIMIT 1");q.addBindValue(projectId);if(!kind.isEmpty())q.addBindValue(kind);
    if(!q.exec()){if(error)*error=q.lastError().text();return -1;}return q.next()?q.value(0).toInt():-1;
}
}
int BackendVerificationStore::latestRunId(int projectId,QString *error) const{return lastRun(m_db,projectId,{},error);}
int BackendVerificationStore::latestLogRunId(int projectId,QString *error) const{return lastRun(m_db,projectId,"LOG",error);}
int BackendVerificationStore::latestSoeRunId(int projectId,QString *error) const{return lastRun(m_db,projectId,"SOE",error);}
int BackendVerificationStore::relatedRunId(int projectId,const QString &kind,const QString &id,QString *error) const
{
    if(!validateSchema(m_db,error))return -1;QSqlQuery q(m_db);
    q.prepare("SELECT id FROM backend_verify_run WHERE project_id=? AND source_kind=? AND source_run_id=? AND check_kind='SOE' ORDER BY id DESC LIMIT 1");
    q.addBindValue(projectId);q.addBindValue(kind);q.addBindValue(id);if(!q.exec()){if(error)*error=q.lastError().text();return -1;}return q.next()?q.value(0).toInt():-1;
}
BackendVerificationSnapshot BackendVerificationStore::loadMetadata(int runId,QString *error) const
{
    BackendVerificationSnapshot s;s.runId=runId;
    if(!validateSchema(m_db,&s.error)){if(error)*error=s.error;return s;}QSqlQuery q(m_db);
    q.prepare("SELECT r.state,COALESCE(h.source_file,r.source_file),r.context_json,r.check_kind,COALESCE(c.name_threshold,r.name_threshold),COALESCE(c.window_seconds,r.window_seconds),COALESCE(c.tolerance_ms,r.tolerance_ms),r.finish_reason,r.current_history_id,r.current_check_id,h.sha256,h.id,c.id,c.history_revision_id,r.started_at,r.finished_at FROM backend_verify_run r LEFT JOIN backend_history_revision h ON h.id=r.current_history_id AND h.run_id=r.id LEFT JOIN backend_check_revision c ON c.id=r.current_check_id AND c.run_id=r.id WHERE r.id=?");q.addBindValue(runId);
    if(!q.exec())s.error=q.lastError().text();else if(!q.next())s.error=QStringLiteral("后台验证轮次不存在");
    else {
        s.state=q.value(0).toString();s.sourceFile=q.value(1).toString();s.checkKind=q.value(3).toString();
        s.nameThreshold=q.value(4).toDouble();s.windowSeconds=q.value(5).toInt();s.toleranceMs=q.value(6).toInt();s.finishReason=q.value(7).toString();
        s.historyRevisionId=q.value(8).toInt();s.checkRevisionId=q.value(9).toInt();s.sourceSha256=q.value(10).toString();
        s.startedAt=dateValue(q.value(14));s.finishedAt=dateValue(q.value(15));
        if((s.historyRevisionId>0 && q.value(11).isNull()) || (s.checkRevisionId>0 && (q.value(12).isNull() || q.value(13).toInt()!=s.historyRevisionId)))
            s.error=QStringLiteral("后台当前修订投影引用了缺失或其他轮次的证据");
        QJsonParseError parse;const auto json=QJsonDocument::fromJson(q.value(2).toString().toUtf8(),&parse);
        if(parse.error!=QJsonParseError::NoError || !json.isObject())s.error=QStringLiteral("后台验证冻结依据损坏");
        else{s.context=contextValue(json.object());s.mappings=s.context.mappings;}
    }
    if(error)*error=s.error;return s;
}
QString BackendVerificationStore::runState(int runId,QString *error) const{return loadMetadata(runId,error).state;}
QString BackendVerificationStore::sourceFile(int runId,QString *error) const{return loadMetadata(runId,error).sourceFile;}
QVector<MasterStationYxEvent> BackendVerificationStore::loadMasterEvents(int runId,QString *error) const
{
    QVector<MasterStationYxEvent> values;if(!validateSchema(m_db,error))return values;QSqlQuery q(m_db);
    q.prepare("SELECT ioa,value,quality,source_time,received_time,channel,type_id,cause,has_full_timestamp,stage,capture_started_at FROM backend_master_yx_event WHERE run_id=? ORDER BY event_index");q.addBindValue(runId);
    if(!q.exec()){if(error)*error=q.lastError().text();return values;}
    while(q.next()){MasterStationYxEvent e;e.ioa=q.value(0).toUInt();e.value=q.value(1).toBool();e.quality=quint8(q.value(2).toUInt());
        e.sourceTime=dateValue(q.value(3));e.receivedTime=dateValue(q.value(4));e.channel=q.value(5).toInt();e.typeId=q.value(6).toInt();
        e.cause=q.value(7).toInt();e.hasFullTimestamp=q.value(8).toBool();e.stage=q.value(9).toString();e.captureStartedAt=dateValue(q.value(10));values.append(e);}
    return values;
}
QVector<BackendHistoryEventRecord> BackendVerificationStore::historyEvents(int runId,int revisionId,QString *error) const
{
    QVector<BackendHistoryEventRecord> values;if(revisionId<=0)return values;QSqlQuery q(m_db);
    q.prepare("SELECT seq,level,event_time,station,bay,device,object,action,source_line,evidence_json FROM backend_history_event WHERE run_id=? AND revision_id=? ORDER BY event_index");q.addBindValue(runId);q.addBindValue(revisionId);
    if(!q.exec()){if(error)*error=q.lastError().text();return values;}
    while(q.next()){BackendHistoryEventRecord e;e.seq=q.value(0).toInt();e.level=q.value(1).toString();e.time=dateValue(q.value(2));e.station=q.value(3).toString();e.bay=q.value(4).toString();e.device=q.value(5).toString();e.object=q.value(6).toString();e.action=q.value(7).toString();
        e.sourceLine=q.value(8).toInt();e.evidence=QJsonDocument::fromJson(q.value(9).toByteArray()).object();values.append(e);}return values;
}
QVector<BackendVerifyResult> BackendVerificationStore::results(int runId,int revisionId,QString *error) const
{
    QVector<BackendVerifyResult> values;if(revisionId<=0)return values;QSqlQuery q(m_db);
    q.prepare("SELECT mapping_id,master_event_index,backend_event_index,master_name,ioa,master_value,source_time,received_time,backend_time,backend_station,backend_bay,backend_device,backend_object,backend_action,status,note,channel,delta_ms,has_delta,time_quality,stage FROM backend_verify_result WHERE run_id=? AND revision_id=? ORDER BY result_index");q.addBindValue(runId);q.addBindValue(revisionId);
    if(!q.exec()){if(error)*error=q.lastError().text();return values;}
    while(q.next()){BackendVerifyResult r;r.mappingId=q.value(0).toInt();r.masterEventIndex=q.value(1).toInt();r.backendEventIndex=q.value(2).toInt();r.name=q.value(3).toString();r.ioa=q.value(4).toInt();r.sent=q.value(5).toString();
        r.sourceTime=dateValue(q.value(6));r.receivedTime=dateValue(q.value(7));r.backendTime=dateValue(q.value(8));r.backendStation=q.value(9).toString();r.backendBay=q.value(10).toString();r.backendDevice=q.value(11).toString();
        r.backendObject=q.value(12).toString();r.backendAction=q.value(13).toString();r.status=q.value(14).toString();r.note=q.value(15).toString();r.channel=q.value(16).toInt();r.deltaMs=q.value(17).toLongLong();r.hasDelta=q.value(18).toBool();r.timeQuality=q.value(19).toString();r.stage=q.value(20).toString();values.append(r);}return values;
}
QVector<BackendHistoryEventRecord> BackendVerificationStore::loadHistoryEvents(int runId,QString *error) const
{
    auto metadata=loadMetadata(runId,error);if(!metadata.error.isEmpty())return {};return historyEvents(runId,metadata.historyRevisionId,error);
}
QVector<BackendVerifyResult> BackendVerificationStore::loadResults(int runId,QString *error) const
{
    auto metadata=loadMetadata(runId,error);if(!metadata.error.isEmpty())return {};return results(runId,metadata.checkRevisionId,error);
}
bool BackendVerificationStore::loadArchive(BackendVerificationSnapshot &s) const
{
    QSqlQuery q(m_db);q.prepare("SELECT id,revision,created_at,operator_name,source_file,sha256 FROM backend_history_revision WHERE run_id=? ORDER BY revision");q.addBindValue(s.runId);
    if(!q.exec()){s.error=q.lastError().text();return false;}
    while(q.next()){BackendHistoryRevision r;r.id=q.value(0).toInt();r.runId=s.runId;r.revision=q.value(1).toInt();r.createdAt=dateValue(q.value(2));r.operatorName=q.value(3).toString();r.sourceFile=q.value(4).toString();r.sha256=q.value(5).toString();r.events=historyEvents(s.runId,r.id,&s.error);if(!s.error.isEmpty())return false;s.historyRevisions.append(r);}
    q.prepare("SELECT id,revision,history_revision_id,source_event_count,created_at,operator_name,check_kind,name_threshold,window_seconds,tolerance_ms FROM backend_check_revision WHERE run_id=? ORDER BY revision");q.addBindValue(s.runId);
    if(!q.exec()){s.error=q.lastError().text();return false;}
    while(q.next()){BackendCheckRevision r;r.id=q.value(0).toInt();r.runId=s.runId;r.revision=q.value(1).toInt();r.historyRevisionId=q.value(2).toInt();r.sourceEventCount=q.value(3).toInt();r.createdAt=dateValue(q.value(4));r.operatorName=q.value(5).toString();r.checkKind=q.value(6).toString();r.nameThreshold=q.value(7).toDouble();r.windowSeconds=q.value(8).toInt();r.toleranceMs=q.value(9).toInt();r.results=results(s.runId,r.id,&s.error);if(!s.error.isEmpty())return false;s.checkRevisions.append(r);}
    q.prepare("SELECT id,action,state,operator_name,event_timestamp,source_event_count,reason FROM backend_lifecycle_event WHERE run_id=? ORDER BY id");q.addBindValue(s.runId);
    if(!q.exec()){s.error=q.lastError().text();return false;}
    while(q.next()){BackendLifecycleEvent e;e.id=q.value(0).toInt();e.runId=s.runId;e.action=q.value(1).toString();e.state=q.value(2).toString();e.operatorName=q.value(3).toString();e.timestamp=dateValue(q.value(4));e.sourceEventCount=q.value(5).toInt();e.reason=q.value(6).toString();s.lifecycle.append(e);}return true;
}
BackendVerificationSnapshot BackendVerificationStore::loadSnapshot(int runId,QString *error) const
{
    auto s=loadMetadata(runId);if(s.error.isEmpty())s.master=loadMasterEvents(runId,&s.error);s.allMaster=s.master;
    if(s.error.isEmpty())s.history=historyEvents(runId,s.historyRevisionId,&s.error);
    if(s.error.isEmpty())s.results=results(runId,s.checkRevisionId,&s.error);
    if(s.error.isEmpty())loadArchive(s);if(error)*error=s.error;return s;
}
BackendVerificationSnapshot BackendVerificationStore::loadHistoryRevision(int runId,int id,QString *error) const
{
    auto s=loadSnapshot(runId);if(s.error.isEmpty()){
        const auto found=std::find_if(s.historyRevisions.cbegin(),s.historyRevisions.cend(),[&](const auto &r){return r.id==id;});
        if(found==s.historyRevisions.cend())s.error=QStringLiteral("日志修订不属于此验收轮次");
        else{s.historyRevisionId=id;s.checkRevisionId=0;s.history=found->events;s.results.clear();s.sourceFile=found->sourceFile;s.sourceSha256=found->sha256;s.state="CAPTURED";}
    }if(error)*error=s.error;return s;
}
BackendVerificationSnapshot BackendVerificationStore::loadRevision(int runId,int id,QString *error) const
{
    auto s=loadSnapshot(runId);if(s.error.isEmpty()){
        const auto found=std::find_if(s.checkRevisions.cbegin(),s.checkRevisions.cend(),[&](const auto &r){return r.id==id;});
        if(found==s.checkRevisions.cend())s.error=QStringLiteral("核对修订不属于此验收轮次");
        else {
            s.checkRevisionId=id;s.historyRevisionId=found->historyRevisionId;s.results=found->results;
            s.master.resize(qMin(s.master.size(),qsizetype(found->sourceEventCount)));
            s.nameThreshold=found->nameThreshold;s.windowSeconds=found->windowSeconds;s.toleranceMs=found->toleranceMs;s.checkKind=found->checkKind;s.state="VERIFIED";
            const auto history=std::find_if(s.historyRevisions.cbegin(),s.historyRevisions.cend(),[&](const auto &r){return r.id==s.historyRevisionId;});
            if(history==s.historyRevisions.cend())s.error=QStringLiteral("历史核对引用的日志修订缺失");
            else{s.history=history->events;s.sourceFile=history->sourceFile;s.sourceSha256=history->sha256;}
        }
    }if(error)*error=s.error;return s;
}
