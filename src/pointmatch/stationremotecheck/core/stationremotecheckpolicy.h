#pragma once

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"

/// 站内远动校核的点位选择规则。该模式只以 RCD 点号确定 104 通信地址。
namespace StationRemoteCheckPolicy {

inline int pointType(const PointMappingRecord &mapping)
{
    return mapping.rcdPointType;
}

inline int protocolIoa(const PointMappingRecord &mapping)
{
    return normalize104Ioa(mapping.rcdPointType, mapping.rcdPointNo);
}

inline bool hasRcdScdMapping(const PointMappingRecord &mapping)
{
    const int type = pointType(mapping);
    return mapping.id > 0 && mapping.rcdPointId > 0 && mapping.rcdPointNo > 0
        && type >= PointType::YX && type <= PointType::YT
        && mapping.scdPointId > 0 && mapping.scdPointType == type
        && !mapping.scdReference.trimmed().isEmpty();
}

inline bool matchesScope(const PointMappingRecord &mapping, const QString &scope)
{
    if (scope == QLatin1String("MANUAL"))
        return hasRcdScdMapping(mapping)
            && mapping.mappingStatus == QLatin1String("MANUAL");
    if (scope == QLatin1String("AUTO"))
        return hasRcdScdMapping(mapping)
            && mapping.mappingStatus != QLatin1String("MANUAL");
    if (scope == QLatin1String("UNMAPPED"))
        return !hasRcdScdMapping(mapping);
    return true;
}

} // namespace StationRemoteCheckPolicy
