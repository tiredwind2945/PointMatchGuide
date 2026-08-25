#pragma once

#include <QDateTime>
#include <QVector>

#include "dbtypes.h"
#include "include/dataparsers.h"

/// 站内远动后台验证：以主站点表名称为依据，一对一比较模拟主站遥信和后台日志。
class BackendVerifier
{
public:
    static QVector<BackendVerifyResult> verify(
        const QVector<MasterStationYxEvent> &masterEvents,
        const QVector<HistoryEvent> &backendEvents,
        const QVector<PointMappingRecord> &mappings,
        double nameThreshold = 0.5,
        int timeWindowSec = 60);
};
