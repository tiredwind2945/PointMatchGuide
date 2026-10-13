#pragma once
#include <QSqlDatabase>
#include <QStringList>
#include <QVector>
#include <QMap>
class QSqlQuery;

namespace StoreSchema {
struct TableColumns { QString name; QStringList columns; };
// Missing tables may be created; existing tables must already contain current fields.
bool validateColumns(const QSqlDatabase& db, const QVector<TableColumns>& tables,
    bool allowMissingTables, QString* error = nullptr);
bool execute(QSqlQuery& query, const QString& sql, QString* error = nullptr);
QString normalizeSql(QString sql);
bool validateTriggers(const QSqlDatabase& db,const QMap<QString,QString>& definitions,QString* error = nullptr);
bool validateTables(const QSqlDatabase& db,const QMap<QString,QString>& definitions,bool allowMissing,QString* error = nullptr);
}
