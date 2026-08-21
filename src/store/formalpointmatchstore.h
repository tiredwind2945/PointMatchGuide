#pragma once

#include "core/formalpointmatchengine.h"

#include <QSqlDatabase>
#include <QVector>

/// 主厂站自动对点运行及点级处理记录存储。
class FormalPointMatchStore
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }
    void createTables();

    int beginRun(int projectId);
    bool finishRun(int runId, const QString &state);
    bool saveResult(int runId, int projectId, const FormalPointMatchResult &result);
    QVector<FormalPointMatchResult> loadLatestResults(int projectId) const;

private:
    QSqlDatabase m_db;
};
