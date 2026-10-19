#pragma once

#include <QString>
#include <QVector>

#include "report/reporttypes.h"
#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"

/// 对点模式专属的验收报告构建器（纯逻辑，可测试）
///
/// 按报告固化的模式汇总工程信息、厂站侧执行结果及该模式允许的验证结果，
/// 供报告工作台展示与 Excel/PDF 导出使用。
///
/// 该类型是跨模式聚合入口，可以读取各模式的公开结果，但不属于底层 common。
/// 通用输出数据和 Writer 仍由 src/report 提供。
class PointMatchReportBuilder
{
public:
    /// 消费同一工程快照；metadata 仅提供模式和工程信息，统计沿用原有规则。
    static ReportData buildSnapshot(ReportData metadata, const QVector<PointMappingRecord> &mappings,
                                    const QVector<BackendVerifyResult> &backendResults = {});
    static ReportData buildAutomatic(ReportData metadata, const BackendVerificationSnapshot &snapshot);
    /// 独立专项不改变本地执行结论；只有确切来源批次才允许附到逐点行。
    static void appendSoeEvidence(ReportData &data, const BackendVerificationSnapshot &snapshot,
                                  bool attachPointRows = false);
    static void appendBackendLogEvidence(ReportData &data, const BackendVerificationSnapshot &snapshot);
};
