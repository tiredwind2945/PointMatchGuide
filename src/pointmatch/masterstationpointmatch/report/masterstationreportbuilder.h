#pragma once

#include <QVector>

#include "report/reporttypes.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"

/// 主厂站自动对点报告聚合（纯逻辑，无 Store/DB 依赖，可独立测试）。
///
/// 与跨模式 PointMatchReportBuilder::build 拆分，便于测试独立覆盖状态映射和统计口径，
/// 而不必链接数据库门面。
namespace PointMatchReport {

/// 纯逻辑构建主厂站报告。
ReportData buildMasterStation(const ReportData &base,
                              const MasterStationPointMatchRunRecord &run,
                              const QVector<MasterStationPointMatchResult> &results,
                              const QVector<MasterStationTaskEvent> &events = {});

}  // namespace PointMatchReport
