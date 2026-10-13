#include "projectdata/pointtypes.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"

#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QTimer>
#include <QSqlDatabase>
#include <QSqlQuery>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

// 存储回归：参数、队列快照、逐点结果及中断恢复。
int runStoreTests()
{
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                 QStringLiteral("sequence-forwarding-store-test"));
    db.setDatabaseName(QStringLiteral(":memory:"));
    bool ok = require(db.open(), "临时数据库应可打开");
    QSqlQuery schema(db);
    ok &= require(schema.exec("CREATE TABLE project(id INTEGER PRIMARY KEY)"),
                  "工程表应可创建");
    ok &= require(schema.exec("INSERT INTO project(id) VALUES(1)"),
                  "测试工程应可创建");

    SequenceForwardingStore store;
    store.setDatabase(db);
    store.createTables();
    ok &= require(!store.hasRunningRun(1) && store.hasRunningRun(0),
                  "无运行批次应允许维护子信号，无效工程必须保守拒绝修改");

    ok &= require(qAbs(store.loadConfig(1).ycValueOffset - 0.1) < 0.000001,
                  "未保存配置时遥测偏移量默认应为 0.1");

    SequenceForwardingConfig config;
    config.sendIntervalMs = 320;
    config.ycValueOffset = 12.5;
    config.retryCount = 2;
    config.transferMode = SequenceForwardingTransferMode::Automatic;
    ok &= require(store.saveConfig(1, config), "发送参数应可保存");
    const SequenceForwardingConfig restored = store.loadConfig(1);
    ok &= require(restored.sendIntervalMs == 320
                      && qFuzzyCompare(restored.ycValueOffset + 1.0, 13.5)
                      && restored.retryCount == 2
                      && restored.transferMode == SequenceForwardingTransferMode::Automatic,
                  "发送参数应完整恢复");

    config.transferMode = SequenceForwardingTransferMode::Manual;
    const int runId = store.beginRun(1, PointType::YC, 2, config, QStringLiteral("operator"));
    ok &= require(runId > 0, "应创建顺序转发运行记录");
    ok &= require(store.hasRunningRun(1), "活动批次必须禁止维护实际目标");
    ok &= require(store.beginRun(1, PointType::YK, 1, config, QString()) == 0,
                  "遥控不应创建顺序转发运行");
    SequenceForwardingConfig automaticConfig = config;
    automaticConfig.transferMode = SequenceForwardingTransferMode::Automatic;
    ok &= require(store.beginRun(1, PointType::Unknown, 1, automaticConfig, QString()) == 0,
                  "混合类型只允许用于手动转发批次");

    SequenceForwardingResultRecord result;
    result.runId = runId;
    result.projectId = 1;
    result.queueIndex = 1;
    result.mappingId = 8;
    result.rcdPointId = 10;
    result.scdPointId = 11;
    result.orderIndex = 3;
    result.pointNo = 501;
    result.pointType = PointType::YC;
    result.pointName = QStringLiteral("母线电压");
    result.rcdReference = QStringLiteral("RCD/YC/501");
    result.scdReference = QStringLiteral("IED1LD0/MMXU1.TotV.mag.f");
    result.iedName = QStringLiteral("IED1");
    result.status = QStringLiteral("COMPLETED");
    result.sentValue = QStringLiteral("12.50");
    result.finishedAt = QDateTime::currentDateTime();
    ok &= require(store.saveResult(result), "逐点结果应可保存");
    result.status = QStringLiteral("COMPLETED");
    result.reason = QStringLiteral("覆盖待执行快照后的最终状态");
    ok &= require(store.saveResult(result), "同一运行队列位置应可更新最终状态");
    auto changedTarget = result;
    changedTarget.scdReference = QStringLiteral("IED2LD0/MMXU1.TotV.mag.f");
    changedTarget.scdPointId = 99;
    ok &= require(!store.saveResult(changedTarget)
                      && store.loadResults(runId).first().scdReference == result.scdReference,
                  "已有队列快照的实际目标必须拒绝覆盖，历史尝试不能改指向其他叶子");
    ok &= require(store.finishRun(runId, QStringLiteral("COMPLETED"), 1, 1, 0),
                  "运行摘要应可结束");

    const SequenceForwardingRunRecord run = store.loadLatestRun(1);
    ok &= require(run.id == runId && run.pointType == PointType::YC
                      && run.state == QLatin1String("COMPLETED")
                      && run.totalCount == 2 && run.processedCount == 1
                      && run.succeededCount == 1 && run.failedCount == 0
                      && run.transferMode == SequenceForwardingTransferMode::Manual
                      && run.finishedAt.isValid(),
                  "最近运行摘要应保留任务统计和终态");
    const auto results = store.loadResults(runId);
    ok &= require(results.size() == 1 && results.first().orderIndex == 3
                      && results.first().scdReference == result.scdReference
                      && results.first().status == QStringLiteral("COMPLETED"),
                  "逐点记录应按队列位置恢复完整快照");

    SequenceForwardingItem pending;
    pending.mappingId = 9;
    pending.rcdPointId = 20;
    pending.scdPointId = 21;
    pending.orderIndex = 4;
    pending.pointNo = 502;
    pending.pointType = PointType::YC;
    pending.pointName = QStringLiteral("备用电压");
    pending.scdReference = QStringLiteral("IED1LD0/MMXU2.TotV.mag.f");
    pending.testValue = 88.125;
    const int snapshotRunId = store.beginRunWithSnapshot(
        1, PointType::YC, {pending}, config, QStringLiteral("operator"));
    const auto pendingResults = store.loadResults(snapshotRunId);
    ok &= require(snapshotRunId > 0 && pendingResults.size() == 1
                      && pendingResults.first().status == QStringLiteral("PENDING")
                      && pendingResults.first().sentValue == QStringLiteral("88.125")
                      && !pendingResults.first().finishedAt.isValid(),
                  "任务开始时必须原子保存待执行点快照");
    ok &= require(store.recoverInterruptedRuns(1), "重新打开工程时应可收口中断运行");
    const SequenceForwardingRunRecord interrupted = store.loadLatestRun(1);
    ok &= require(interrupted.id == snapshotRunId
                      && interrupted.state == QStringLiteral("INTERRUPTED")
                      && interrupted.processedCount == 0
                      && interrupted.failedCount == 0
                      && interrupted.finishedAt.isValid(),
                  "遗留 RUNNING 运行必须标记为异常中断并保留待执行快照");
    const auto runs = store.loadRuns(1);
    ok &= require(runs.size() >= 2 && runs.first().id == snapshotRunId,
                  "报告页应可按时间读取独立运行历史");

    const int crashedRun = store.beginRunWithSnapshot(
        1, PointType::YC, {pending}, automaticConfig, "crash");
    ok &= require(store.markPointStarted(crashedRun, 1), "write-ahead mark must persist");
    ok &= require(!store.markPointStarted(crashedRun, 1), "duplicate dispatch mark must be rejected");
    ok &= require(store.recoverInterruptedRuns(1), "in-flight recovery must succeed");
    const auto recovered = store.loadLatestRun(1);
    ok &= require(store.loadResults(crashedRun).first().status == "UNKNOWN"
                  && recovered.processedCount == 1 && recovered.succeededCount == 0 && recovered.failedCount == 1,
                  "crash after dispatch must be unknown, never unexecuted or successful");

    // 手动综合批次允许遥信和遥测共用运行，并允许同一点完成后再次双击发送。
    SequenceForwardingItem manualYx = pending;
    manualYx.rcdPointId = 31;
    manualYx.scdPointId = 32;
    manualYx.orderIndex = 1;
    manualYx.pointType = PointType::YX;
    manualYx.testValue.clear();
    const int manualSessionId = store.beginRunWithSnapshot(
        1, PointType::Unknown, {manualYx, pending}, config, QStringLiteral("manual session"));
    ok &= require(manualSessionId > 0
                      && store.loadResults(manualSessionId).size() == 2,
                  "手动批次应原子保存遥信和遥测综合快照");
    ok &= require(store.markPointStarted(manualSessionId, 1),
                  "手动批次首次派发应成功");
    SequenceForwardingResultRecord manualResult = store.loadResults(manualSessionId).first();
    manualResult.status = QStringLiteral("COMPLETED");
    manualResult.sentValue = QStringLiteral("合");
    manualResult.finishedAt = QDateTime::currentDateTime();
    ok &= require(store.saveResult(manualResult)
                      && store.markPointStarted(manualSessionId, 1),
                  "手动批次同一点完成后应允许再次派发");

    const int emptySessionId = store.beginRunWithSnapshot(
        1, PointType::Unknown, {pending}, config, QStringLiteral("empty session"));
    ok &= require(emptySessionId > 0 && store.discardEmptyRun(emptySessionId)
                      && store.loadResults(emptySessionId).isEmpty(),
                  "没有写入尝试的空手动批次应可丢弃且不生成报告");

    // 尝试记录：同一点多次失败应保留多条历史，互不覆盖。
    SequenceForwardingAttemptRecord attempt1;
    attempt1.runId = runId;
    attempt1.queueIndex = 1;
    attempt1.rcdPointId = 10;
    attempt1.attemptNo = 1;
    attempt1.action = QStringLiteral("YC_WRITE");
    attempt1.value = QStringLiteral("12.50");
    attempt1.success = false;
    attempt1.reason = QStringLiteral("模型更新失败");
    attempt1.finishedAt = QDateTime::currentDateTime();
    ok &= require(store.saveAttempt(attempt1), "首次尝试应可保存");
    SequenceForwardingAttemptRecord attempt2 = attempt1;
    attempt2.attemptNo = 2;
    attempt2.action = QStringLiteral("RETRY");
    attempt2.success = true;
    ok &= require(store.saveAttempt(attempt2), "重试尝试应可保存");
    const auto attempts = store.loadAttempts(runId);
    ok &= require(attempts.size() == 2
                      && attempts.at(0).attemptNo == 1 && !attempts.at(0).success
                      && attempts.at(1).attemptNo == 2 && attempts.at(1).success
                      && attempts.at(1).action == QStringLiteral("RETRY"),
                  "尝试历史应按队列与次数恢复且不覆盖");

    // 验收进度只累计同一冻结目标的成功 attempt。
    SequenceForwardingItem acceptanceYx = manualYx;
    acceptanceYx.rcdPointId = 30;
    acceptanceYx.scdReference = QStringLiteral("IED1LD0/GGIO1.Ind.stVal");
    SequenceForwardingItem acceptanceYc = pending;
    acceptanceYc.rcdPointId = 40;
    SequenceForwardingItem failedYx = acceptanceYx;
    failedYx.rcdPointId = 50;
    const int acceptanceRunId = store.beginRunWithSnapshot(
        1, PointType::Unknown, {acceptanceYx, acceptanceYc, failedYx}, config, QStringLiteral("acceptance"));
    SequenceForwardingAttemptRecord acceptanceAttempt;
    acceptanceAttempt.runId = acceptanceRunId;
    acceptanceAttempt.queueIndex = 1;
    acceptanceAttempt.rcdPointId = 30;
    acceptanceAttempt.attemptNo = 1;
    acceptanceAttempt.action = QStringLiteral("YX_WRITE");
    acceptanceAttempt.value = QStringLiteral("合");
    acceptanceAttempt.success = true;
    acceptanceAttempt.finishedAt = QDateTime::currentDateTime();
    ok &= require(store.saveAttempt(acceptanceAttempt), "遥信合成功应保存");
    auto acceptance = store.loadAcceptanceProgress(1);
    ok &= require(!acceptance.value(30).value(acceptanceYx.scdReference).isAccepted(PointType::YX),
                  "只有遥信合成功时不能验收");
    auto changedYx = acceptanceYx;
    changedYx.scdReference = QStringLiteral("IED2LD0/GGIO1.Ind.stVal");
    const int changedRunId = store.beginRunWithSnapshot(
        1, PointType::YX, {changedYx}, config, QStringLiteral("changed child"));
    auto changedAttempt = acceptanceAttempt;
    changedAttempt.runId = changedRunId;
    changedAttempt.value = QStringLiteral("分");
    ok &= require(store.saveAttempt(changedAttempt), "另一子信号的分成功应独立保存");
    acceptance = store.loadAcceptanceProgress(1);
    ok &= require(!acceptance.value(30).value(acceptanceYx.scdReference).isAccepted(PointType::YX)
                      && !acceptance.value(30).value(changedYx.scdReference).isAccepted(PointType::YX),
                  "不同实际目标的分、合成功不得跨批次合并为覆盖完成");
    acceptanceAttempt.attemptNo = 2;
    acceptanceAttempt.action = QStringLiteral("YX_OFF");
    acceptanceAttempt.value = QStringLiteral("分");
    ok &= require(store.saveAttempt(acceptanceAttempt), "遥信分成功应保存");
    acceptanceAttempt.rcdPointId = 40;
    acceptanceAttempt.queueIndex = 2;
    acceptanceAttempt.attemptNo = 3;
    acceptanceAttempt.action = QStringLiteral("YC_WRITE");
    acceptanceAttempt.value = QStringLiteral("40.1");
    ok &= require(store.saveAttempt(acceptanceAttempt), "遥测成功应保存");
    acceptanceAttempt.rcdPointId = 50;
    acceptanceAttempt.queueIndex = 3;
    acceptanceAttempt.attemptNo = 4;
    acceptanceAttempt.action = QStringLiteral("YX_ON");
    acceptanceAttempt.value = QStringLiteral("合");
    acceptanceAttempt.success = false;
    ok &= require(store.saveAttempt(acceptanceAttempt), "失败尝试仍应保存");
    acceptance = store.loadAcceptanceProgress(1);
    ok &= require(acceptance.value(30).value(acceptanceYx.scdReference).isAccepted(PointType::YX)
                      && acceptance.value(40).value(acceptanceYc.scdReference).isAccepted(PointType::YC)
                      && !acceptance.value(50).value(failedYx.scdReference).isAccepted(PointType::YX),
                  "工程验收进度应跨运行恢复且只累计成功尝试");
    auto orphanAttempt = acceptanceAttempt;
    orphanAttempt.queueIndex = 99;
    ok &= require(!store.saveAttempt(orphanAttempt), "缺少冻结目标的尝试必须拒绝保存");
    orphanAttempt.queueIndex = 1;
    ok &= require(!store.saveAttempt(orphanAttempt), "尝试 RCD 身份与冻结队列不一致必须拒绝保存");
    const int originalAttempts=store.loadAttempts(runId).size();
    ok &= require(!schema.exec(QString("UPDATE sequence_forwarding_attempt SET success=0 WHERE run_id=%1").arg(runId))
                      && !schema.exec(QString("DELETE FROM sequence_forwarding_attempt WHERE run_id=%1").arg(runId)),
                  "原始尝试记录必须拒绝改写及删除");
    ok &= require(!schema.exec(QString("UPDATE sequence_forwarding_run SET operator_name='changed' WHERE id=%1").arg(runId))
                      && !schema.exec(QString("UPDATE sequence_forwarding_run SET total_count=999 WHERE id=%1").arg(runId))
                      && !schema.exec(QString("DELETE FROM sequence_forwarding_run WHERE id=%1").arg(runId)),
                  "运行身份、冻结参数及已有原始尝试的运行不能篡改或删除");
    ok &= require(store.loadAttempts(runId).size()==originalAttempts,"拒绝篡改必须保留全部原始记录");
    // 与真实 Repository 相同的事务：结果失败不能留下孤立的追加尝试。
    ok &= require(schema.exec("CREATE TEMP TRIGGER reject_atomic_result BEFORE INSERT ON sequence_forwarding_result BEGIN SELECT RAISE(ABORT,'injected'); END"),"应能注入结果保存失败");
    ok &= require(db.transaction(),"应开始原子保存事务");
    auto atomicAttempt=attempt2;atomicAttempt.attemptNo=3;
    ok &= require(store.saveAttempt(atomicAttempt)&&!store.saveResult(result),"尝试先写入而结果失败应可观察");
    db.rollback();schema.exec("DROP TRIGGER reject_atomic_result");
    ok &= require(store.loadAttempts(runId).size()==originalAttempts,"事务失败不得追加半份原始过程");
    ok &= require(schema.exec("DROP TRIGGER sequence_forwarding_attempt_no_update")
                      &&schema.exec("CREATE TRIGGER sequence_forwarding_attempt_no_update BEFORE UPDATE ON sequence_forwarding_attempt BEGIN SELECT 1; END"),"应能模拟同名空保护触发器");
    QString protectionError;
    ok &= require(!SequenceForwardingStore::validateSchema(db,&protectionError)&&!protectionError.isEmpty()
                      &&!store.saveAttempt(atomicAttempt)&&!store.createTables(&protectionError),
                  "同名空触发器必须使校验、写入及建表拒绝，不能静默替换或假装保护存在");
    ok &= require(schema.exec("DROP TRIGGER sequence_forwarding_attempt_no_update")&&store.createTables(&protectionError),"测试恢复原保护定义后应正常");
    db.close();
    return ok ? 0 : 1;
}

class PersistenceTransport final : public PointMatchTransport
{
public:
    QVector<double> targets;
    bool is104Connected() const override { return false; }
    int commonAddress() const override { return 0; }
    bool is61850ServerRunning() const override { return true; }
    int clientCount() const override { return 1; }
    bool hasRequiredReportReceivers() const override { return true; }
    bool is61850PointReady(const QString &, int) const override { return true; }
    bool readYXValue(const QString &, bool &) const override { return false; }
    bool simulateYX(const QString &, bool, quint8, const QDateTime &) override { return false; }
    bool simulateYC(const QString &, double value, quint8, const QDateTime &) override
    {
        targets.append(value);
        return true;
    }
    quint64 nextId = 0;
    quint64 requestUpdate(const QString &ref, int type, const QVariant &value,
                          const QDateTime &timestamp, quint8 = 0) override
    {
        const quint64 id = ++nextId;
        QTimer::singleShot(0, this, [this, ref, type, value, timestamp, id]() {
            const bool success = type == PointType::YC && simulateYC(ref, value.toDouble(), 0, timestamp);
            emit updateFinished(id, success ? UpdateResult::Updated : UpdateResult::Rejected);
        });
        return id;
    }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
};

// Engine/Store 集成：真实 SQLite 写入失败必须停止发送并保留一致记录。
int runPersistenceTests()
{
    auto db = QSqlDatabase::addDatabase("QSQLITE", "sequence-persistence-integration");
    db.setDatabaseName(":memory:");
    if (!db.open())
        return 1;
    QSqlQuery query(db);
    if (!query.exec("CREATE TABLE project(id INTEGER PRIMARY KEY)")
        || !query.exec("INSERT INTO project VALUES(1)"))
        return 1;
    SequenceForwardingStore store;
    store.setDatabase(db);
    store.createTables();
    bool ok = true;
    // 两个正常精度场景及两个真实 SQLite 写入失败场景，复用 Controller 的同步停止调用方式。
    for (int scenario = 0; scenario < 5; ++scenario) {
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.ycValueOffset = 0.125;
        config.transferMode = scenario == 1 ? SequenceForwardingTransferMode::Manual
                                            : SequenceForwardingTransferMode::Automatic;
        SequenceForwardingItem point;
        point.rcdPointId = point.scdPointId = point.orderIndex = 1;
        point.pointNo = 7;
        point.pointType = PointType::YC;
        point.scdReference = "IED/YC";
        point.testValue = 7.123456789;
        auto next = point;
        next.rcdPointId = next.scdPointId = next.orderIndex = 2;
        next.scdReference = "IED/NEXT";
        const QVector<SequenceForwardingItem> snapshot = scenario >= 2
            ? QVector<SequenceForwardingItem>{point, next} : QVector<SequenceForwardingItem>{point};
        const int runId = store.beginRunWithSnapshot(1, PointType::YC, snapshot, config, "tester");
        ok &= require(runId > 0, "integration snapshot must be persisted");
        if (scenario == 1)
            ok &= require(store.loadResults(runId).first().sentValue.toDouble() == point.testValue.toDouble(),
                        "manual planned value must keep full precision");
        if (scenario == 4) {
            ok &= require(query.exec("CREATE TEMP TRIGGER reject_write BEFORE UPDATE ON sequence_forwarding_result "
                "WHEN NEW.status='IN_PROGRESS' BEGIN SELECT RAISE(FAIL, 'dispatch marker failed'); END"),
                "dispatch failure injection must be created");
        } else if (scenario >= 2) {
            const QString table = scenario == 2 ? "sequence_forwarding_attempt" : "sequence_forwarding_result";
            ok &= require(query.exec("CREATE TEMP TRIGGER reject_write BEFORE INSERT ON " + table
                + " BEGIN SELECT RAISE(FAIL, 'injected persistence failure'); END"),
                "failure injection trigger must be created");
        }
        PersistenceTransport transport;
        SequenceForwardingEngine engine(&transport);
        QEventLoop loop;
        bool terminal = false;
        bool eventAfterTerminal = false;
        bool persistenceFailed = false;
        QObject::connect(&engine, &SequenceForwardingEngine::pointDispatching,
                         [&](int index, const SequenceForwardingItem &) {
            if (!store.markPointStarted(runId, index)) {
                persistenceFailed = true;
                engine.stop();
            }
        });
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&](SequenceForwardingAttemptRecord attempt) {
            eventAfterTerminal |= terminal;
            attempt.runId = runId;
            if (!store.saveAttempt(attempt)) {
                persistenceFailed = true;
                engine.stop();
            }
        });
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const SequenceForwardingResult &result) {
            eventAfterTerminal |= terminal;
            auto record = store.loadResults(runId).first();
            record.status = result.status;
            record.sentValue = result.sentValue;
            record.finishedAt = result.finishedAt;
            if (!store.saveResult(record)) {
                persistenceFailed = true;
                engine.stop();
            }
        });
        QObject::connect(&engine, &SequenceForwardingEngine::finished,
                         [&](int, int processed, int succeeded, int failed, SequenceForwardingFinishReason) {
            terminal = true;
            ok &= require(store.finishRun(runId, persistenceFailed ? "PERSISTENCE_FAILED" : "COMPLETED",
                                         processed, succeeded, failed), "final summary must be saved");
            loop.quit();
        });
        ok &= require(engine.start({point}, config), "integration engine must start");
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
        loop.exec();
        QCoreApplication::processEvents();
        const auto run = store.loadLatestRun(1);
        ok &= require(terminal && !eventAfterTerminal && run.processedCount == run.succeededCount + run.failedCount,
                    "database failure stop must keep event order and coherent summary");
        if (scenario < 2) {
            const auto attempts = store.loadAttempts(runId);
            const auto results = store.loadResults(runId);
            ok &= require(transport.targets.size() == 1 && attempts.size() == 1 && results.size() == 1
                            && attempts.first().value.toDouble() == transport.targets.first()
                            && results.first().sentValue == attempts.first().value,
                        "database attempt and result values must equal actual transport target");
        } else {
            ok &= require(run.state == "PERSISTENCE_FAILED", "write failure must be explicit in report state");
            const auto details = store.loadResults(runId);
            ok &= require(details.size() == 2 && transport.targets.size() == (scenario == 4 ? 0 : 1)
                          && details.first().status == (scenario == 2 ? "COMPLETED" : scenario == 3 ? "UNKNOWN" : "PENDING")
                          && details.last().status == "PENDING"
                          && run.succeededCount == (scenario == 2 ? 1 : 0)
                          && run.failedCount == (scenario == 3 ? 1 : 0),
                          "persisted summary must equal actual detail; lost result is unknown, not pending or success");
            ok &= require(query.exec("DROP TRIGGER reject_write"), "remove failure trigger for next scenario");
        }
    }
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    // 合并源码和测试目标，但保留 CTest 的独立分组及单项失败定位。
    const QStringList arguments = app.arguments();
    if (arguments.size() == 1) {
        int result = runStoreTests();
        result |= runPersistenceTests();
        return result;
    }
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--store"))
        return runStoreTests();
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--persistence"))
        return runPersistenceTests();
    require(false, "未知测试分组");
    return 2;
}
