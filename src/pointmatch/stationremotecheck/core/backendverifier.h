#pragma once

#include <QDateTime>
#include <QVector>

#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"
#include "store/pointdata/pointdatarecords.h"
#include "integration/powercomm/dataparsers.h"

/// 站内远动后台验证：以主站点表名称为依据，一对一比较模拟主站遥信和后台日志。
class BackendVerifier
{
public:
    static QVector<BackendVerifyResult> verify(
        const QVector<MasterStationYxEvent> &masterEvents,
        const QVector<HistoryEvent> &backendEvents,
        const QVector<PointMappingRecord> &mappings,
        double nameThreshold = 0.5,
        int timeWindowSec = 60, bool masterBaseline = false, int soeToleranceMs = -1);
    static QVector<BackendVerifyResult> verifyAutomatic(const BackendVerificationSnapshot &snapshot,
        const QVector<HistoryEvent> &events, double nameThreshold, int timeWindowSec, int soeToleranceMs = -1);

    /// 严格 SOE 核对；完整源端时标不可由接收时刻替代。
    static QVector<BackendVerifyResult> verifySoe(
        const QVector<MasterStationYxEvent> &masterEvents,
        const QVector<HistoryEvent> &backendEvents,
        const BackendVerificationContext &context,
        double nameThreshold, int timeWindowSec, int toleranceMs);
};
