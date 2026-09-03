#pragma once

#include <QSqlDatabase>
#include <QVector>

#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"

/// 站内后台验证持久化：保存每轮模拟主站实收、后台日志及事件级比对结果。
class BackendVerificationStore
{
public:
    void setDatabase(const QSqlDatabase &database) { m_db = database; }
    void createTables();

    int beginRun(int projectId);
    bool finishRun(int runId);
    bool appendMasterEvent(int runId, const MasterStationYxEvent &event);
    bool replaceHistoryEvents(int runId, const QVector<BackendHistoryEventRecord> &events,
                              const QString &sourceFile);
    bool replaceResults(int runId, const QVector<BackendVerifyResult> &results);

    int latestRunId(int projectId) const;
    QString sourceFile(int runId) const;
    QVector<MasterStationYxEvent> loadMasterEvents(int runId) const;
    QVector<BackendHistoryEventRecord> loadHistoryEvents(int runId) const;
    QVector<BackendVerifyResult> loadResults(int runId) const;

private:
    QSqlDatabase m_db;
};
