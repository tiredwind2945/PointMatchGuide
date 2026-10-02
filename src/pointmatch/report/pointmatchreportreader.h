#pragma once
#include "report/reporttypes.h"
#include "pointmatch/masterstationsimulation/store/preacceptancetypes.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"
struct PointMatchReportSnapshot {
    ReportData data;
    QVector<PreAcceptanceRun> preAcceptanceRuns;
    PreAcceptanceRun preAcceptanceRun;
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
