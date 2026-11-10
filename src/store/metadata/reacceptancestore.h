#pragma once
#include <QSqlDatabase>
#include <QVariantList>

// Version-bound retest ledger. Mutations participate in the caller's import/result transaction.
class ReacceptanceStore final
{
public:
    static bool createTables(QSqlDatabase db, QString *error = nullptr);
    static QVariantList capture(QSqlDatabase db, QString *error);
    static bool create(QSqlDatabase db, int fileType, const QVariantList &points, QString *error);
    static bool recordMapping(QSqlDatabase db, qint64 evidenceId);
    static bool recordManual(QSqlDatabase db, qint64 evidenceId, int runId, int type, int ioa, const QString &status);
    static QString basis(QSqlDatabase db, QString *error);
    static bool recordStationAuto(QSqlDatabase db, int runId, int checkId, int type, int ioa,
                                  const QString &name, const QString &reference, const QString &status,
                                  const QString &frozenBasis);
    static bool invalidateStationAuto(QSqlDatabase db, int runId, int checkId);
    static QVariantList tasks(QSqlDatabase db, QString *error);
    static QStringList reportNotes(QSqlDatabase db, QString *error);
private:
    static bool record(QSqlDatabase db, const QString &source, int type, int ioa,
                       const QString &status, qint64 evidenceId, int runId);
};
