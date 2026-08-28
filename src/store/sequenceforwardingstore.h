#pragma once

#include <QSqlDatabase>
#include <QVector>

#include "core/sequenceforwardingtypes.h"

/// 顺序转发参数、运行摘要和逐点结果的 SQLite 存储。
///
/// 每一轮运行独立保存，避免页面刷新或后续运行覆盖历史结果。
class SequenceForwardingStore
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }
    void createTables();

    SequenceForwardingConfig loadConfig(int projectId) const;
    bool saveConfig(int projectId, const SequenceForwardingConfig &config);

    int beginRun(int projectId, int pointType, int totalCount,
                 const SequenceForwardingConfig &config, const QString &operatorName);
    bool finishRun(int runId, const QString &state, int processedCount,
                   int succeededCount, int failedCount);
    bool saveResult(const SequenceForwardingResultRecord &result);
    bool saveAttempt(const SequenceForwardingAttemptRecord &attempt);
    QVector<SequenceForwardingAttemptRecord> loadAttempts(int runId) const;
    SequenceForwardingRunRecord loadLatestRun(int projectId) const;
    QVector<SequenceForwardingRunRecord> loadLatestRuns(int projectId) const;
    QVector<SequenceForwardingResultRecord> loadResults(int runId) const;

private:
    QSqlDatabase m_db;
};
