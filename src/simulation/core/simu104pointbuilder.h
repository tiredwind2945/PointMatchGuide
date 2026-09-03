#pragma once

#include "simulation/core/simulationpointtypes.h"
#include "store/pointdata/pointdatarecords.h"

#include <QVector>

/// 把 Store 查询记录转换成 IEC 104 模拟点表快照。
QVector<Simu104Point> buildSimu104Points(
    const QVector<RcdPointRecord> &rcdPoints,
    const QVector<PointMappingRecord> &mappings);
