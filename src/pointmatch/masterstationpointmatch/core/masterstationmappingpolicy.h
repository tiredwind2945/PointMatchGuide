#pragma once

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"
#include "projectdata/matching/gatewaynetworkpolicy.h"

struct MasterStationRoute
{
    PointMappingRecord mapping;
    int childMemberId = 0;
    bool communicationControl = false;

    bool isChild() const { return childMemberId > 0; }
};

/// 主厂站自动对点映射准入策略，页面与业务引擎必须复用同一规则。
inline bool isMasterStationMappingStatusAccepted(const QString &status)
{
    return status.compare(QStringLiteral("AUTO"), Qt::CaseInsensitive) == 0
        || status.compare(QStringLiteral("MANUAL"), Qt::CaseInsensitive) == 0;
}

inline bool isMasterStationIoaValid(int pointType, int ioa)
{
    return ioa > 0 && normalize104Ioa(pointType, ioa) <= 0xFFFFFF;
}

inline bool isMasterStationMappingExecutable(const PointMappingRecord &mapping, int commonAddress)
{
    // 接收地址以主站表 IOA 为准；RCD 点号只用于普通点映射和展示。
    return mapping.id > 0 && mapping.masterPointId > 0 && mapping.rcdPointId > 0
        && mapping.scdPointId > 0 && mapping.rcdPointNo > 0
        && isMasterStationIoaValid(mapping.masterPointType, mapping.masterIoa)
        && !mapping.scdReference.trimmed().isEmpty()
        && (mapping.masterAsdu <= 0 || mapping.masterAsdu == commonAddress)
        && (mapping.rcdPointType == PointType::YX || mapping.rcdPointType == PointType::YC)
        && mapping.rcdPointType == mapping.masterPointType
        && mapping.scdPointType == mapping.masterPointType
        && !mapping.rcdComposite
        && (mapping.rcdPointType != PointType::YX
            || mapping.rcdNegative == 0 || mapping.rcdNegative == 1)
        && isMasterStationMappingStatusAccepted(mapping.mappingStatus);
}

inline bool isMasterStationRouteExecutable(const MasterStationRoute &route, int commonAddress)
{
    const auto &mapping = route.mapping;
    if (route.communicationControl) {
        const auto target = gatewayNetworkTarget(mapping.scdReference);
        return !route.isChild() && target.isValid()
            && mapping.scdReference == mapping.scdReference.trimmed()
            && mapping.scdReference == mapping.rcdReference
            && target.iedName == mapping.iedName
            && mapping.masterPointId > 0 && mapping.rcdPointId > 0
            && isMasterStationIoaValid(mapping.masterPointType, mapping.masterIoa)
            && (mapping.masterAsdu <= 0 || mapping.masterAsdu == commonAddress)
            && mapping.masterPointType == PointType::YX
            && mapping.rcdPointType == PointType::YX && mapping.rcdNegative == 0
            && !mapping.rcdComposite
            && isMasterStationMappingStatusAccepted(mapping.mappingStatus);
    }
    if (!route.isChild())
        return isMasterStationMappingExecutable(mapping, commonAddress);
    return mapping.masterPointId > 0
        && isMasterStationIoaValid(mapping.masterPointType, mapping.masterIoa)
        && mapping.rcdPointId > 0
        && mapping.scdPointId > 0 && !mapping.scdReference.trimmed().isEmpty()
        && mapping.rcdComposite
        && (mapping.masterAsdu <= 0 || mapping.masterAsdu == commonAddress)
        && (mapping.masterPointType == PointType::YX || mapping.masterPointType == PointType::YC)
        && mapping.scdPointType == mapping.masterPointType;
}
