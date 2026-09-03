#pragma once

#include "projectdata/pointtypes.h"

/// 主站模拟使用 RCD 类型内点号换算 IEC 104 IOA，不读取主站点表地址。
inline int simu104RcdIoa(int pointType, int rcdPointNo)
{
    if (pointType < PointType::YX || pointType > PointType::YT || rcdPointNo <= 0)
        return 0;
    return normalize104Ioa(pointType, rcdPointNo);
}
