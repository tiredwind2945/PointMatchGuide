#include "projectdata/pointtypes.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"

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
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                 QStringLiteral("masterstation-store-test"));
    db.setDatabaseName(QStringLiteral(":memory:"));
    bool ok = require(db.open(), "临时数据库应可打开");
    QSqlQuery schema(db);
    ok &= require(schema.exec("CREATE TABLE project(id INTEGER PRIMARY KEY)"),
                  "工程表应可创建");
    ok &= require(schema.exec("INSERT INTO project(id) VALUES(1)"),
                  "测试工程应可创建");

    MasterStationPointMatchStore store;
    store.setDatabase(db);
    store.createTables();
    const int runId = store.beginRun(1);
    ok &= require(runId > 0, "应创建运行记录");

    MasterStationPointMatchResult input;
    input.sequence = 1;
    input.mappingId = 7;
    input.ioa = 1001;
    input.pointType = PointType::YX;
    input.pointName = QStringLiteral("测试遥信");
    input.iedName = QStringLiteral("IED1");
    input.reference = QStringLiteral("IED1LD0/LLN0.Alm.stVal");
    input.receivedValue = QStringLiteral("1");
    input.convertedValue = QStringLiteral("1");
    input.quality = 0x80;
    input.timestamp = QDateTime::currentDateTime().addSecs(-1);
    input.status = QStringLiteral("UPDATED");
    ok &= require(store.saveResult(runId, 1, input), "点级结果应可保存");
    ok &= require(store.finishRun(runId, QStringLiteral("STOPPED")), "运行应可结束");

    const auto run = store.loadLatestRun(1);
    ok &= require(run.id == runId && run.state == QStringLiteral("STOPPED")
                      && run.startedAt.isValid() && run.finishedAt.isValid(),
                  "最近运行摘要应保留开始、结束时间和结束状态");

    const auto results = store.loadLatestResults(1);
    ok &= require(results.size() == 1, "应恢复最近一轮结果");
    if (!results.isEmpty()) {
        ok &= require(results.first().mappingId == 7 && results.first().quality == 0x80,
                      "恢复结果应保留映射和原始品质");
        ok &= require(results.first().reference == input.reference,
                      "恢复结果应保留 Reference");
    }
    db.close();
    return ok ? 0 : 1;
}
