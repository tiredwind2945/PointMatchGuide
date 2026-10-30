#pragma once
#include "masterstationpointmatchstore.h"
#include "store/pointdata/pointdatarecords.h"
struct MasterStationSnapshot
{
    QVector<MasterPointRecord> master;
    QVector<RcdPointRecord> rcd;
    QVector<RcdMergedMemberRecord> members;
    QVector<ScdPointRecord> scd;
    QHash<int, ScdPointRecord> childTargets;
    QHash<int, int> childBindings;
    QVector<PointMappingRecord> mappings;
    QVector<MasterStationRoute> routes;
    QVector<MasterStationPointMatchResult> results;
    QJsonObject basis;
    int receiveIoaOffset = 0;
    QVector<MasterStationTaskPoint> taskPoints;
    MasterStationPointMatchRunRecord latestRun;
    QVector<MasterStationPointMatchRunSummary> runs;
    QVector<MasterStationTaskEvent> events;
    QString error;
};
struct MasterStationWrite
{
    bool begin = false;
    bool resume = false;
    int runId = 0;
    QVector<MasterStationPointMatchResult> results;
    QString finishState;
    QJsonObject basis;
    QString operatorName;
    QVector<MasterStationTaskPoint> taskPoints;
    QVector<MasterStationTaskEvent> events;
};
struct MasterStationWriteResult
{
    int runId = 0;
    bool rejected = false;
    QString error;
    MasterStationPointMatchRunRecord run;
    MasterStationPointMatchRunStatus status;
    QVector<MasterStationTaskEvent> events;
};
class MasterStationRepository final
{
public:
    static MasterStationSnapshot read(const QString& directory, int runId = 0);
    static MasterStationWriteResult write(const QString& directory, const MasterStationWrite& request);
    static QString selectChild(const QString& directory, int masterPointId, int memberId);
};
