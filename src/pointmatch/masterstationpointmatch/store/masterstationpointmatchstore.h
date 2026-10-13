#pragma once

#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"
#include "pointmatch/masterstationpointmatch/core/masterstationtask.h"

#include <QSqlDatabase>
#include <QHash>
#include <QSet>
#include <QVector>
#include <QJsonObject>

/// 不含冻结依据和点集的运行状态，供保存回执及摘要列表使用。
struct MasterStationPointMatchRunStatus
{
    int id = 0;
    int projectId = 0;
    QDateTime startedAt;
    QDateTime finishedAt;
    QString state;
    QString taskId;
    QString operatorName;
    quint64 lastSequence = 0;

    bool isValid() const { return id > 0; }
};

/// 历史选择只保存摘要；Gate 点身份用于无接收方时核对恢复命令的任务范围。
struct MasterStationPointMatchRunSummary : MasterStationPointMatchRunStatus
{
    int pointCount = 0;
    bool hasFrozenBasis = false;
    QSet<int> communicationPointIds;
};

/// 只有选中的任务读取完整冻结依据和点集。
struct MasterStationPointMatchRunRecord : MasterStationPointMatchRunStatus
{
    QJsonObject basis;
    QVector<MasterStationTaskPoint> points;
};

MasterStationPointMatchRunSummary summarizeMasterStationRun(const MasterStationPointMatchRunRecord &run);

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
    MasterStationPointMatchRunStatus loadRunStatus(int runId, QString *error = nullptr) const;
    QVector<MasterStationPointMatchRunSummary> loadRunSummaries(int projectId, QString *error = nullptr) const;
    MasterStationPointMatchRunRecord loadRun(int runId, QString *error = nullptr) const;
    QVector<MasterStationPointMatchResult> loadResults(int runId, QString *error = nullptr) const;
    QVector<MasterStationTaskEvent> loadEvents(int runId, QString *error = nullptr) const;
    MasterStationPointMatchRunRecord loadLatestRun(int projectId, QString *error = nullptr) const;
    QVector<MasterStationPointMatchResult> loadLatestResults(int projectId, QString *error = nullptr) const;

private:
    QSqlDatabase m_db;
};
