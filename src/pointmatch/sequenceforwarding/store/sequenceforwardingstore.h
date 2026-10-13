#pragma once

#include <QSqlDatabase>
#include <QHash>
#include <QVector>

#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

/// 顺序转发参数、运行摘要和逐点结果的 SQLite 存储。
///
/// 每一轮运行独立保存，避免页面刷新或后续运行覆盖历史结果。
class SequenceForwardingStore
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }
    bool createTables(QString *error = nullptr);
    static bool validateSchema(const QSqlDatabase &db,QString *error = nullptr);

    SequenceForwardingConfig loadConfig(int projectId, QString *error = nullptr) const;
    bool saveConfig(int projectId, const SequenceForwardingConfig &config);

    int beginRun(int projectId, int pointType, int totalCount,
                 const SequenceForwardingConfig &config, const QString &operatorName);
    /// 原子创建运行摘要和全量待执行点快照，避免停止后丢失未执行点的审计记录。
    int beginRunWithSnapshot(int projectId, int pointType,
                             const QVector<SequenceForwardingItem> &items,
                             const SequenceForwardingConfig &config,
                             const QString &operatorName);
    bool finishRun(int runId, const QString &state, int processedCount,
                   int succeededCount, int failedCount);
    /// 删除尚无写入尝试的空手动批次；已有审计记录的运行禁止删除。
    bool discardEmptyRun(int runId);
    /// 首次派发前写入；若异常退出，IN_PROGRESS 只能恢复为 UNKNOWN，不能冒充未执行。
    bool markPointStarted(int runId, int queueIndex);
    /// 查询失败时同样返回 true，防止在无法确认批次状态时改动目标。
    bool hasRunningRun(int projectId, QString *error = nullptr) const;
    bool saveResult(const SequenceForwardingResultRecord &result);
    bool saveAttempt(const SequenceForwardingAttemptRecord &attempt);
    QVector<SequenceForwardingAttemptRecord> loadAttempts(int runId, QString *error = nullptr) const;
    /// 按 RCD 点和冻结实际目标聚合成功 attempt，恢复同一目标的跨轮覆盖。
    SequenceForwardingAcceptanceByTarget loadAcceptanceProgress(
        int projectId, QString *error = nullptr) const;
    SequenceForwardingRunRecord loadLatestRun(int projectId) const;
    /// 按时间倒序读取可供报告页选择的历史运行。
    QVector<SequenceForwardingRunRecord> loadRuns(int projectId, int limit = 100, QString *error = nullptr) const;
    QVector<SequenceForwardingResultRecord> loadResults(int runId, QString *error = nullptr) const;
    /// 工程重新打开时收口上次异常退出遗留的 RUNNING 运行。
    bool recoverInterruptedRuns(int projectId);

private:
    QSqlDatabase m_db;
};
