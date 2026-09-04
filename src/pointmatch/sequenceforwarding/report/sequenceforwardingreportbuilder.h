#pragma once

#include <QString>
#include <QVector>

#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"
#include "report/reporttypes.h"

/// 报告构建所需的工程上下文，由界面适配层从当前工程会话中提取。
struct SequenceForwardingReportContext
{
    QString projectName;
    QString station;
    QString createTime;
    QString generatedTime;
};

/// 同时返回按逐点结果校准后的运行摘要，供页面和导出复用同一统计口径。
struct SequenceForwardingReportBuildResult
{
    ReportData report;
    SequenceForwardingRunRecord summarizedRun;
};

/// 顺序转发报告聚合（纯逻辑，无 Store、文件或 Widget 依赖）。
namespace SequenceForwardingReportBuilder {

SequenceForwardingReportBuildResult build(
    const SequenceForwardingReportContext &context,
    const SequenceForwardingRunRecord &run,
    const QVector<SequenceForwardingResultRecord> &results,
    const QVector<SequenceForwardingAttemptRecord> &attempts);

} // namespace SequenceForwardingReportBuilder
