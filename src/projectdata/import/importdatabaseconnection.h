#pragma once

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QVariant>

namespace ImportDatabase {

/// 打开导入 Worker 的独立工程库连接，并启用连接级完整性约束。
inline bool openProjectDatabase(QSqlDatabase &database, const QString &connectionName,
                                const QString &databasePath, QString *error)
{
    database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
    database.setDatabaseName(databasePath);
    if (!database.open()) {
        if (error)
            *error = QStringLiteral("无法打开工程数据库：%1").arg(database.lastError().text());
        return false;
    }

    QSqlQuery enableForeignKeys(database);
    if (!enableForeignKeys.exec(QStringLiteral("PRAGMA foreign_keys = ON"))) {
        if (error) {
            *error = QStringLiteral("无法启用工程数据库外键约束：%1")
                         .arg(enableForeignKeys.lastError().text());
        }
        database.close();
        return false;
    }

    QSqlQuery verifyForeignKeys(database);
    if (!verifyForeignKeys.exec(QStringLiteral("PRAGMA foreign_keys"))
        || !verifyForeignKeys.next() || verifyForeignKeys.value(0).toInt() != 1) {
        if (error)
            *error = QStringLiteral("工程数据库外键约束未生效。");
        database.close();
        return false;
    }

    return true;
}

} // namespace ImportDatabase
