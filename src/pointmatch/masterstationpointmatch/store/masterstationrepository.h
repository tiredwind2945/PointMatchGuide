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
    QString error;
};
struct MasterStationWrite
{
    bool begin = false;
    int runId = 0;
    QVector<MasterStationPointMatchResult> results;
    QString finishState;
};
struct MasterStationWriteResult
{
    int runId = 0;
    QString error;
};
class MasterStationRepository final
{
public:
    static MasterStationSnapshot read(const QString& directory);
    static MasterStationWriteResult write(const QString& directory, const MasterStationWrite& request);
    static QString selectChild(const QString& directory, int masterPointId, int memberId);
};
