#include "yxstrategystore.h"
#include "store/metadata/projectdatabase.h"
#include "store/pointdata/mappingstore.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QSqlError>
#include "store/metadata/storeschema.h"

namespace {
const QMap<QString,QString>& protectionTriggers()
{
    static const QMap<QString,QString> definitions{
        {"station_yx_strategy_no_update","CREATE TRIGGER station_yx_strategy_no_update BEFORE UPDATE ON station_yx_strategy BEGIN SELECT RAISE(ABORT,'strategy audit is append-only'); END"},
        {"station_yx_strategy_no_delete","CREATE TRIGGER station_yx_strategy_no_delete BEFORE DELETE ON station_yx_strategy BEGIN SELECT RAISE(ABORT,'strategy audit is append-only'); END"}};return definitions;
}
}
bool YxStrategyStore::validateProtection(const QSqlDatabase &db,QString *error)
{return StoreSchema::validateTriggers(db,protectionTriggers(),error);}
bool YxStrategyStore::createTables(QString *error)
{
    QSqlQuery q(m_db);
    const bool created=q.exec(R"SQL(CREATE TABLE IF NOT EXISTS station_yx_strategy (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id TEXT NOT NULL,
    revision INTEGER NOT NULL CHECK(revision>0),
    mapping_id INTEGER NOT NULL,
    snapshot_json TEXT NOT NULL,
    UNIQUE(run_id,revision)
))SQL")
        && q.exec("CREATE TRIGGER IF NOT EXISTS station_yx_strategy_no_update BEFORE UPDATE ON station_yx_strategy BEGIN SELECT RAISE(ABORT,'strategy audit is append-only'); END")
        && q.exec("CREATE TRIGGER IF NOT EXISTS station_yx_strategy_no_delete BEFORE DELETE ON station_yx_strategy BEGIN SELECT RAISE(ABORT,'strategy audit is append-only'); END");
    if(!created){if(error)*error=q.lastError().text();return false;}
    return validateProtection(m_db,error);
}
QVariantMap YxStrategyStore::latest(const QString& directory,int mappingId,QString* error)
{
    if(error) error->clear();
    ProjectDatabase conn(directory,true); if(!conn.error().isEmpty()){if(error)*error=conn.error();return {};}
    if(!validateProtection(conn.database(),error))return {};
    QSqlQuery q(conn.database());q.prepare("SELECT snapshot_json FROM station_yx_strategy WHERE mapping_id=? ORDER BY id DESC LIMIT 1");q.addBindValue(mappingId);
    if(!q.exec()){if(error)*error=q.lastError().text();return {};}
    if(!q.next()) return {};
    const auto document=QJsonDocument::fromJson(q.value(0).toByteArray());
    if(!document.isObject()) {if(error)*error=QStringLiteral("策略检查点损坏，无法继验。");return {};}
    return document.object().toVariantMap();
}
QString YxStrategyStore::strategyName(const QVariantMap& snapshot)
{
    if(!snapshot.value("basis").toMap().value("composite").toMap().isEmpty())return QStringLiteral("合成逻辑");
    return snapshot.value("autoReset").toMap().isEmpty()?QStringLiteral("0→1→0"):QStringLiteral("延时自动复归");
}
QString YxStrategyStore::evidence(const QVariantMap& snapshot)
{
    const auto settings=snapshot.value("autoReset").toMap();
    QStringList rows{QStringLiteral("遥信策略 %1 · 批次 %2 · %3 · 保持 %4 ms / 超时 %5 ms")
        .arg(strategyName(snapshot),snapshot.value("runId").toString(),snapshot.value("state").toString()).arg(snapshot.value("holdMs").toInt()).arg(snapshot.value("timeoutMs").toInt())};
    if(snapshot.value("basis").toMap().value("inverted").toBool())
        rows<< (settings.isEmpty()
            ? QStringLiteral("RCD 极性：取反；MMS 输入 0→1→0，104 期望输出 1→0→1。末态输入为 0，输出为 1；阶段时刻表示输入更新，不标作输出动作/复归时间。")
            : QStringLiteral("RCD 极性：取反；初始输出 1，MMS 输入置 1 后观察输出动作 0→自然复归 1。观察期间输入保持 1；输入清理独立执行，不计入自然复归证据。"));
    const auto composite=snapshot.value("basis").toMap().value("composite").toMap();
    if(!composite.isEmpty()) {
        rows<< (composite.value("inverted").toBool()
            ? QStringLiteral("合成输出极性：取反；104 期望=NOT(根公式结果)，仅对最终输出取反，不改变参与输入及原公式。")
            : QStringLiteral("合成输出极性：正；104 期望=根公式结果。"));
        rows<<QStringLiteral("合成根：%1；完整布尔真值组合，最后清零输入；清零不代表输出必为 0。").arg(composite.value("root").toString());
        const auto formulas=composite.value("expressions").toMap();
        for(auto it=formulas.cbegin();it!=formulas.cend();++it)rows<<QStringLiteral("公式 %1=%2").arg(it.key(),it.value().toString());
        for(const auto& v:composite.value("inputs").toList()){const auto p=v.toMap();rows<<QStringLiteral("参与量 %1：%2").arg(p.value("alias").toString(),p.value("reference").toString());}
    }
    if(!snapshot.value("batchId").toString().isEmpty())rows<<QStringLiteral("所属批次：%1").arg(snapshot.value("batchId").toString());
    if(!settings.isEmpty()) {
        rows<<QStringLiteral("自然复归：预期 %1 ms，允许偏差 ±%2 ms，通道时差上限 %3 ms；输入清理不参与自然复归判定。")
            .arg(settings.value("delayMs").toInt()).arg(settings.value("toleranceMs").toInt()).arg(settings.value("skewMs").toInt());
        const auto result=snapshot.value("autoResetResult").toMap();
        rows<<QStringLiteral("自然复归结论：%1 %2").arg(result.value("status").toString(),result.value("reason").toString());
        for(const auto& v:result.value("channels").toList()) {
            const auto r=v.toMap();
            const bool protocol=r.value("timingBasis")=="PROTOCOL";
            const auto a=r.value("action").toMap(),z=r.value("reset").toMap();
            rows<<QStringLiteral("通道 %1 动作=%2；自然复归=%3；持续=%4 ms；偏差=%5 ms；计时依据=%6")
                .arg(r.value("channel").toInt()+1)
                .arg(a.isEmpty()?QStringLiteral("未收到"):a.value(protocol?"protocolTime":"receivedAt").toString(),
                     z.isEmpty()?QStringLiteral("未收到"):z.value(protocol?"protocolTime":"receivedAt").toString(),
                     r.contains("durationMs")?r.value("durationMs").toString():QStringLiteral("未完成"),
                     r.contains("deviationMs")?r.value("deviationMs").toString():QStringLiteral("未完成"),
                     protocol?QStringLiteral("协议时标"):QStringLiteral("本机单调时钟（含传输延迟）"));
        }
        if(result.contains("actionSkewMs"))rows<<QStringLiteral("通道动作时差=%1 ms，复归时差=%2 ms，依据=%3")
            .arg(result.value("actionSkewMs").toString(),result.value("resetSkewMs").toString(),result.value("skewBasis").toString());
        const auto cleanup=snapshot.value("cleanup").toMap();
        rows<<QStringLiteral("独立输入清理：%1 请求=%2 结算=%3")
            .arg(cleanup.isEmpty()?QStringLiteral("未执行，须确认现场输入状态"):cleanup.value("status").toString(),cleanup.value("requestedAt").toString(),cleanup.value("settledAt").toString());
    }
    for(const auto& v:snapshot.value("channels").toList()) {const auto c=v.toMap();rows<<QStringLiteral("通道 %1：%2").arg(c.value("channel").toInt()+1).arg(c.value("endpoint").toString());}
    auto samples=[&rows](const QVariantList& list){for(const auto& v:list){const auto s=v.toMap();rows<<QStringLiteral("通道 %1 值=%2 品质=%3 协议=%4 接收=%5 来源=%6 总召请求=%7")
        .arg(s.value("channel").toInt()+1).arg(s.value("value").toBool()?1:0).arg(s.value("quality").toInt())
        .arg(s.value("protocolTime").toString(),s.value("receivedAt").toString(),s.value("source").toString(),s.value("requestId").toString());}};
    for(const auto& v:snapshot.value("history").toList()){const auto e=v.toMap();rows<<QStringLiteral("%1 阶段 %2 %3 %4 %5")
        .arg(e.value("time").toString()).arg(e.value("stage").toInt()).arg(e.value("state").toString(),e.value("operator").toString(),e.value("note").toString());samples(e.value("samples").toList());}
    if(snapshot.value("state")!="PASS") {rows<<QStringLiteral("中断时当前阶段已收样本（未形成通过）：");samples(snapshot.value("samples").toList());}
    return rows.join('\n');
}
QString YxStrategyStore::save(const QString& directory,const QVariantMap& snapshot)
{
    ProjectDatabase conn(directory,false);if(!conn.error().isEmpty())return conn.error();
    auto db=conn.database();if(!db.transaction())return db.lastError().text();
    const auto error=saveInTransaction(db,snapshot);
    if(!error.isEmpty()){db.rollback();return error;}
    return db.commit()?QString():db.lastError().text();
}
QString YxStrategyStore::saveInTransaction(QSqlDatabase db,const QVariantMap& snapshot)
{
    QString protectionError;if(!validateProtection(db,&protectionError))return protectionError;
    const auto basis=snapshot.value("basis").toMap();
    const auto bytes=QJsonDocument(QJsonObject::fromVariantMap(snapshot)).toJson(QJsonDocument::Compact);
    QSqlQuery q(db);
    q.prepare("SELECT snapshot_json FROM station_yx_strategy WHERE run_id=? AND revision=?");
    q.addBindValue(snapshot.value("runId"));q.addBindValue(snapshot.value("revision"));
    if(!q.exec())return q.lastError().text();
    if(q.next()) {const bool same=q.value(0).toByteArray()==bytes;return same?QString():QStringLiteral("策略保存版本冲突。");}
    q.prepare("SELECT snapshot_json,revision FROM station_yx_strategy WHERE run_id=? ORDER BY revision DESC LIMIT 1");
    q.addBindValue(snapshot.value("runId"));
    if(!q.exec())return q.lastError().text();
    int priorRevision=0;
    if(q.next()) {
        priorRevision=q.value(1).toInt();
        const auto prior=QJsonDocument::fromJson(q.value(0).toByteArray()).object();
        const auto current=QJsonObject::fromVariantMap(snapshot);
        if(prior.value("autoReset").toObject()!=current.value("autoReset").toObject()) return QStringLiteral("自然复归策略及参数不可改变。");
        for(const auto& key:{"basis","channels","holdMs","timeoutMs"})
            if(prior.value(key)!=current.value(key)) return QStringLiteral("策略冻结依据不可改变。");
    }
    if(snapshot.value("runId").toString().isEmpty() || snapshot.value("revision").toInt()!=priorRevision+1)
        return QStringLiteral("策略版本必须连续递增。");
    q.prepare("INSERT INTO station_yx_strategy(run_id,revision,mapping_id,snapshot_json) VALUES(?,?,?,?)");
    q.addBindValue(snapshot.value("runId"));q.addBindValue(snapshot.value("revision"));q.addBindValue(basis.value("mappingId"));q.addBindValue(bytes);
    if(!q.exec())return q.lastError().text();
    const auto state=snapshot.value("state").toString();
    PointAcceptanceMetadata metadata;
    metadata.actionTime=snapshot.value("actionTime").toString();metadata.resetTime=snapshot.value("resetTime").toString();
    metadata.acceptanceTime=snapshot.value("updatedAt").toString();metadata.acceptorName=snapshot.value("operator").toString();metadata.channelResults=evidence(snapshot);
    MappingStore mappings;mappings.setDatabase(db);
    // 每次检查点与当前结果/只追加档案同事务提交；未完成不能保留旧 PASS。
    if(!mappings.updateMappingTestResult(basis.value("mappingId").toInt(),state=="PASS"?"PASS":"FAIL",strategyName(snapshot),QString(),0,
            state=="PASS"?(!basis.value("composite").toMap().isEmpty()?QStringLiteral("合成真值组合及最终输入清零校核通过"):snapshot.value("autoReset").toMap().isEmpty()?QStringLiteral("三阶段全部参与通道反馈通过"):QStringLiteral("自然复归验收通过；输入清理成功")):QStringLiteral("策略未完成：%1；阶段 %2").arg(state).arg(snapshot.value("stage").toInt()),metadata,false))
        return QStringLiteral("策略检查点与验收记录保存失败。");
    return {};
}
