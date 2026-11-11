#pragma once

#include <QSqlDatabase>
#include <QVector>

#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"

/// 站内后台验证持久化：保存每轮模拟主站实收、后台日志及事件级比对结果。
class BackendVerificationStore
{
public:
    void setDatabase(const QSqlDatabase &database) { m_db = database; }
    bool createTables(QString *error = nullptr);
    static bool validateSchema(const QSqlDatabase &, QString *error = nullptr);

    int beginRun(int projectId, const BackendVerificationContext &context = {});
    int beginSoeRun(int projectId, const BackendVerificationContext &context);
    bool resumeSoeRun(int runId, const QString &operatorName = {});
    bool matchesContext(int runId, const BackendVerificationContext &context) const;
    bool finishCapture(int runId, bool completed, const QString &reason, const QString &operatorName = {},
                       QString *error = nullptr);
    BackendVerificationSnapshot loadMetadata(int runId, QString *error = nullptr) const;
    BackendVerificationSnapshot loadSnapshot(int runId, QString *error = nullptr) const;
    BackendVerificationSnapshot loadRevision(int runId, int checkRevisionId, QString *error = nullptr) const;
    BackendVerificationSnapshot loadHistoryRevision(int runId, int historyRevisionId, QString *error = nullptr) const;
    int relatedRunId(int projectId, const QString &sourceKind, const QString &sourceRunId, QString *error = nullptr) const;
    int latestLogRunId(int projectId, QString *error = nullptr) const;
    int latestSoeRunId(int projectId, QString *error = nullptr) const;
    bool finishRun(int runId);
    bool appendMasterEvent(int runId, const MasterStationYxEvent &event);
    bool appendMasterEvents(int runId, const QVector<MasterStationYxEvent> &events, QString *error = nullptr);
    bool appendAutomaticResult(int runId, const QString &resultJson, const QString &operatorName);
    bool appendAutomaticResults(int runId, const QVector<QString> &resultsJson,
                                const QString &operatorName, QString *error = nullptr);
    bool replaceHistoryEvents(int runId, const QVector<BackendHistoryEventRecord> &events,
                              const QString &sourceFile, bool invalidateResults = false,
                              const QString &sha256 = {}, const QString &operatorName = {});
    bool replaceResults(int runId, const QVector<BackendVerifyResult> &results,
                        const QString &checkKind = QStringLiteral("LOG"),
                        double threshold = 0.5, int windowSeconds = 60, int toleranceMs = 0, const QString &operatorName = {});

    int latestRunId(int projectId, QString *error = nullptr) const;
    QString runState(int runId, QString *error = nullptr) const;
    QString sourceFile(int runId, QString *error = nullptr) const;
    QVector<MasterStationYxEvent> loadMasterEvents(int runId, QString *error = nullptr) const;
    QVector<BackendHistoryEventRecord> loadHistoryEvents(int runId, QString *error = nullptr) const;
    QVector<BackendVerifyResult> loadResults(int runId, QString *error = nullptr) const;

private:
    bool appendLifecycle(int runId, const QString &action, const QString &state,
                         const QString &reason, const QString &operatorName, QString *error = nullptr);
    QVector<BackendHistoryEventRecord> historyEvents(int runId,int revisionId,QString *error) const;
    QVector<BackendVerifyResult> results(int runId,int revisionId,QString *error) const;
    bool loadArchive(BackendVerificationSnapshot &) const;
    QSqlDatabase m_db;
};
