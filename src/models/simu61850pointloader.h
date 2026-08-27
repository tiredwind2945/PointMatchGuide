#pragma once

#include "dbtypes.h"
#include "simu61850model.h"

namespace Iec61850Simu {

/// 将解析层 SCD 快照规范化为模拟器点表。
/// 数据入口不同（工程数据库/独立 SCD）时，后续统一使用 Simu61850Point。
inline QVector<Simu61850Point> pointsFromScd(const QVector<IEDInfo> &ieds)
{
    QVector<Simu61850Point> points;
    for (const IEDInfo &ied : ieds) {
        points.reserve(points.size() + ied.points.size());
        for (const Point &source : ied.points) {
            const int type = pointTypeFromFc(source.fc);
            if (type < PointType::YX || type > PointType::YT
                    || source.reference.trimmed().isEmpty())
                continue;

            Simu61850Point point;
            point.iedName = !source.iedName.trimmed().isEmpty()
                                ? source.iedName : ied.name;
            point.lnClass = source.lnClass;
            point.lnInst = source.lnInst;
            point.fc = source.fc;
            point.doName = source.doName;
            point.daName = source.daName;
            point.reference = source.reference;
            point.desc = source.desc;
            point.cdc = source.cdc;
            point.pointType = type;
            points.append(point);
        }
    }
    return points;
}

} // namespace Iec61850Simu
