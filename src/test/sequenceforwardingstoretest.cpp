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
    config.yxFirstValue = false;
    config.ycInitialValue = 12.5;
    ok &= require(store.saveConfig(1, config), "发送参数应可保存");
    const SequenceForwardingConfig restored = store.loadConfig(1);
    ok &= require(restored.sendIntervalMs == 320 && !restored.yxFirstValue
                      && qFuzzyCompare(restored.ycInitialValue + 1.0, 13.5),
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
    ok &= require(!store.saveResult(result), "同一运行队列位置不得重复保存");
    ok &= require(store.finishRun(runId, QStringLiteral("COMPLETED"), 1, 1, 0),
                  "运行摘要应可结束");

    const SequenceForwardingRunRecord run = store.loadLatestRun(1);
    ok &= require(run.id == runId && run.pointType == PointType::YC
                      && run.state == QLatin1String("COMPLETED")
                      && run.totalCount == 2 && run.processedCount == 1
                      && run.succeededCount == 1 && run.failedCount == 0
                      && run.finishedAt.isValid(),
                  "最近运行摘要应保留任务统计和终态");
    const auto results = store.loadResults(runId);
    ok &= require(results.size() == 1 && results.first().orderIndex == 3
                      && results.first().scdReference == result.scdReference
                      && results.first().sentValue == result.sentValue,
                  "逐点记录应按队列位置恢复完整快照");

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
