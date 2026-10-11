#pragma once
#include <QSqlDatabase>
#include <QStringList>
#include <QVector>
class QSqlQuery;

namespace StoreSchema {
struct TableColumns { QString name; QStringList columns; };
// Missing tables may be created; existing tables must already contain current fields.
bool validateColumns(const QSqlDatabase& db, const QVector<TableColumns>& tables,
    bool allowMissingTables, QString* error = nullptr);
bool execute(QSqlQuery& query, const QString& sql, QString* error = nullptr);
}
