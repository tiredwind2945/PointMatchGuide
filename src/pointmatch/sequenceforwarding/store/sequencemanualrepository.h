#pragma once
#include "sequenceforwardingstore.h"
#include "store/configuration/configurationtypes.h"
struct SequenceManualSnapshot
{
    QVector<RcdPointRecord> points;
    QVector<MasterPointRecord> master;
    QVector<PointMappingRecord> mappings;
    QHash<QString, ScdPointRecord> scd;
    QVector<RcdMergedMemberRecord> members;
    QHash<int, SequenceForwardingAcceptanceProgress> acceptance;
    PointTableImportConfig offsets;
    SequenceForwardingConfig config;
    QString error;
};
struct SequenceManualWrite
{
    enum Kind
    {
        Begin,
        Mark,
        Save,
        Select,
        Config,
        Finish
    } kind = Begin;
    int runId = 0, queueIndex = 0, rcdPointId = 0, memberId = 0;
    QVector<SequenceForwardingItem> items;
    SequenceForwardingConfig config;
    QString operatorName, finishState;
    SequenceForwardingResultRecord result;
    QVector<SequenceForwardingAttemptRecord> attempts;
};
struct SequenceManualCompletion
{
    int runId = 0;
    QString error;
    QVector<SequenceForwardingResultRecord> results;
};
class SequenceManualRepository final
{
public:
    static SequenceManualSnapshot read(const QString& directory);
    static SequenceManualCompletion write(const QString& directory, const SequenceManualWrite& request);
};
