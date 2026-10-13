#include "yxbatchstore.h"
#include "yxstrategystore.h"
#include "store/pointdata/mappingstore.h"
#include "store/metadata/projectdatabase.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QSqlError>
#include "store/metadata/storeschema.h"

namespace {
const QMap<QString,QString>& protectionTriggers()
{
    static const QMap<QString,QString> definitions{
        {"station_yx_batch_no_update","CREATE TRIGGER station_yx_batch_no_update BEFORE UPDATE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END"},
        {"station_yx_batch_no_delete","CREATE TRIGGER station_yx_batch_no_delete BEFORE DELETE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END"}};return definitions;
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
        const auto s=json.object().toVariantMap();int passed=0;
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
QVariantMap YxBatchStore::read(const QString& directory,const QString& runId,QString* error)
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
    return json.object().toVariantMap();
}
QString YxBatchStore::save(const QString& directory,const QVariantMap& batch,const QVariantMap& point)
{
    ProjectDatabase conn(directory,false);if(!conn.error().isEmpty())return conn.error();
    QString protectionError;if(!validateProtection(conn.database(),&protectionError))return protectionError;
    auto db=conn.database();if(!db.transaction())return db.lastError().text();
    const auto json=QJsonObject::fromVariantMap(batch);
    const auto bytes=QJsonDocument(json).toJson(QJsonDocument::Compact);
    QSqlQuery q(db);q.prepare("SELECT snapshot_json,revision FROM station_yx_batch WHERE run_id=? ORDER BY revision DESC LIMIT 1");q.addBindValue(batch.value("runId"));
    if(!q.exec())return q.lastError().text();
    int revision=0;
    if(q.next()) {
        revision=q.value(1).toInt();
        if(revision==batch.value("revision").toInt()) {
            if(q.value(0).toByteArray()!=bytes)return QStringLiteral("批次保存版本冲突。");
            // 同一批次修订只能重放其原单点，禁止借重试写入不相关记录。
            if(!point.isEmpty() && point!=batch.value("current").toMap())return QStringLiteral("批次与单点检查点不一致。");
            db.rollback();return {};
        }
        const auto prior=QJsonDocument::fromJson(q.value(0).toByteArray()).object();
        for(const auto& key:{"points","channels","holdMs","timeoutMs","autoReset","sequence"})
            if(prior.value(key)!=json.value(key))return QStringLiteral("批次冻结依据不可改变。");
    }
    if(batch.value("runId").toString().isEmpty() || batch.value("revision").toInt()!=revision+1)
        return QStringLiteral("批次修订必须连续递增。");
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
            for(const auto& v:batch.value("points").toList()) {
                const auto p=v.toMap();QStringList evidence;
                evidence<<QStringLiteral("%1 · 批次 %2 · %3 · 保持 %4 ms · 超时 %5 ms · 偏移 %6 · 绝对容差 %7（104 工程值单位）")
                    .arg(label,batch.value("runId").toString(),state).arg(batch.value("holdMs").toInt()).arg(batch.value("timeoutMs").toInt()).arg(settings.value("offset").toDouble()).arg(settings.value("tolerance").toDouble());
                evidence<<QStringLiteral("点号 %1 · IOA %2 · Reference %3 · 变比 %4；按策略初始化全点，依 IOA 逐点执行，最后独立全点总召。")
                    .arg(p.value("pointNo").toInt()).arg(p.value("ioa").toInt()).arg(p.value("reference").toString()).arg(p.value("ratio").toDouble());
                if(settings.value("kind")=="YX")evidence<<QStringLiteral("全点输入初始/最终均为 0；各点独立 0→1→0；本点输出取反=%1。").arg(p.value("inverted").toBool());
                for(const auto& channel:batch.value("channels").toList())evidence<<QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(channel.toMap())).toJson(QJsonDocument::Compact));
                for(const auto& h:batch.value("history").toList()) {
                    auto entry=h.toMap();QVariantList samples;
                    for(const auto& sample:entry.value("samples").toList())if(sample.toMap().value("ioa")==p.value("ioa"))samples.append(sample);
                    entry["samples"]=samples;evidence<<QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(entry)).toJson(QJsonDocument::Compact));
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
