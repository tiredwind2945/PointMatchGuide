#include "projectdata/pointtypes.h"
#include "pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h"
#include "pointmatch/common/core/projectmode.h"

#include <QCoreApplication>
#include <QDebug>
#include <QTimeZone>
#include <cstdio>

namespace {
bool require(bool condition, const char *message)
{
    if (!condition)
        std::fprintf(stderr, "%s\n", message);
    return condition;
}

MasterStationPointMatchResult result(quint64 sequence, int type, const QString &status)
{
    MasterStationPointMatchResult value;
    value.sequence = sequence;
    value.mappingId = static_cast<int>(sequence);
    value.ioa = static_cast<quint32>(1000 + sequence);
    value.pointType = type;
    value.pointName = QStringLiteral("测试点%1").arg(sequence);
    value.iedName = QStringLiteral("IED1");
    value.reference = QStringLiteral("IED1LD0/LLN0$ST$Alm%1$stVal").arg(sequence);
    value.receivedValue = QStringLiteral("12.5");
    value.convertedValue = QStringLiteral("6.25");
    value.quality = 0x80;
    value.timestamp = QDateTime::fromString(QStringLiteral("2026-08-22 10:00:01.123"),
                                            QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    value.status = status;
    value.reason = QStringLiteral("测试原因");
    return value;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;
    ReportData base;
    base.mode = QString::fromLatin1(ProjectMode::kMasterStationPointMatch);
    base.title = QStringLiteral("主厂站自动对点厂站侧执行报告");
    MasterStationPointMatchRunRecord run;
    run.id = 9;
    run.projectId = 1;
    run.startedAt = QDateTime(QDate(2026, 8, 22), QTime(10, 0, 0), QTimeZone::UTC);
    run.finishedAt = run.startedAt.addSecs(12);
    run.state = QStringLiteral("CHANNEL_DISCONNECTED");

    const ReportData report = PointMatchReport::buildMasterStation(base, run, {
        result(1, PointType::YX, QStringLiteral("UPDATED")),
        result(2, PointType::YC, QStringLiteral("SEND_FAILED")),
        result(3, PointType::YX, QStringLiteral("PAUSED"))});
    ok &= require(report.total == 3 && report.executed == 2,
                  "正式报告应区分全部记录和实际处理记录");
    ok &= require(report.pass == 1 && report.fail == 1 && report.paused == 1,
                  "UPDATED、失败和PAUSED应使用独立统计口径");
    ok &= require(qFuzzyCompare(report.rate, 50.0), "成功率应排除暂停记录");
    ok &= require(report.elapsed == QStringLiteral("12s")
                      && report.runState == QStringLiteral("CHANNEL_DISCONNECTED"),
                  "报告应保留最近运行状态和耗时");
    ok &= require(report.runStartTime == run.startedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                      && report.runFinishTime == run.finishedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                  "报告将数据库 UTC 起止时间转换为本机时间");
    ok &= require(report.rows.size() == 3
                      && report.rows.first().quality == QStringLiteral("0x80")
                      && report.rows.first().ied == QStringLiteral("IED1"),
                  "正式明细应包含品质、IED和转换链路字段");
    run.startedAt = QDateTime(QDate(2026, 10, 8), QTime(23, 59, 58), QTimeZone::UTC);
    run.finishedAt = run.startedAt.addSecs(12);
    const auto midnightReport = PointMatchReport::buildMasterStation(base, run, {});
    ok &= require(midnightReport.elapsed == QStringLiteral("12s")
                      && midnightReport.runStartTime == run.startedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                      && midnightReport.runFinishTime == run.finishedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                  "跨日转换不改变运行时长或本地日期");
    const auto pausedReport = PointMatchReport::buildMasterStation(base, {}, {
        result(1, PointType::YX, QStringLiteral("PAUSED"))});
    ok &= require(pausedReport.total == 1 && pausedReport.executed == 0
                      && pausedReport.pass == 0 && pausedReport.fail == 0
                      && pausedReport.paused == 1 && pausedReport.unexecuted == 1
                      && pausedReport.rate == 0.0,
                  "只有暂停记录时保持未执行且不虚构异常或成功率");
    ok &= require(pausedReport.runStartTime.isEmpty() && pausedReport.runFinishTime.isEmpty()
                      && pausedReport.elapsed.isEmpty(),
                  "无效运行时间不进入报告");
    return ok ? 0 : 1;
}
