#include "backendverificationrepository.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/mappingstore.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QUrl>
#include <QUuid>
#include <functional>

namespace {
QString withDatabase(const QString &directory, bool readOnly, const std::function<QString(QSqlDatabase&)> &operation)
{
    if (!QFileInfo(QDir(directory).filePath("project.db")).isFile()) return QStringLiteral("工程数据库不存在。");
    const QString name="qml-backend-"+QUuid::createUuid().toString(); QString error;
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",name);
        auto url=QUrl::fromLocalFile(QDir(directory).filePath("project.db")); url.setQuery(readOnly?"mode=ro":"mode=rw");
        db.setDatabaseName(url.toString(QUrl::FullyEncoded)); db.setConnectOptions("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open()) error=db.lastError().text();
        else error=operation(db);
    }
    QSqlDatabase::removeDatabase(name);return error;
}
}
BackendVerificationSnapshot BackendVerificationRepository::read(const QString &directory,int runId)
{
    BackendVerificationSnapshot s;s.directory=directory;
    s.error=withDatabase(directory,true,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();
        QString error;ProjectStore project;project.setDatabase(db);project.readProjectMetadata(&error);
        BackendVerificationStore store;store.setDatabase(db);
        if(error.isEmpty())s.runId=runId>0?runId:store.latestRunId(1,&error);
        if(error.isEmpty() && s.runId>0){
            s.state=store.runState(s.runId,&error);
            if(error.isEmpty())s.sourceFile=store.sourceFile(s.runId,&error);
            if(error.isEmpty())s.master=store.loadMasterEvents(s.runId,&error);
            if(error.isEmpty())s.history=store.loadHistoryEvents(s.runId,&error);
            if(error.isEmpty())s.results=store.loadResults(s.runId,&error);
            MappingStore mapping;mapping.setDatabase(db);
            if(error.isEmpty())s.mappings=mapping.loadPointMappings(1,&error);
        }
        db.rollback();return error;
    });return s;
}
QString BackendVerificationRepository::capture(const QString &directory,int &runId,const MasterStationYxEvent &event)
{
    int savedId=runId;
    const auto error=withDatabase(directory,false,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();
        BackendVerificationStore store;store.setDatabase(db);
        if(savedId<=0)savedId=store.beginRun(1);
        if(savedId<=0 || !store.appendMasterEvent(savedId,event)) {db.rollback();return QStringLiteral("任务遥信持久化失败，本轮不能进行后台比对。");}
        if(!db.commit())return db.lastError().text();return QString();
    });if(error.isEmpty())runId=savedId;return error;
}
QString BackendVerificationRepository::finish(const QString &directory,int runId)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){BackendVerificationStore store;store.setDatabase(db);return store.finishRun(runId)?QString():QStringLiteral("后台验证轮次结束状态保存失败。");});
}
QString BackendVerificationRepository::replaceHistory(const QString &directory,int runId,const QVector<BackendHistoryEventRecord>&events,const QString &source)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){BackendVerificationStore store;store.setDatabase(db);QString error;const auto state=store.runState(runId,&error);
        if(!error.isEmpty())return error;if(state!="CAPTURED" && state!="VERIFIED")return QStringLiteral("该轮次未完整采集，不能替换日志。");
        return store.replaceHistoryEvents(runId,events,source,true)?QString():QStringLiteral("后台日志保存失败，旧日志和结果已保留。");});
}
QString BackendVerificationRepository::replaceResults(const QString &directory,int runId,const QVector<BackendVerifyResult>&results)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){BackendVerificationStore store;store.setDatabase(db);QString error;const auto state=store.runState(runId,&error);
        if(!error.isEmpty())return error;if(state!="CAPTURED" && state!="VERIFIED")return QStringLiteral("该轮次未完整采集，不能保存比对结果。");
        return store.replaceResults(runId,results)?QString():QStringLiteral("比对结果保存失败，未覆盖原有记录。");});
}
