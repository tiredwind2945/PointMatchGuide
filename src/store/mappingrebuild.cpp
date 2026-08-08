#include "store/mappingrebuild.h"

#include <QSqlDatabase>
#include <QVector>

#include "dbtypes.h"
#include "store/iedstore.h"
#include "store/mappingstore.h"
#include "store/pointtablestore.h"

namespace MappingRebuild {

namespace {
/// 仅保留当前工程的 master 点（PointTableStore 返回全库数据，需在此过滤）
QVector<MasterPointRecord> projectMasterPoints(const PointTableStore &ptStore, int projectId)
{
    QVector<MasterPointRecord> result;
    const auto all = ptStore.loadMasterPoints(projectId);
    for (const auto &mp : all)
        if (mp.projectId == projectId)
            result.append(mp);
    return result;
}
} // namespace

void rebuild(QSqlDatabase &conn, MappingStore &mapStore, IedStore &iedStore,
             PointTableStore &ptStore, int projectId, int flags,
             const std::function<void(int, int)> &progressCb,
             const std::function<void(const QString &)> &textCb)
{
    // 提前一次性加载全部关联数据，各步骤按需使用（避免重复查询）
    const auto scdPoints      = iedStore.loadAllScdPoints();
    const auto rcdPoints      = ptStore.loadAllRcdPoints();
    const auto projectMaster  = projectMasterPoints(ptStore, projectId);

    // RCD→SCD：需两侧都有数据才可匹配（RCD 导入 / SCD 写库共用）
    if ((flags & RcdToScd) && !rcdPoints.isEmpty() && !scdPoints.isEmpty()) {
        if (textCb) textCb(QStringLiteral("正在重建 RCD→SCD 映射..."));
        conn.transaction();
        mapStore.buildRcdToScdMapping(projectId, scdPoints, rcdPoints, progressCb);
        conn.commit();
    }
    // 主站→RCD：需主站点与 RCD 都有数据
    if ((flags & MasterToRcd) && !projectMaster.isEmpty() && !rcdPoints.isEmpty()) {
        if (textCb) textCb(QStringLiteral("正在重建 主站→RCD 映射..."));
        conn.transaction();
        mapStore.buildMasterToRcdMapping(projectId, projectMaster, rcdPoints, progressCb);
        conn.commit();
    }
    // 遥控/遥调：主站点与 SCD 遥控点按名称相似度匹配
    if ((flags & Control) && !projectMaster.isEmpty() && !scdPoints.isEmpty()) {
        if (textCb) textCb(QStringLiteral("正在匹配遥控/遥调点（名称相似度）..."));
        conn.transaction();
        mapStore.buildControlMappings(projectId, projectMaster, scdPoints, progressCb);
        conn.commit();
    }
}

} // namespace MappingRebuild
