#pragma once

#include <QString>
#include <functional>

class QSqlDatabase;
class IedStore;
class MappingStore;
class PointTableStore;

// ====================================================================
// 工作线程内重建点映射的公共流程（RCD 导入 / SCD 写库共用，消除重复样板）
// ====================================================================
// 约定：调用方须已打开独立数据库连接，并已将三个 Store 绑定到该连接；
// 本模块负责加载关联数据、按需在独立事务中执行各类映射重建。
namespace MappingRebuild {

/// 需要重建的映射类型（按位组合）
enum Flag {
    None        = 0,
    RcdToScd    = 1 << 0,   // RCD→SCD（按 point_type + point_no 匹配）
    MasterToRcd = 1 << 1,   // 主站→RCD（按 point_type + IOA 匹配）
    Control     = 1 << 2,   // 遥控/遥调（名称相似度匹配）
};

/// 重建入口。
/// @param conn       工作线程的独立数据库连接（须已打开）
/// @param mapStore   MappingStore（已绑定 conn）
/// @param iedStore   IedStore（已绑定 conn，用于加载 SCD 点位）
/// @param ptStore    PointTableStore（已绑定 conn，用于加载 RCD/主站点）
/// @param projectId  当前工程 ID
/// @param flags      需要重建的映射类型组合
/// @param progressCb 进度回调（done/total）
/// @param textCb     阶段文本回调（进度框标签）
void rebuild(QSqlDatabase &conn,
             MappingStore &mapStore,
             IedStore &iedStore,
             PointTableStore &ptStore,
             int projectId,
             int flags,
             const std::function<void(int, int)> &progressCb,
             const std::function<void(const QString &)> &textCb);

} // namespace MappingRebuild
