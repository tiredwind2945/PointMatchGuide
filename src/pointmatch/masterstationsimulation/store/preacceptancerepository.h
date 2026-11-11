#pragma once
#include "preacceptancetypes.h"
#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"
struct PreAcceptanceWrite
{
    bool begin = false, resume = false;
    int runId = 0;
    PreAcceptanceRun run;
    QVector<PreAcceptanceEvent> events;
    QVector<MasterStationYxEvent> soeEvents;
    QVector<PreAcceptanceConfirmation> confirmations;
    QString finishState;
};
struct PreAcceptanceCompletion
{
    int runId = 0;
    QString error;
    PreAcceptanceRun run;
    int lastSequence = 0;
    bool soeCapture = false;
    QVector<PreAcceptanceConfirmation> confirmations;
};
class PreAcceptanceRepository final
{
public:
    static PreAcceptanceSnapshot read(const QString& directory);
    static PreAcceptanceCompletion write(const QString& directory, const PreAcceptanceWrite& request);
};
