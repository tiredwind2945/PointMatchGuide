#pragma once
#include "backendverificationstore.h"
#include "store/pointdata/pointdatarecords.h"
#include <QString>

struct BackendCaptureWrite {
    QString directory, operatorName, reason;
    int runId=-1;
    QVector<MasterStationYxEvent> events;
    bool strict=false, finish=false, completed=false;
};
struct BackendCaptureWriteResult {
    int runId=-1;
    QString error;
    QDateTime startedAt, finishedAt;
};

// Every call owns a connection on the caller's thread; no schema creation or global project state.
class BackendVerificationRepository
{
public:
    static BackendVerificationSnapshot read(const QString &directory, int runId = -1);
    static BackendVerificationSnapshot readRevision(const QString &directory,int runId,int checkRevisionId);
    static BackendVerificationSnapshot readHistoryRevision(const QString &directory,int runId,int historyRevisionId);
    static BackendVerificationSnapshot readSoe(const QString &directory, const QString &sourceKind, const QString &sourceRunId);
    static QString beginCapture(const QString &directory, const BackendVerificationContext &, int &runId);
    static QString captureSoe(const QString &directory, int runId, const MasterStationYxEvent &);
    static QString finishCapture(const QString &directory, int runId, bool completed, const QString &reason, const QString &operatorName = {});
    static QString capture(const QString &directory, int &runId, const MasterStationYxEvent &event, const QString &operatorName = {});
    static QString finish(const QString &directory, int runId);
    static BackendCaptureWriteResult writeCapture(const BackendCaptureWrite &);
    static QString replaceHistory(const QString &directory, int runId, const QVector<BackendHistoryEventRecord> &, const QString &source, const QString &sha256 = {}, const QString &operatorName = {});
    static QString replaceResults(const QString &directory, int runId, const QVector<BackendVerifyResult> &,
                                  const QString &checkKind = QStringLiteral("LOG"),
                                  double threshold = 0.5, int windowSeconds = 60, int toleranceMs = 0, const QString &operatorName = {});
};
