#pragma once
#include "report/reporttypes.h"
#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"
#include "pointmatch/masterstationsimulation/store/preacceptancetypes.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
struct PointMatchReportSnapshot {
    ReportData data;
    BackendVerificationSnapshot soe;
    BackendVerificationSnapshot backendLog;
    QVector<PreAcceptanceRun> preAcceptanceRuns;
    PreAcceptanceRun preAcceptanceRun;
    QVector<MasterStationPointMatchRunSummary> masterStationRuns;
    MasterStationPointMatchRunRecord masterStationRun;
    QVector<MasterStationPointMatchResult> masterStationResults;
    QVector<MasterStationTaskEvent> masterStationEvents;
    QVector<SequenceForwardingRunRecord> runs;
    SequenceForwardingRunRecord sequenceRun;
    QVector<SequenceForwardingResultRecord> sequenceResults;
    QVector<SequenceForwardingAttemptRecord> sequenceAttempts;
    QString directory, error;
};
class PointMatchReportReader {
public:
    static PointMatchReportSnapshot read(const QString &directory, int runId = 0);
    /// 一致的已提交只读快照，不占工程任务锁；调用方须丢弃工程或输入变化前的结果。
    static PointMatchReportSnapshot readCommitted(const QString &directory, int runId = 0);
private:
    static PointMatchReportSnapshot readSnapshot(const QString &directory, int runId, bool protectProject);
};
