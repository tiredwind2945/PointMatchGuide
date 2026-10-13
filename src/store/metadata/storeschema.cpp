#include "storeschema.h"
#include <QDebug>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QRegularExpression>

namespace {
bool fail(QString* error, const QString& message)
{
    if (error) *error = message;
    else qWarning().noquote() << message;
    return false;
}
bool validateDefinitions(const QSqlDatabase &db,const QString &type,const QMap<QString,QString> &definitions,bool allowMissing,QString *error)
{
    if(!db.isValid() || !db.isOpen())return fail(error,QStringLiteral("工程数据库未打开。"));
    if(error)error->clear();QSqlQuery query(db);query.prepare("SELECT sql FROM sqlite_master WHERE type=? AND name=?");
    for(auto it=definitions.cbegin();it!=definitions.cend();++it){
        query.bindValue(0,type);query.bindValue(1,it.key());
        if(!query.exec())return fail(error,query.lastError().text());
        if(!query.next()){if(allowMissing)continue;return fail(error,QStringLiteral("工程数据库缺少保护结构：%1").arg(it.key()));}
        if(StoreSchema::normalizeSql(query.value(0).toString())!=StoreSchema::normalizeSql(it.value()))
            return fail(error,QStringLiteral("工程数据库保护结构定义不符：%1；请使用当前版本新建工程。").arg(it.key()));
    }
    return true;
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
QString StoreSchema::normalizeSql(QString sql)
{
    sql.remove(QRegularExpression(QStringLiteral("\\bIF\\s+NOT\\s+EXISTS\\b"),QRegularExpression::CaseInsensitiveOption));
    QString normalized;QChar quote;
    for(int index=0;index<sql.size();++index){
        const auto character=sql[index];
        if(!quote.isNull()){
            normalized.append(character);
            if(character==quote){if(index+1<sql.size() && sql[index+1]==quote)normalized.append(sql[++index]);else quote={};}
        }else if(character=='\'' || character=='"'){quote=character;normalized.append(character);}
        else if(!character.isSpace())normalized.append(character.toLower());
    }
    // CHECK 字符串与 RAISE 内容保持原值，不能把不同字面量归一化为相同保护。
    while(normalized.endsWith(';'))normalized.chop(1);return normalized;
}
bool StoreSchema::validateTriggers(const QSqlDatabase &db,const QMap<QString,QString> &definitions,QString *error)
{return validateDefinitions(db,QStringLiteral("trigger"),definitions,false,error);}
bool StoreSchema::validateTables(const QSqlDatabase &db,const QMap<QString,QString> &definitions,bool allowMissing,QString *error)
{return validateDefinitions(db,QStringLiteral("table"),definitions,allowMissing,error);}
