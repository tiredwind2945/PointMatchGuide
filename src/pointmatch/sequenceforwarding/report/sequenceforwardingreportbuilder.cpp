#include "pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h"

#include "pointmatch/common/core/projectmode.h"
#include "projectdata/pointtypes.h"

#include <algorithm>

namespace {

QString runStateText(const QString &state)
{
    if (state == QLatin1String("RUNNING"))
        return QStringLiteral("运行中");
    if (state == QLatin1String("COMPLETED"))
        return QStringLiteral("已完成");
    if (state == QLatin1String("COMPLETED_WITH_ERRORS"))
        return QStringLiteral("已完成（含失败）");
    if (state == QLatin1String("MANUALLY_ENDED_INCOMPLETE"))
        return QStringLiteral("手动结束（未完成）");
    if (state == QLatin1String("STOPPED"))
        return QStringLiteral("用户停止");
    if (state == QLatin1String("INTERRUPTED"))
        return QStringLiteral("异常中断");
    if (state == QLatin1String("PERSISTENCE_FAILED"))
        return QStringLiteral("记录保存失败");
    return state;
}

} // namespace

namespace SequenceForwardingReportBuilder {

SequenceForwardingReportBuildResult build(
    const SequenceForwardingReportContext &context,
    const SequenceForwardingRunRecord &run,
    const QVector<SequenceForwardingResultRecord> &results,
    const QVector<SequenceForwardingAttemptRecord> &attempts)
{
    SequenceForwardingReportBuildResult output;
    output.summarizedRun = SequenceForwardingPolicy::summarizeResults(run, results);

    ReportData &data = output.report;
    data.mode = QString::fromLatin1(ProjectMode::kSequenceForwarding);
    data.title = QStringLiteral("顺序转发执行记录");
    data.projectName = context.projectName;
    data.station = context.station;
    data.createTime = context.createTime;
    data.generatedTime = context.generatedTime;

    const SequenceForwardingRunRecord &summary = output.summarizedRun;
    data.total = summary.totalCount;
    data.executed = summary.processedCount;
    data.pass = summary.succeededCount;
    data.fail = summary.failedCount;
    data.unexecuted = qMax(0, data.total - data.executed);
    data.rate = data.executed > 0 ? 100.0 * data.pass / data.executed : 0.0;
    data.runState = runStateText(summary.state);
    data.runStartTime = summary.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    data.runFinishTime = summary.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (summary.startedAt.isValid() && summary.finishedAt.isValid()) {
        data.elapsed = QString::number(summary.startedAt.secsTo(summary.finishedAt))
            + QStringLiteral("s");
    }

    // 手动批次可同时包含遥信和遥测，类型统计必须按逐点快照分别汇总。
    for (int pointType : {PointType::YX, PointType::YC}) {
        QVector<SequenceForwardingResultRecord> typeResults;
        for (const auto &result : results) {
            if (result.pointType == pointType)
                typeResults.append(result);
        }
        if (typeResults.isEmpty())
            continue;

        SequenceForwardingRunRecord typeRun;
        typeRun.totalCount = typeResults.size();
        typeRun = SequenceForwardingPolicy::summarizeResults(typeRun, typeResults);
        ReportTypeStat typeStat;
        typeStat.type = pointTypeName(pointType);
        typeStat.total = typeRun.totalCount;
        typeStat.executed = typeRun.processedCount;
        typeStat.pass = typeRun.succeededCount;
        typeStat.fail = typeRun.failedCount;
        typeStat.unexecuted = qMax(0, typeRun.totalCount - typeRun.processedCount);
        typeStat.rate = typeRun.processedCount > 0
            ? 100.0 * typeRun.succeededCount / typeRun.processedCount : 0.0;
        data.typeStats.append(typeStat);
    }

    for (const auto &result : results) {
        ReportRow row;
        row.status = result.status;
        row.name = result.pointName;
        row.ioa = result.pointNo;
        row.ref = result.scdReference;
        row.type = pointTypeName(result.pointType);
        row.sent = result.sentValue;
        row.converted = QString::number(result.orderIndex);
        row.ied = result.iedName;
        const auto attemptCount = std::count_if(
            attempts.cbegin(), attempts.cend(),
            [&result](const SequenceForwardingAttemptRecord &attempt) {
                return attempt.queueIndex == result.queueIndex;
            });
        row.reason = result.reason;
        if (attemptCount > 1) {
            const QString retryText = QStringLiteral("共%1次写入尝试").arg(attemptCount);
            row.reason = row.reason.isEmpty()
                ? retryText : row.reason + QStringLiteral("；") + retryText;
        }
        row.testTime = result.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        data.rows.append(row);
    }

    return output;
}

} // namespace SequenceForwardingReportBuilder
