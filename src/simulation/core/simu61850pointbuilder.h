#pragma once

#include "integration/powercomm/dataparsers.h"
#include "simulation/core/simulationpointtypes.h"
#include "store/pointdata/pointdatarecords.h"

#include <QVector>

/// 把工程库中的 SCD 点记录转换成 IEC 61850 模拟点表快照。
QVector<Simu61850Point> buildSimu61850Points(
    const QVector<ScdPointRecord> &scdPoints);

/// 把独立工具解析得到的 SCD 快照转换成同一模型输入。
QVector<Simu61850Point> buildSimu61850Points(const QVector<IEDInfo> &ieds);
