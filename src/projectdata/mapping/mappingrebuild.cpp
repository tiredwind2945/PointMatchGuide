#include "projectdata/mapping/mappingrebuild.h"

#include <QSqlDatabase>
#include <QMap>
#include <QSet>
#include <QVector>

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"
#include "projectdata/matching/refmatcher.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"

namespace MappingRebuild {

int buildRcdToScdMapping(MappingStore &mapStore,
                         int projectId,
                         const QVector<ScdPointRecord> &scdPoints,
                         const QVector<RcdPointRecord> &rcdPoints,
                         const std::function<void(int, int)> &progressCb)
{
    // 索引保留重复候选，只有唯一完整匹配才能形成自动关联。
    QVector<RefMatcher::Entry> entries;
    entries.reserve(scdPoints.size());
    for (const auto &point : scdPoints) {
        entries.append({point.reference, point.fc, point.iedName, point.ldInst,
                        point.id, !point.daName.isEmpty()});
    }
    const RefMatcher::Index index(entries);

    QMap<int, PointMappingRecord> mappingsByRcd;
    const auto currentMappings = mapStore.loadPointMappings(projectId);
    for (const auto &mapping : currentMappings)
        mappingsByRcd.insert(mapping.rcdPointId, mapping);

    int count = 0;
    const int total = rcdPoints.size();
    for (int i = 0; i < total; ++i) {
        const auto &rcdPoint = rcdPoints.at(i);
        int scdPointId = 0;
        if (RefMatcher::signalKind(rcdPoint.reference,
                                   !rcdPoint.mergedReferences.isEmpty())
            == RefMatcher::SignalKind::Standard) {
            const auto match = index.match(rcdPoint.reference);
            if (match.complete())
                scdPointId = match.candidates.first().id;
        }

        const auto mappingIt = mappingsByRcd.constFind(rcdPoint.id);
        if (mappingIt != mappingsByRcd.cend()) {
            const auto &mapping = mappingIt.value();
            // 人工映射优先，自动重建不得覆盖用户选择。
            if (mapping.mappingStatus != QStringLiteral("MANUAL")) {
                if (!mapStore.updateMappingRecord(mapping.id, scdPointId, rcdPoint.id,
                                                  mapping.masterPointId,
                                                  QStringLiteral("UNMAPPED")))
                    return -1;
                ++count;
            }
        } else {
            const int mappingId = mapStore.savePointMapping(
                projectId, scdPointId, rcdPoint.id, 0, 0,
                scdPointId > 0 ? 1.0 : 0.0, QStringLiteral("UNMAPPED"));
            if (mappingId <= 0)
                return -1;
            ++count;
        }

        if (progressCb)
            progressCb(i + 1, total);
    }
    return count;
}

int buildMasterToRcdMapping(MappingStore &mapStore,
                            int projectId,
                            const QVector<MasterPointRecord> &masterPoints,
                            const QVector<RcdPointRecord> &rcdPoints,
                            const std::function<void(int, int)> &progressCb)
{
    // RCD 与主站点都按类型内点号编号，协议 IOA 不参与本阶段匹配。
    QMap<QPair<int, int>, int> rcdIdsByTypeAndNumber;
    for (const auto &rcdPoint : rcdPoints) {
        if (rcdPoint.pointType >= PointType::YX && rcdPoint.pointType <= PointType::YT)
            rcdIdsByTypeAndNumber[{rcdPoint.pointType, rcdPoint.pointNo}] = rcdPoint.id;
    }

    const auto currentMappings = mapStore.loadPointMappings(projectId);
    QMap<int, PointMappingRecord> mappingsByRcd;
    for (const auto &mapping : currentMappings)
        mappingsByRcd.insert(mapping.rcdPointId, mapping);

    int count = 0;
    const int total = masterPoints.size();
    QSet<int> attachedRcdIds;
    for (int i = 0; i < total; ++i) {
        const auto &masterPoint = masterPoints.at(i);
        if (masterPoint.pointType < PointType::YX || masterPoint.pointType > PointType::YT)
            continue;

        const int rcdPointId = rcdIdsByTypeAndNumber.value(
            {masterPoint.pointType, masterPoint.masterPointNo}, 0);
        // 主站孤立点不生成占位行；同一 RCD 只接受首个确定关联。
        if (rcdPointId == 0 || attachedRcdIds.contains(rcdPointId)) {
            if (progressCb)
                progressCb(i + 1, total);
            continue;
        }
        attachedRcdIds.insert(rcdPointId);

        const auto mappingIt = mappingsByRcd.constFind(rcdPointId);
        if (mappingIt != mappingsByRcd.cend()) {
            const auto &mapping = mappingIt.value();
            if (mapping.mappingStatus != QStringLiteral("MANUAL")) {
                const QString status = mapping.scdPointId > 0
                    ? QStringLiteral("AUTO")
                    : QStringLiteral("UNMAPPED");
                if (!mapStore.updateMappingRecord(mapping.id, mapping.scdPointId,
                                                  rcdPointId, masterPoint.id, status))
                    return -1;
                ++count;
            }
        } else {
            const int mappingId = mapStore.savePointMapping(
                projectId, 0, rcdPointId, masterPoint.id, 0, 0.0,
                QStringLiteral("UNMAPPED"));
            if (mappingId <= 0)
                return -1;
            ++count;
        }

        if (progressCb)
            progressCb(i + 1, total);
    }

    // 本次主站点表没有覆盖的自动映射解除旧主站关联；人工映射保持不变。
    for (const auto &mapping : currentMappings) {
        if (mapping.mappingStatus == QStringLiteral("MANUAL")
            || attachedRcdIds.contains(mapping.rcdPointId)) {
            continue;
        }
        if (!mapStore.updateMappingRecord(mapping.id, mapping.scdPointId,
                                          mapping.rcdPointId, 0,
                                          QStringLiteral("UNMAPPED")))
            return -1;
    }
    return count;
}

bool rebuild(QSqlDatabase &conn, MappingStore &mapStore, IedStore &iedStore,
             PointTableStore &ptStore, int projectId, int flags,
             const std::function<void(int, int)> &progressCb,
             const std::function<void(const QString &)> &textCb,
             QString *error)
{
    Q_UNUSED(conn);
    if (error)
        error->clear();
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    // 提前一次性加载全部关联数据，各步骤按需使用（避免重复查询）
    const auto scdPoints      = iedStore.loadAllScdPoints();
    const auto rcdPoints      = ptStore.loadAllRcdPoints();
    const auto projectMaster  = ptStore.loadMasterPoints(projectId);   // 工程库为单工程，库内 master 点即属当前工程

    // RCD 是唯一行基准；即使尚未导入 SCD，也必须为全部 RCD 点建立核心行。
    if ((flags & RcdToScd) && !rcdPoints.isEmpty()) {
        if (textCb) textCb(QStringLiteral("正在重建 RCD→SCD 映射..."));
        if (buildRcdToScdMapping(mapStore, projectId, scdPoints, rcdPoints, progressCb) < 0)
            return fail(QStringLiteral("重建 RCD→SCD 映射失败。"));
    }
    // RCD→主站：需主站点与 RCD 都有数据
    if ((flags & MasterToRcd) && !projectMaster.isEmpty() && !rcdPoints.isEmpty()) {
        if (textCb) textCb(QStringLiteral("正在关联 RCD→主站点表..."));
        if (buildMasterToRcdMapping(mapStore, projectId, projectMaster, rcdPoints, progressCb) < 0)
            return fail(QStringLiteral("重建 RCD→主站点表映射失败。"));
    }
    return true;
}

} // namespace MappingRebuild
