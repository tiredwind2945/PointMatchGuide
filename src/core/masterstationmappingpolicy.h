#pragma once

#include "dbtypes.h"

#include <QtMath>

/// 主厂站自动对点映射准入策略，页面与业务引擎必须复用同一规则。
inline bool isMasterStationMappingStatusAccepted(const QString &status)
{
    return status.compare(QStringLiteral("AUTO"), Qt::CaseInsensitive) == 0
        || status.compare(QStringLiteral("MANUAL"), Qt::CaseInsensitive) == 0;
}

inline bool isMasterStationMappingExecutable(const PointMappingRecord &mapping, int commonAddress)
{
    return mapping.id > 0 && mapping.masterPointId > 0 && mapping.rcdPointId > 0
        && mapping.scdPointId > 0 && mapping.masterIoa > 0
        && !mapping.scdReference.trimmed().isEmpty()
        && (mapping.masterAsdu <= 0 || mapping.masterAsdu == commonAddress)
        && (mapping.masterPointType == PointType::YX || mapping.masterPointType == PointType::YC)
        && mapping.rcdPointType == mapping.masterPointType
        && mapping.scdPointType == mapping.masterPointType
        && (mapping.masterPointType != PointType::YC
            || (qIsFinite(mapping.masterRatio) && mapping.masterRatio > 0.0))
        && isMasterStationMappingStatusAccepted(mapping.mappingStatus);
}

inline bool isMasterStationMappingExecutable(const MasterStationPointRecord &point, int commonAddress)
{
    return point.mappingCount == 1 && point.mappingId > 0
        && point.rcdPointId > 0 && point.scdPointId > 0
        && point.masterIoa > 0 && !point.scdReference.trimmed().isEmpty()
        && (point.masterAsdu <= 0 || point.masterAsdu == commonAddress)
        && (point.masterPointType == PointType::YX || point.masterPointType == PointType::YC)
        && point.rcdPointType == point.masterPointType
        && point.scdPointType == point.masterPointType
        && (point.masterPointType != PointType::YC
            || (qIsFinite(point.masterRatio) && point.masterRatio > 0.0))
        && isMasterStationMappingStatusAccepted(point.mappingStatus);
}
