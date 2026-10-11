#include "storeschema.h"
#include <QDebug>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {
bool fail(QString* error, const QString& message)
{
    if (error) *error = message;
    else qWarning().noquote() << message;
    return false;
}
}
bool StoreSchema::validateColumns(const QSqlDatabase& db, const QVector<TableColumns>& tables,
    bool allowMissingTables, QString* error)
{
    if (error) error->clear();
    if (!db.isValid() || !db.isOpen())
        return fail(error, QStringLiteral("工程数据库未打开。"));
    QStringList issues;
    for (const auto& table : tables) {
        QString identifier = table.name;
        identifier.replace('"', "\"\"");
        QSqlQuery query(db);
        if (!query.exec(QStringLiteral("PRAGMA table_info(\"%1\")").arg(identifier)))
            return fail(error, QStringLiteral("无法读取表 %1 结构：%2")
                .arg(table.name, query.lastError().text()));
        QSet<QString> actual;
        while (query.next()) actual.insert(query.value(1).toString());
        if (actual.isEmpty()) {
            if (!allowMissingTables) issues.append(QStringLiteral("缺少表 %1").arg(table.name));
            continue;
        }
        QStringList missing;
        for (const auto& column : table.columns)
            if (!actual.contains(column)) missing.append(column);
        if (!missing.isEmpty())
            issues.append(QStringLiteral("%1 缺少字段 %2").arg(table.name, missing.join(QStringLiteral("、"))));
    }
    if (issues.isEmpty()) return true;
    return fail(error, QStringLiteral("工程数据库不是当前表结构：%1。"
        "本程序不迁移历史库，请使用当前版本新建工程后重新导入。")
        .arg(issues.join(QStringLiteral("；"))));
}
bool StoreSchema::execute(QSqlQuery& query, const QString& sql, QString* error)
{
    if (query.exec(sql)) return true;
    return fail(error, QStringLiteral("工程表初始化失败：%1").arg(query.lastError().text()));
}
