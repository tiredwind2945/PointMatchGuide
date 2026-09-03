#include "simulation/core/simu104pointbuilder.h"

#include "projectdata/pointtypes.h"
#include "simulation/core/simu104mappingpolicy.h"

#include <QHash>
#include <algorithm>

QVector<Simu104Point> buildSimu104Points(
    const QVector<RcdPointRecord> &rcdPoints,
    const QVector<PointMappingRecord> &mappings)
{
    QHash<int, PointMappingRecord> mappingByRcdId;
    for (const PointMappingRecord &mapping : mappings) {
        if (mapping.rcdPointId > 0)
            mappingByRcdId.insert(mapping.rcdPointId, mapping);
    }

    QVector<Simu104Point> points;
    points.reserve(rcdPoints.size());
    for (const RcdPointRecord &rcd : rcdPoints) {
        if (rcd.id <= 0
            || rcd.pointType < PointType::YX || rcd.pointType > PointType::YT) {
            continue;
        }

        const PointMappingRecord mapping = mappingByRcdId.value(rcd.id);
        Simu104Point point;
        point.mappingId = mapping.id;
        point.rcdPointId = rcd.id;
        point.rcdPointNo = rcd.pointNo;
        point.rcdName = !rcd.description.isEmpty() ? rcd.description : rcd.name;
        point.rcdReference = rcd.reference;
        point.ioa = simu104RcdIoa(rcd.pointType, rcd.pointNo);
        point.iedName = mapping.iedName;
        point.pointType = rcd.pointType;
        point.quality = QStringLiteral("GOOD");
        if (mapping.checkStatus == QStringLiteral("PASS"))
            point.manualResult = QStringLiteral("已完成");
        else if (mapping.checkStatus == QStringLiteral("FAIL")
                 || mapping.checkStatus == QStringLiteral("TIMEOUT"))
            point.manualResult = QStringLiteral("未完成");
        points.append(point);
    }

    // RCD 基准顺序只由类型和类型内点号决定，避免映射变化导致界面行漂移。
    std::sort(points.begin(), points.end(),
              [](const Simu104Point &left, const Simu104Point &right) {
                  return left.pointType == right.pointType
                      ? left.rcdPointNo < right.rcdPointNo
                      : left.pointType < right.pointType;
              });
    return points;
}
