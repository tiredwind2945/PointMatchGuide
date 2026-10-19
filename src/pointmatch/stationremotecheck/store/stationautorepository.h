#pragma once
#include "pointmatch/stationremotecheck/core/stationautoyx.h"
#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"

class StationAutoRepository final
{
public:
    static QString begin(const QString &directory, const BackendVerificationContext &, int &runId);
    static QString saveResults(const QString &directory, int runId, const QVector<StationAutoYxResult> &, const QString &actor);
    static QString resultJson(const StationAutoYxResult &);
    static QString saveInterval(const QString &directory, int intervalMs);
    static QString selectChild(const QString &directory, int masterId, int memberId);
};
