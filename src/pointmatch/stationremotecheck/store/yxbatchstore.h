#pragma once
#include <QSqlDatabase>
#include <QVariantMap>
class YxBatchStore final
{
public:
    void setDatabase(const QSqlDatabase& db) { m_db=db; }
    bool createTables(QString *error = nullptr);
    static bool validateProtection(const QSqlDatabase &db,QString *error = nullptr);
    static QVariantList list(const QString& directory, QString* error = nullptr);
    static QVariantMap read(const QString& directory, const QString& runId, QString* error);
    static QString save(const QString& directory, const QVariantMap& batch, const QVariantMap& point = {});
private:
    QSqlDatabase m_db;
};
