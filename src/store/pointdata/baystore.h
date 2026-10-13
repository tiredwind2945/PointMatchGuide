#pragma once
#include "bayrecords.h"
#include "pointdatarecords.h"
#include <QSqlDatabase>

/// Explicit engineering bay identities. Names are never inferred from point text.
class BayStore final
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }
    bool createTables(QString *error = nullptr);
    bool validateSchema(QString *error = nullptr) const;
    int saveBay(int projectId, const QString &name, QString *error = nullptr);
    // A savepoint keeps multi-point replacement atomic, including inside an import transaction.
    bool assign(int projectId, BayPointSource source, const QVector<int> &pointIds,
        int bayId, QString *error = nullptr);
    QVector<BayRecord> loadBays(int projectId, QString *error = nullptr) const;
    QVector<PointBayBinding> loadBindings(int projectId, QString *error = nullptr) const;
    bool hydrate(QVector<RcdPointRecord> &points, QString *error = nullptr) const;
    bool hydrate(QVector<MasterPointRecord> &points, QString *error = nullptr) const;
    bool hydrate(QVector<PointMappingRecord> &points, QString *error = nullptr) const;
    bool hydrate(QVector<MasterStationPointRecord> &points, int projectId,
        QString *error = nullptr) const;

private:
    QSqlDatabase m_db;
};
