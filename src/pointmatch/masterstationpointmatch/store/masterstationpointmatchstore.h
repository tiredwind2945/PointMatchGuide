#pragma once

#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"

#include <QSqlDatabase>
#include <QHash>
#include <QVector>

/// 最近一次主厂站自动对点运行摘要，供报告页展示运行状态和耗时。
struct MasterStationPointMatchRunRecord
{
    int id = 0;
    int projectId = 0;
    QDateTime startedAt;
    QDateTime finishedAt;
    QString state;

    bool isValid() const { return id > 0; }
};

/// 主厂站自动对点运行及点级处理记录存储。
class MasterStationPointMatchStore
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }
    void createTables();

    QHash<int, int> loadChildBindings(int projectId, QString *error = nullptr) const;
    bool selectChild(int projectId, int masterPointId, int memberId);

    int beginRun(int projectId);
    bool recoverInterruptedRuns(int projectId);
    bool finishRun(int runId, const QString &state);
    bool saveResult(int runId, int projectId, const MasterStationPointMatchResult &result);
    MasterStationPointMatchRunRecord loadLatestRun(int projectId, QString *error = nullptr) const;
    QVector<MasterStationPointMatchResult> loadLatestResults(int projectId, QString *error = nullptr) const;

private:
    QSqlDatabase m_db;
};
