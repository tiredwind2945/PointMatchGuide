#pragma once

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"

#include <QtMath>

/// 主厂站自动对点映射准入策略，页面与业务引擎必须复用同一规则。
inline bool isMasterStationMappingStatusAccepted(const QString &status)
{
    return status.compare(QStringLiteral("AUTO"), Qt::CaseInsensitive) == 0
        || status.compare(QStringLiteral("MANUAL"), Qt::CaseInsensitive) == 0;
}

inline bool isMasterStationMappingExecutable(const PointMappingRecord &mapping, int commonAddress)
{
    // 主厂站自动对点的 104 IOA 由 RCD 类型内点号换算，主站表 IOA 不参与寻址。
    return mapping.id > 0 && mapping.masterPointId > 0 && mapping.rcdPointId > 0
        && mapping.scdPointId > 0 && mapping.rcdPointNo > 0
        && !mapping.scdReference.trimmed().isEmpty()
        && (mapping.masterAsdu <= 0 || mapping.masterAsdu == commonAddress)
        && (mapping.rcdPointType == PointType::YX || mapping.rcdPointType == PointType::YC)
        && mapping.rcdPointType == mapping.masterPointType
        && mapping.scdPointType == mapping.masterPointType
        && !mapping.rcdComposite
        && (mapping.rcdPointType != PointType::YX
            || mapping.rcdNegative == 0 || mapping.rcdNegative == 1)
        && (mapping.rcdPointType != PointType::YC
            || (qIsFinite(mapping.masterRatio) && mapping.masterRatio > 0.0))
        && isMasterStationMappingStatusAccepted(mapping.mappingStatus);
}
