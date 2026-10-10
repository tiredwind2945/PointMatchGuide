#include "projectdata/pointtypes.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimeZone>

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
    const auto activeRun = store.loadLatestRun(1);
    ok &= require(activeRun.startedAt.isValid() && activeRun.startedAt.timeSpec() == Qt::UTC
                      && !activeRun.finishedAt.isValid(),
                  "活动运行开始时间解释为 UTC，尚未结束时不虚构结束时间");

    MasterStationPointMatchResult input;
    input.sequence = 1;
    input.mappingId = 7;
    input.masterPointId = 11;
    input.childMemberId = 12;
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
    ok &= require(run.startedAt.timeSpec() == Qt::UTC && run.finishedAt.timeSpec() == Qt::UTC,
                  "数据库运行起止时间均按 UTC 解释");

    const auto results = store.loadLatestResults(1);
    ok &= require(results.size() == 1, "应恢复最近一轮结果");
    if (!results.isEmpty()) {
        ok &= require(results.first().mappingId == 7 && results.first().masterPointId == 11
                      && results.first().childMemberId == 12 && results.first().quality == 0x80,
                      "恢复结果应保留映射、子信号身份和原始品质");
        ok &= require(results.first().reference == input.reference,
                      "恢复结果应保留 Reference");
        ok &= require(results.first().timestamp == input.timestamp,
                      "运行时间时区修复不改变点数据时标");
    }

    QSqlQuery times(db);
    ok &= require(times.exec("UPDATE master_station_point_match_run SET "
                             "started_at='2026-10-08 23:59:58',finished_at='2026-10-09 00:00:10'"),
                  "写入跨日 UTC 时间样本");
    const auto midnightRun = store.loadLatestRun(1);
    ok &= require(midnightRun.startedAt == QDateTime(QDate(2026, 10, 8), QTime(23, 59, 58), QTimeZone::UTC)
                      && midnightRun.finishedAt == QDateTime(QDate(2026, 10, 9), QTime(0, 0, 10), QTimeZone::UTC)
                      && midnightRun.startedAt.secsTo(midnightRun.finishedAt) == 12,
                  "跨日无偏移数据库时间保留准确的 UTC 瞬间和时长");
    ok &= require(times.exec("UPDATE master_station_point_match_run SET "
                             "started_at='2026-03-08 02:30:00',finished_at=NULL"),
                  "写入可能落在本地夏令时缺失时段的 UTC 样本");
    const auto daylightSavingRun = store.loadLatestRun(1);
    ok &= require(daylightSavingRun.startedAt == QDateTime(QDate(2026, 3, 8), QTime(2, 30), QTimeZone::UTC)
                      && !daylightSavingRun.finishedAt.isValid(),
                  "UTC 解析不经过本地夏令时时间归一化");
    ok &= require(times.exec("UPDATE master_station_point_match_run SET "
                             "started_at='invalid',finished_at='invalid'"),
                  "写入损坏时间测试输入");
    const auto invalidRun = store.loadLatestRun(1);
    ok &= require(!invalidRun.startedAt.isValid() && !invalidRun.finishedAt.isValid(),
                  "损坏时间不转成虚假的有效时间");
    db.close();
    return ok ? 0 : 1;
}
