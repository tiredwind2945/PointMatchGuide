#pragma once

#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"
#include "pointmatch/masterstationpointmatch/core/masterstationtask.h"

#include <QSqlDatabase>
#include <QHash>
#include <QVector>
#include <QJsonObject>

/// 最近一次主厂站自动对点运行摘要，供报告页展示运行状态和耗时。
struct MasterStationPointMatchRunRecord
{
    int id = 0;
    int projectId = 0;
    QDateTime startedAt;
    QDateTime finishedAt;
    QString state;
    QString taskId;
    QString operatorName;
    QJsonObject basis;
    QVector<MasterStationTaskPoint> points;
    quint64 lastSequence = 0;

    bool isValid() const { return id > 0; }
};

/// 主厂站自动对点运行及点级处理记录存储。
class MasterStationPointMatchStore
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }
    bool createTables(QString *error = nullptr);
    static bool validateSchema(const QSqlDatabase &db, QString *error = nullptr);

    QHash<int, int> loadChildBindings(int projectId, QString *error = nullptr) const;
    bool selectChild(int projectId, int masterPointId, int memberId);

    int beginRun(int projectId, const QJsonObject &basis = {},
                 const QVector<MasterStationTaskPoint> &points = {},
                 const QString &operatorName = {});
    bool resumeRun(int runId, const QJsonObject &basis, const QString &operatorName,
                   QString *error = nullptr);
    bool recoverInterruptedRuns(int projectId, const QString &operatorName = {});
    bool finishRun(int runId, const QString &state, const QString &operatorName = {});
    bool saveResult(int runId, int projectId, const MasterStationPointMatchResult &result);
    bool appendEvent(int runId, const MasterStationTaskEvent &event);
    MasterStationPointMatchRunRecord loadRun(int runId, QString *error = nullptr) const;
    QVector<MasterStationPointMatchRunRecord> loadRuns(int projectId, QString *error = nullptr) const;
    QVector<MasterStationPointMatchResult> loadResults(int runId, QString *error = nullptr) const;
    QVector<MasterStationTaskEvent> loadEvents(int runId, QString *error = nullptr) const;
    MasterStationPointMatchRunRecord loadLatestRun(int projectId, QString *error = nullptr) const;
    QVector<MasterStationPointMatchResult> loadLatestResults(int projectId, QString *error = nullptr) const;

private:
    QSqlDatabase m_db;
};
