#include "simulation/core/simu61850pointbuilder.h"

#include "projectdata/pointtypes.h"

QVector<Simu61850Point> buildSimu61850Points(
    const QVector<ScdPointRecord> &scdPoints)
{
    QVector<Simu61850Point> points;
    points.reserve(scdPoints.size());
    for (const ScdPointRecord &source : scdPoints) {
        if (source.pointType < PointType::YX || source.pointType > PointType::YT)
            continue;

        Simu61850Point point;
        point.iedName = source.iedName;
        point.lnClass = source.lnClass;
        point.lnInst = source.lnInst;
        point.fc = source.fc;
        point.doName = source.doName;
        point.daName = source.daName;
        point.reference = source.reference;
        point.desc = source.description;
        point.cdc = source.remark;
        point.pointType = source.pointType;
        points.append(point);
    }
    return points;
}

QVector<Simu61850Point> buildSimu61850Points(const QVector<IEDInfo> &ieds)
{
    QVector<Simu61850Point> points;
    for (const IEDInfo &ied : ieds) {
        points.reserve(points.size() + ied.points.size());
        for (const Point &source : ied.points) {
            const int pointType = pointTypeFromFc(source.fc);
            if (pointType < PointType::YX || pointType > PointType::YT
                || source.reference.trimmed().isEmpty()) {
                continue;
            }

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
            point.pointType = pointType;
            points.append(point);
        }
    }
    return points;
}
