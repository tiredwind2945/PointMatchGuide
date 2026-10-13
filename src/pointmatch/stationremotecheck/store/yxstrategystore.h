#pragma once
#include <QSqlDatabase>
#include <QVariantMap>
class YxStrategyStore final
{
public:
    void setDatabase(const QSqlDatabase& db) { m_db=db; }
    bool createTables(QString *error = nullptr);
    static bool validateProtection(const QSqlDatabase &db,QString *error = nullptr);
    static QVariantMap latest(const QString& directory, int mappingId, QString* error);
    static QString save(const QString& directory, const QVariantMap& snapshot);
    // 调用方持有事务，便于与批次进度原子提交。
    static QString saveInTransaction(QSqlDatabase db, const QVariantMap& snapshot);
    static QString strategyName(const QVariantMap& snapshot);
    static QString evidence(const QVariantMap& snapshot);
private:
    QSqlDatabase m_db;
};
