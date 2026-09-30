#include "reportauditstore.h"
#include "configstore.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlQuery>
#include <QSqlError>
#include <QUuid>
#include <functional>
namespace {
QString database(const QString &path,bool create,const std::function<QString(QSqlDatabase&)> &work)
{
    if(!create&&!QFileInfo::exists(path))return QStringLiteral("找不到本机报告审计库。");
    if(create&&!QDir().mkpath(QFileInfo(path).absolutePath()))return QStringLiteral("无法创建审计库目录。");
    const auto name="qml-report-audit-"+QUuid::createUuid().toString();QString error;
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",name);db.setDatabaseName(path);
        db.setConnectOptions(create?"QSQLITE_BUSY_TIMEOUT=1000":"QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
        if(!db.open())error=db.lastError().text();else error=work(db);
    }
    QSqlDatabase::removeDatabase(name);return error;
}
QString details(const QString &path,const QString &hash){return QStringLiteral("file=%1;sha256=%2").arg(QFileInfo(path).absoluteFilePath(),hash);}
}
QString ReportAuditStore::record(const QString &path,const QString &id,const QString &signer,const QString &report,const QString &hash,int userId)
{
    return database(path,true,[&](QSqlDatabase &db){
        ConfigStore store;store.setDatabase(db);store.createTables();
        if(!db.transaction())return db.lastError().text();
        SecurityAuditEntry entry;entry.userId=userId;entry.username=signer;entry.target=id;entry.result="SUCCESS";entry.action="SIGN_REPORT";entry.details=userId>0?QStringLiteral("已登录账号签署"):QStringLiteral("本地操作员签署");
        if(!store.appendSecurityAudit(entry)){db.rollback();return QStringLiteral("报告签署审计写入失败。");}
        entry.action="SEAL_REPORT";entry.details=details(report,hash);
        if(!store.appendSecurityAudit(entry)){db.rollback();return QStringLiteral("报告封存审计写入失败。");}
        if(!db.commit())return db.lastError().text();return QString();
    });
}
QString ReportAuditStore::verify(const QString &path,const QString &id,const QString &report,const QString &hash)
{
    return database(path,false,[&](QSqlDatabase &db){
        QSqlQuery q(db);q.prepare("SELECT details FROM security_audit_log WHERE action='SEAL_REPORT' AND result='SUCCESS' AND target=?");q.addBindValue(id);
        if(!q.exec())return q.lastError().text();
        while(q.next())if(q.value(0).toString()==details(report,hash))return QString();
        return QStringLiteral("报告未匹配本机封存审计，无法确认完整性。");
    });
}
