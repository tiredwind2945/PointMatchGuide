#pragma once

#include "store/pointdata/pointdatarecords.h"

#include <QString>
#include <QVector>
#include <functional>

class QSqlDatabase;
class IedStore;
class MappingStore;
class PointTableStore;

// ====================================================================
// 工作线程内重建点映射的公共流程（RCD 导入 / SCD 写库共用，消除重复样板）
// ====================================================================
// 约定：调用方须已打开独立数据库连接，并已将三个 Store 绑定到该连接；
// 调用方负责事务边界；重建失败必须由调用方回滚导入事务。
namespace MappingRebuild {

/// 需要重建的映射类型（按位组合）
enum Flag {
    None        = 0,
    RcdToScd    = 1 << 0,   // RCD→SCD（按 Reference 匹配，所有 RCD 点均保留）
    MasterToRcd = 1 << 1,   // RCD→主站（按 point_type + 类型内点号匹配）
};

/// 根据标准化 Reference 把 SCD 点关联到以 RCD 为核心的映射记录。
int buildRcdToScdMapping(MappingStore &mapStore,
                         int projectId,
                         const QVector<ScdPointRecord> &scdPoints,
                         const QVector<RcdPointRecord> &rcdPoints,
                         const std::function<void(int, int)> &progressCb = {});

/// 根据点类型和类型内点号把主站点关联到 RCD 核心映射记录。
int buildMasterToRcdMapping(MappingStore &mapStore,
                            int projectId,
                            const QVector<MasterPointRecord> &masterPoints,
                            const QVector<RcdPointRecord> &rcdPoints,
                            const std::function<void(int, int)> &progressCb = {});

/// 重建入口。
/// @param conn       工作线程的独立数据库连接（须已打开）
/// @param mapStore   MappingStore（已绑定 conn）
/// @param iedStore   IedStore（已绑定 conn，用于加载 SCD 点位）
/// @param ptStore    PointTableStore（已绑定 conn，用于加载 RCD/主站点）
/// @param projectId  当前工程 ID
/// @param flags      需要重建的映射类型组合
/// @param progressCb 进度回调（done/total）
/// @param textCb     阶段文本回调（进度框标签）
bool rebuild(QSqlDatabase &conn,
             MappingStore &mapStore,
             IedStore &iedStore,
             PointTableStore &ptStore,
             int projectId,
             int flags,
             const std::function<void(int, int)> &progressCb,
             const std::function<void(const QString &)> &textCb,
             QString *error = nullptr);

} // namespace MappingRebuild
