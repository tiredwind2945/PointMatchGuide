#pragma once

#include "dbtypes.h"

/// 主站模拟表格的 RCD→主站映射状态。
enum class Simu104MappingState {
    Unmapped,
    TypeMismatch,
    Mapped
};

/// 判断 RCD 基准行是否具备可用于 IEC 104 操作的主站地址。
/// RCD 行始终可展示；只有 Mapped 状态允许收发与控制。
inline Simu104MappingState simu104MappingState(const PointMappingRecord &mapping)
{
    if (mapping.rcdPointId <= 0 || mapping.masterPointId <= 0 || mapping.masterIoa <= 0)
        return Simu104MappingState::Unmapped;
    if (mapping.rcdPointType != mapping.masterPointType)
        return Simu104MappingState::TypeMismatch;
    return Simu104MappingState::Mapped;
}

