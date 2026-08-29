#include "store/sequenceforwardingstore.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSqlDatabase>
#include <QSqlQuery>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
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

    SequenceForwardingConfig config;
    config.sendIntervalMs = 320;
    config.ycValueOffset = 12.5;
    config.retryCount = 2;
    config.yxTransferMode = SequenceForwardingTransferMode::Automatic;
    config.ycTransferMode = SequenceForwardingTransferMode::Manual;
    ok &= require(store.saveConfig(1, config), "发送参数应可保存");
    const SequenceForwardingConfig restored = store.loadConfig(1);
    ok &= require(restored.sendIntervalMs == 320
                      && qFuzzyCompare(restored.ycValueOffset + 1.0, 13.5)
                      && restored.retryCount == 2
                      && restored.yxTransferMode == SequenceForwardingTransferMode::Automatic
                      && restored.ycTransferMode == SequenceForwardingTransferMode::Manual,
                  "发送参数应完整恢复");

    const int runId = store.beginRun(1, PointType::YC, 2, config, QStringLiteral("operator"));
    ok &= require(runId > 0, "应创建顺序转发运行记录");
    ok &= require(store.beginRun(1, PointType::YK, 1, config, QString()) == 0,
                  "遥控不应创建顺序转发运行");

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
    db.close();
    return ok ? 0 : 1;
}
