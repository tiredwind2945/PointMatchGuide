#pragma once
#include "preacceptancetypes.h"
#include <QSqlDatabase>
class PreAcceptanceStore final
{
public:
    void setDatabase(const QSqlDatabase& db) { m_db = db; }
    bool createTables(QString *error = nullptr);
    static bool validateProtection(const QSqlDatabase &db,QString *error = nullptr);
    bool recoverInterrupted();
    int lastSequence(int runId, QString* error) const;
    bool resume(int runId, const QString& operatorName);
    bool lifecycle(int runId, const QString& action, const QString& operatorName);
    int begin(const PreAcceptanceRun& run);
    bool saveEvent(int runId, const PreAcceptanceEvent& event);
    bool confirm(int runId, const PreAcceptanceConfirmation& confirmation);
    bool finish(int runId, const QString& state, const QString& operatorName = QStringLiteral("系统"));
    QVector<PreAcceptanceRun> runs(bool terminalOnly, QString* error) const;
    PreAcceptanceRun run(int id, QString* error) const;
    QVector<PreAcceptanceEvent> events(int id, QString* error) const;
    QVector<PreAcceptanceConfirmation> confirmations(int id, QString* error) const;

private:
    QSqlDatabase m_db;
};
