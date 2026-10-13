#include "yxbatchstore.h"
#include "yxstrategystore.h"
#include "store/pointdata/mappingstore.h"
#include "store/metadata/projectdatabase.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QHash>
#include <QSqlQuery>
#include <QSqlError>
#include <functional>
#include "store/metadata/storeschema.h"

namespace {
const QMap<QString,QString>& protectionTriggers()
{
    static const QMap<QString,QString> definitions{
        {"station_yx_batch_no_update","CREATE TRIGGER station_yx_batch_no_update BEFORE UPDATE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END"},
        {"station_yx_batch_no_delete","CREATE TRIGGER station_yx_batch_no_delete BEFORE DELETE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END"}};return definitions;
}
const QStringList basisKeys{"points","channels","holdMs","timeoutMs","autoReset","sequence"};
QJsonObject firstCheckpoint(QSqlDatabase db,const QString& runId,QString* error)
{
    QSqlQuery q(db);q.prepare("SELECT snapshot_json FROM station_yx_batch WHERE run_id=? ORDER BY revision LIMIT 1");q.addBindValue(runId);
    if(!q.exec() || !q.next()){if(error)*error=q.lastError().text();return {};}
    const auto document=QJsonDocument::fromJson(q.value(0).toByteArray());
    if(!document.isObject()){if(error)*error=QStringLiteral("批次检查点损坏。");return {};}
    return document.object();
}
QVariantList auditHistory(QSqlDatabase db,const QString& runId,int revision,QString* error)
{
    QSqlQuery q(db);q.prepare("SELECT snapshot_json FROM station_yx_batch WHERE run_id=? AND revision<=? ORDER BY revision");q.addBindValue(runId);q.addBindValue(revision);
    if(!q.exec()){if(error)*error=q.lastError().text();return {};}
    QVariantList history;
    while(q.next()){
        const auto document=QJsonDocument::fromJson(q.value(0).toByteArray());
        if(!document.isObject()){if(error)*error=QStringLiteral("批次检查点损坏。");return {};}
        const auto entry=document.object();
        const auto additions=entry.value("history").toArray().toVariantList();
        if(entry.value("storageVersion").toInt()==2){
            if(entry.value("storedHistoryOffset").toInt()!=history.size()
                || entry.value("storedHistoryCount").toInt()!=history.size()+additions.size()){
                if(error)*error=QStringLiteral("批次历史检查点不连续。");return {};
            }
            history+=additions;
        }else history=additions;
    }
    return history;
}
QVariantMap restoredCheckpoint(QSqlDatabase db,QJsonObject object,bool includeHistory,QString* error)
{
    const auto runId=object.value("runId").toString();
    if(object.value("storageVersion").toInt()!=2){
        auto result=object.toVariantMap();
        if(!includeHistory){result["historyOffset"]=result.value("history").toList().size();result["history"]=QVariantList{};}
        return result;
    }
    const auto basis=firstCheckpoint(db,runId,error);
    if(basis.isEmpty())return {};
    for(const auto& key:basisKeys)if(basis.contains(key))object.insert(key,basis.value(key));
    const int count=object.value("storedHistoryCount").toInt();
    const int offset=object.value("storedHistoryOffset").toInt();
    if(offset<0 || count!=offset+object.value("history").toArray().size()){
        if(error)*error=QStringLiteral("批次历史检查点不连续。");return {};
    }
    auto result=object.toVariantMap();
    result.remove("storageVersion");result.remove("storedHistoryOffset");result.remove("storedHistoryCount");
    if(includeHistory)result["history"]=auditHistory(db,runId,object.value("revision").toInt(),error);
    else{result["history"]=QVariantList{};result["historyOffset"]=count;}
    return result;
}
QString visitHistory(QSqlDatabase db,const QString& runId,int revision,
    const QVariantList& additions,const std::function<void(const QVariantMap&)>& visitor)
{
    QString error;
    const auto basis=revision?firstCheckpoint(db,runId,&error):QJsonObject{};
    if(!error.isEmpty())return error;
    if(revision && basis.value("storageVersion").toInt()!=2){
        const auto history=auditHistory(db,runId,revision,&error);
        if(!error.isEmpty())return error;
        for(const auto& value:history)visitor(value.toMap());
    }else{
        QSqlQuery query(db);query.prepare("SELECT snapshot_json FROM station_yx_batch WHERE run_id=? AND revision<=? ORDER BY revision");
        query.addBindValue(runId);query.addBindValue(revision);
        if(!query.exec())return query.lastError().text();
        int count=0;
        while(query.next()){
            const auto document=QJsonDocument::fromJson(query.value(0).toByteArray());
            if(!document.isObject())return QStringLiteral("批次检查点损坏。");
            const auto checkpoint=document.object();const auto entries=checkpoint.value("history").toArray();
            if(checkpoint.value("storageVersion").toInt()!=2 || checkpoint.value("storedHistoryOffset").toInt()!=count
                || checkpoint.value("storedHistoryCount").toInt()!=count+entries.size())return QStringLiteral("批次历史检查点不连续。");
            for(const auto& value:entries)visitor(value.toObject().toVariantMap());
            count+=entries.size();
        }
    }
    for(const auto& value:additions)visitor(value.toMap());
    return {};
}

}
bool YxBatchStore::validateProtection(const QSqlDatabase &db,QString *error)
{return StoreSchema::validateTriggers(db,protectionTriggers(),error);}
bool YxBatchStore::createTables(QString *error)
{
    QSqlQuery q(m_db);
    const bool created=q.exec(R"SQL(CREATE TABLE IF NOT EXISTS station_yx_batch (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id TEXT NOT NULL,
    revision INTEGER NOT NULL CHECK(revision>0),
    snapshot_json TEXT NOT NULL,
    UNIQUE(run_id,revision)
))SQL")
        && q.exec("CREATE TRIGGER IF NOT EXISTS station_yx_batch_no_update BEFORE UPDATE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END")
        && q.exec("CREATE TRIGGER IF NOT EXISTS station_yx_batch_no_delete BEFORE DELETE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END");
    if(!created){if(error)*error=q.lastError().text();return false;}
    return validateProtection(m_db,error);
}
QVariantList YxBatchStore::list(const QString& directory,QString* error)
{
    if(error)error->clear();
    ProjectDatabase conn(directory,true);if(!conn.error().isEmpty()){if(error)*error=conn.error();return {};}
    if(!validateProtection(conn.database(),error))return {};
    QSqlQuery q(conn.database());
    if(!q.exec("SELECT snapshot_json FROM station_yx_batch WHERE id IN (SELECT MAX(id) FROM station_yx_batch GROUP BY run_id) ORDER BY id DESC")) {if(error)*error=q.lastError().text();return {};}
    QVariantList rows;
    while(q.next()) {
        const auto json=QJsonDocument::fromJson(q.value(0).toByteArray());
        if(!json.isObject()){if(error)*error=QStringLiteral("批次检查点损坏。");return {};}
        const auto s=restoredCheckpoint(conn.database(),json.object(),false,error);if(s.isEmpty())return {};int passed=0;
        for(const auto& r:s.value("results").toList())if(r.toMap().value("state")=="PASS")++passed;
        const auto id=s.value("runId").toString();
        QString detail=QStringLiteral("原批次 %1 点；保持 %2 ms，超时 %3 ms。")
            .arg(s.value("points").toList().size()).arg(s.value("holdMs").toInt()).arg(s.value("timeoutMs").toInt());
        const auto settings=s.value("autoReset").toMap();
        if(!settings.isEmpty())detail+=QStringLiteral("自然复归延时 %1 ms，容差 ±%2 ms，通道时差 %3 ms。")
            .arg(settings.value("delayMs").toInt()).arg(settings.value("toleranceMs").toInt()).arg(settings.value("skewMs").toInt());
        if(!s.value("sequence").toMap().isEmpty())detail+=QStringLiteral("继验先重建上次已验证全点状态，再继续剩余点及最终全点校核。遥测偏移 %1，绝对容差 %2（104 工程值单位）。")
            .arg(s.value("sequence").toMap().value("offset").toDouble()).arg(s.value("sequence").toMap().value("tolerance").toDouble());
        rows.append(QVariantMap{{"detail",detail},{"runId",id},{"state",s.value("state")},{"label",QStringLiteral("%1 · %2 · %3/%4 通过 · %5 · %6")
            .arg(s.value("updatedAt").toString(),!s.value("sequence").toMap().isEmpty()?(s.value("sequence").toMap().value("kind")=="COMM"?QStringLiteral("通讯中断"):s.value("sequence").toMap().value("kind")=="YX"?QStringLiteral("全点遥信"):QStringLiteral("遥测自动")):!s.value("points").toList().value(0).toMap().value("composite").toMap().isEmpty()?QStringLiteral("合成逻辑"):s.value("autoReset").toMap().isEmpty()?QStringLiteral("0→1→0"):QStringLiteral("自动复归"))
            .arg(passed).arg(s.value("points").toList().size()).arg(s.value("state").toString(),id.left(8))}});
    }
    return rows;
}
QVariantMap YxBatchStore::read(const QString& directory,const QString& runId,QString* error,bool includeHistory)
{
    if(error)error->clear();
    ProjectDatabase conn(directory,true);if(!conn.error().isEmpty()){if(error)*error=conn.error();return {};}
    if(!validateProtection(conn.database(),error))return {};
    QSqlQuery q(conn.database());
    q.prepare(runId.isEmpty()?"SELECT snapshot_json FROM station_yx_batch ORDER BY id DESC LIMIT 1"
        :"SELECT snapshot_json FROM station_yx_batch WHERE run_id=? ORDER BY revision DESC LIMIT 1");
    if(!runId.isEmpty())q.addBindValue(runId);
    if(!q.exec()){if(error)*error=q.lastError().text();return {};}
    if(!q.next()){if(error)*error=QStringLiteral("未找到遥信策略批次。");return {};}
    const auto json=QJsonDocument::fromJson(q.value(0).toByteArray());
    if(!json.isObject()){if(error)*error=QStringLiteral("批次检查点损坏。");return {};}
    return restoredCheckpoint(conn.database(),json.object(),includeHistory,error);
}
QString YxBatchStore::save(const QString& directory,const QVariantMap& batch,const QVariantMap& point)
{
    ProjectDatabase conn(directory,false);if(!conn.error().isEmpty())return conn.error();
    QString protectionError;if(!validateProtection(conn.database(),&protectionError))return protectionError;
    auto db=conn.database();QSqlQuery transaction(db);
    // Acquire the writer reservation before reading the prior revision. A deferred transaction
    // cannot wait when upgrading its read snapshot while another SQLite writer owns the lock.
    if(!transaction.exec("BEGIN IMMEDIATE"))return transaction.lastError().text();
    QSqlQuery q(db);q.prepare("SELECT snapshot_json,revision FROM station_yx_batch WHERE run_id=? ORDER BY revision DESC LIMIT 1");q.addBindValue(batch.value("runId"));
    if(!q.exec())return q.lastError().text();
    int revision=0;QJsonObject prior;
    if(q.next()){revision=q.value(1).toInt();prior=QJsonDocument::fromJson(q.value(0).toByteArray()).object();}
    if(batch.value("runId").toString().isEmpty() || batch.value("revision").toInt()<1
        || (batch.value("revision").toInt()!=revision && batch.value("revision").toInt()!=revision+1))
        return QStringLiteral("批次修订必须连续递增。");
    const auto basis=revision?firstCheckpoint(db,batch.value("runId").toString(),&protectionError):QJsonObject{};
    if(!protectionError.isEmpty())return protectionError;
    for(const auto& key:basisKeys)if(revision && basis.value(key)!=(batch.contains(key)?QJsonValue::fromVariant(batch.value(key)):QJsonValue(QJsonValue::Undefined)))return QStringLiteral("批次冻结依据不可改变。");
    const bool replay=revision==batch.value("revision").toInt();
    const int oldCount=prior.value("storageVersion").toInt()==2?prior.value("storedHistoryCount").toInt():prior.value("history").toArray().size();
    const int requiredOffset=replay && prior.value("storageVersion").toInt()==2?prior.value("storedHistoryOffset").toInt():oldCount;
    const int inputOffset=batch.value("historyOffset",0).toInt();
    auto additions=batch.value("history").toList();
    if(inputOffset<0 || inputOffset>requiredOffset || inputOffset+additions.size()<requiredOffset)
        return QStringLiteral("批次历史检查点不连续。");
    if(inputOffset<requiredOffset){
        // Full snapshots are accepted at the public boundary, but prior audit entries cannot change.
        const auto previous=auditHistory(db,batch.value("runId").toString(),revision,&protectionError);
        if(!protectionError.isEmpty())return protectionError;
        for(int i=inputOffset;i<requiredOffset;++i)if(previous.value(i)!=additions.value(i-inputOffset))return QStringLiteral("批次历史依据不可改变。");
        additions=additions.mid(requiredOffset-inputOffset);
    }
    auto compact=batch;compact.remove("historyOffset");compact["history"]=additions;
    compact["storageVersion"]=2;compact["storedHistoryOffset"]=requiredOffset;compact["storedHistoryCount"]=requiredOffset+additions.size();
    if(batch.value("revision").toInt()>1)for(const auto& key:basisKeys)compact.remove(key);
    const auto json=QJsonObject::fromVariantMap(compact);
    const auto bytes=QJsonDocument(json).toJson(QJsonDocument::Compact);
    if(replay){
        if(prior!=json)return QStringLiteral("批次保存版本冲突。");
        if(!point.isEmpty() && point!=batch.value("current").toMap())return QStringLiteral("批次与单点检查点不一致。");
        db.rollback();return {};
    }
    if(!point.isEmpty()) {
        if(point!=batch.value("current").toMap() || point.value("batchId")!=batch.value("runId"))return QStringLiteral("批次与单点检查点不一致。");
        const auto error=YxStrategyStore::saveInTransaction(db,point);if(!error.isEmpty())return error;
    }
    if(!batch.value("sequence").toMap().isEmpty()) {
        // 初始修订撤销旧 PASS；终态与全点结果、档案在同一事务提交。
        const auto state=batch.value("state").toString();
        if(state=="READY" || state=="COMPLETED" || state=="INTERRUPTED") {
            MappingStore mappings;mappings.setDatabase(db);
            const auto settings=batch.value("sequence").toMap();
            const QString label=settings.value("kind")=="COMM"?QStringLiteral("通讯中断"):settings.value("kind")=="YX"?QStringLiteral("全点遥信"):QStringLiteral("遥测自动");
            using Evidence=QVector<QPair<int,QString>>;
            QHash<int,Evidence> pointEvidence;Evidence sharedEvidence;
            int historyIndex=0;
            QHash<quint32,int> mappingByIoa;
            for(const auto& value:batch.value("points").toList()){const auto p=value.toMap();mappingByIoa.insert(p.value("ioa").toUInt(),p.value("mappingId").toInt());}
            const auto historyError=visitHistory(db,batch.value("runId").toString(),revision,additions,[&](const QVariantMap& checkpoint){
                auto entry=checkpoint;QHash<int,QVariantList> samplesByMapping;
                for(const auto& sample:entry.value("samples").toList()){
                    const int id=mappingByIoa.value(sample.toMap().value("ioa").toUInt());
                    if(id)samplesByMapping[id].append(sample);
                }
                entry["samples"]=QVariantList{};
                const int mappingId=entry.value("mappingId").toInt();
                const auto encode=[](const QVariantMap& row){return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(row)).toJson(QJsonDocument::Compact));};
                if(mappingId)pointEvidence[mappingId].append({historyIndex,encode(entry)});
                else sharedEvidence.append({historyIndex,encode(entry)});
                for(auto it=samplesByMapping.cbegin();it!=samplesByMapping.cend();++it){auto perPoint=entry;perPoint["samples"]=it.value();pointEvidence[it.key()].append({historyIndex,encode(perPoint)});}
                ++historyIndex;
            });
            if(!historyError.isEmpty())return historyError;
            for(const auto& v:batch.value("points").toList()) {
                const auto p=v.toMap();QStringList evidence;
                evidence<<QStringLiteral("%1 · 批次 %2 · %3 · 保持 %4 ms · 超时 %5 ms · 偏移 %6 · 绝对容差 %7（104 工程值单位）")
                    .arg(label,batch.value("runId").toString(),state).arg(batch.value("holdMs").toInt()).arg(batch.value("timeoutMs").toInt()).arg(settings.value("offset").toDouble()).arg(settings.value("tolerance").toDouble());
                evidence<<QStringLiteral("点号 %1 · IOA %2 · Reference %3 · 变比 %4；按策略初始化全点，依 IOA 逐点执行，最后独立全点总召。")
                    .arg(p.value("pointNo").toInt()).arg(p.value("ioa").toInt()).arg(p.value("reference").toString()).arg(p.value("ratio").toDouble());
                if(settings.value("kind")=="YX")evidence<<QStringLiteral("全点输入初始/最终均为 0；各点独立 0→1→0；本点输出取反=%1。").arg(p.value("inverted").toBool());
                for(const auto& channel:batch.value("channels").toList())evidence<<QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(channel.toMap())).toJson(QJsonDocument::Compact));
                const auto own=pointEvidence.value(p.value("mappingId").toInt());
                int commonIndex=0,ownIndex=0;
                while(commonIndex<sharedEvidence.size() || ownIndex<own.size()){
                    if(ownIndex<own.size() && (commonIndex==sharedEvidence.size() || own[ownIndex].first<=sharedEvidence[commonIndex].first)){
                        if(commonIndex<sharedEvidence.size() && own[ownIndex].first==sharedEvidence[commonIndex].first)++commonIndex;
                        evidence.append(own[ownIndex++].second);
                    }else evidence.append(sharedEvidence[commonIndex++].second);
                }
                PointAcceptanceMetadata metadata;metadata.acceptanceTime=batch.value("updatedAt").toString();metadata.acceptorName=batch.value("operator").toString();metadata.channelResults=evidence.join('\n');
                if(!mappings.updateMappingTestResult(p.value("mappingId").toInt(),state=="COMPLETED"?"PASS":"FAIL",label,QString(),0,
                    state=="COMPLETED"?QStringLiteral("初始态、逐点及最终态全部通道通过"):QStringLiteral("批次未完成：")+state,metadata,false))return QStringLiteral("全点策略结果保存失败。");
            }
        }
    }
    q.prepare("INSERT INTO station_yx_batch(run_id,revision,snapshot_json) VALUES(?,?,?)");q.addBindValue(batch.value("runId"));q.addBindValue(batch.value("revision"));q.addBindValue(bytes);
    if(!q.exec())return q.lastError().text();
    return db.commit()?QString():db.lastError().text();
}
