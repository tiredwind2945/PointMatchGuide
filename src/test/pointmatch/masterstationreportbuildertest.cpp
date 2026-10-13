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

MasterStationTaskPoint taskPoint(int id, int type = PointType::YX)
{
    MasterStationTaskPoint point;
    point.masterPointId = id;
    point.mappingId = id;
    point.pointType = type;
    point.ioa = quint32(normalize104Ioa(type, 1000 + id));
    point.pointName = QStringLiteral("冻结点%1").arg(id);
    point.iedName = QStringLiteral("原始IED");
    point.reference = QStringLiteral("原始IEDLD0/LLN0$ST$Alm%1$stVal").arg(id);
    return point;
}

MasterStationPointMatchResult taskResult(quint64 sequence, const MasterStationTaskPoint &point,
                                       const QString &status)
{
    auto value = result(sequence, point.pointType, status);
    value.masterPointId = point.masterPointId;
    value.mappingId = point.mappingId;
    value.ioa = point.ioa;
    value.pointName = QStringLiteral("接收时名称");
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

    MasterStationPointMatchRunRecord task;
    task.id = 23;
    task.taskId = QStringLiteral("frozen-task-id");
    task.operatorName = QStringLiteral("任务创建人");
    task.state = QStringLiteral("STOPPED");
    task.startedAt = run.startedAt;
    task.finishedAt = run.finishedAt;
    task.basis = QJsonObject{{"files", QJsonObject{{"SCD", "original-version"}}}};
    for (int id = 1; id <= 6; ++id) task.points.append(taskPoint(id, id == 2 ? PointType::YC : PointType::YX));
    task.points[5].diagnostic = QStringLiteral("未找到冻结映射");
    const auto emptyTask = PointMatchReport::buildMasterStation(base, task, {});
    ok &= require(emptyTask.total == 6 && emptyTask.unexecuted == 6 && emptyTask.executed == 0
                      && emptyTask.fail == 0 && emptyTask.rows[5].status == "NOT_RECEIVED"
                      && emptyTask.rows[5].reason.contains("未找到冻结映射"),
                  "零接收任务应完整列出冻结范围，未收点及不可执行诊断不能计为已执行失败");
    ok &= require(emptyTask.taskId == task.taskId && emptyTask.runId == task.id
                      && emptyTask.operatorName == task.operatorName
                      && emptyTask.taskBasis.contains("original-version")
                      && emptyTask.contextNotes.join(' ').contains("主站验收结论未提供"),
                  "报告必须保存任务身份、原操作员、文件依据并明确缺少主站验收结论");

    auto retry = taskResult(9, task.points[0], "UPDATED");
    retry.retryOfSequence = 5;
    auto outside = taskResult(10, taskPoint(99), "UPDATED");
    auto mismatched = taskResult(11, task.points[0], "SEND_FAILED");
    mismatched.ioa = 9999;
    MasterStationTaskEvent started;
    started.action = "START"; started.operatorName = task.operatorName; started.timestamp = task.startedAt;
    MasterStationTaskEvent stopped;
    stopped.action = "STOPPED"; stopped.operatorName = "停止人"; stopped.sequence = 11; stopped.timestamp = task.finishedAt;
    const QVector<MasterStationPointMatchResult> samples{
        retry, taskResult(1, task.points[0], "UPDATED"), taskResult(5, task.points[0], "SEND_FAILED"),
        taskResult(3, task.points[1], "SEND_FAILED"), taskResult(6, task.points[1], "PAUSED"),
        taskResult(7, task.points[2], "CANCELLED"), taskResult(8, task.points[3], "PENDING"),
        taskResult(4, task.points[4], "INVALID_VALUE"), outside, mismatched};
    const auto taskReport = PointMatchReport::buildMasterStation(base, task, samples, {started, stopped});
    ok &= require(taskReport.total == 6 && taskReport.executed == 2 && taskReport.pass == 1
                      && taskReport.fail == 1 && taskReport.unexecuted == 4 && taskReport.paused == 1,
                  "任务分母按冻结点集去重，重复/范围外样本不膨胀，暂停取消待处理保持未执行");
    ok &= require(taskReport.rows[0].status == "UPDATED" && taskReport.rows[0].name == task.points[0].pointName
                      && taskReport.rows[0].ref == task.points[0].reference
                      && taskReport.rows[1].status == "PAUSED" && taskReport.rows[5].status == "NOT_RECEIVED",
                  "投影按最大接收序号保留最新结果，点身份采用冻结快照，不受当前名称或映射影响");
    ok &= require(taskReport.auditRows.size() == samples.size()
                      && taskReport.auditRows.first()[1] == "5"
                      && taskReport.auditRows.last()[2] == "任务范围外"
                      && taskReport.lifecycleRows.size() == 2
                      && taskReport.lifecycleRows[1][1] == "停止人",
                  "逐事件证据保留所有接收与重试关联，生命周期保存各操作人，范围外记录不丢失");
    ok &= require(taskReport.typeStats.size() == 2
                      && taskReport.typeStats[0].total == 5 && taskReport.typeStats[0].unexecuted == 3
                      && taskReport.typeStats[1].total == 1 && taskReport.typeStats[1].executed == 0,
                  "类型统计与冻结全任务点集一致");
    auto overridden = samples;
    overridden.append(taskResult(12, task.points[0], "SEND_FAILED"));
    const auto overwrittenReport = PointMatchReport::buildMasterStation(base, task, overridden);
    ok &= require(overwrittenReport.pass == 0 && overwrittenReport.fail == 2
                      && overwrittenReport.rows[0].status == "SEND_FAILED",
                  "后续真实失败应覆盖较早成功，不能累计多次成功虚增任务覆盖率");

    MasterStationPointMatchRunRecord duplicateSource = task;
    duplicateSource.points = {taskPoint(1), taskPoint(2)};
    duplicateSource.points[1].ioa = duplicateSource.points[0].ioa;
    auto ambiguous = taskResult(1, duplicateSource.points[0], "UPDATED"); ambiguous.masterPointId = 0;
    const auto ambiguousReport = PointMatchReport::buildMasterStation(base, duplicateSource, {ambiguous});
    ok &= require(ambiguousReport.total == 2 && ambiguousReport.pass == 0 && ambiguousReport.unexecuted == 2
                      && ambiguousReport.auditRows[0][2] == "任务范围外",
                  "没有主站点ID的歧义源不能归到任意冻结任务点");
    auto identified = taskResult(2, duplicateSource.points[1], "UPDATED");
    const auto identifiedReport = PointMatchReport::buildMasterStation(base, duplicateSource, {ambiguous, identified});
    ok &= require(identifiedReport.pass == 1 && identifiedReport.unexecuted == 1
                      && identifiedReport.rows[1].status == "UPDATED",
                  "主站点ID可以区分冻结范围中同类型同地址的点");
    task.state = "INTERRUPTED"; task.finishedAt = {};
    const auto recoveredReport = PointMatchReport::buildMasterStation(base, task, {});
    ok &= require(recoveredReport.runFinishTime.isEmpty() && recoveredReport.elapsed.isEmpty()
                      && recoveredReport.contextNotes.join(' ').contains("实际中断时间未知"),
                  "恢复检测时间不能冒充实际中断时间，也不能将停机时段计作任务耗时");
    return ok ? 0 : 1;
}
