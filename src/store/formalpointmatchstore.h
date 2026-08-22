#pragma once

#include "core/formalpointmatchengine.h"

#include <QSqlDatabase>
#include <QVector>

/// 最近一次主厂站自动对点运行摘要，供报告页展示运行状态和耗时。
struct FormalPointMatchRunRecord
{
    int id = 0;
    int projectId = 0;
    QDateTime startedAt;
    QDateTime finishedAt;
    QString state;

    bool isValid() const { return id > 0; }
};

/// 主厂站自动对点运行及点级处理记录存储。
class FormalPointMatchStore
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }
    void createTables();

    int beginRun(int projectId);
    bool finishRun(int runId, const QString &state);
    bool saveResult(int runId, int projectId, const FormalPointMatchResult &result);
    FormalPointMatchRunRecord loadLatestRun(int projectId) const;
    QVector<FormalPointMatchResult> loadLatestResults(int projectId) const;

private:
    QSqlDatabase m_db;
};
