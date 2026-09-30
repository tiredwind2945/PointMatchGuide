#pragma once
#include "backendverificationstore.h"
#include "store/pointdata/pointdatarecords.h"
#include <QString>

// Every call owns a connection on the caller's thread; no schema creation or global project state.
class BackendVerificationRepository
{
public:
    static BackendVerificationSnapshot read(const QString &directory, int runId = -1);
    static QString capture(const QString &directory, int &runId, const MasterStationYxEvent &event);
    static QString finish(const QString &directory, int runId);
    static QString replaceHistory(const QString &directory, int runId, const QVector<BackendHistoryEventRecord> &, const QString &source);
    static QString replaceResults(const QString &directory, int runId, const QVector<BackendVerifyResult> &);
};
