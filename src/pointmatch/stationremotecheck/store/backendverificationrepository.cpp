#include "backendverificationrepository.h"
#include "stationcapturewritelock.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/metadata/reacceptancestore.h"
#include "pointmatch/stationremotecheck/core/stationautosummary.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>
#include <functional>
#include <QSet>
#include <QFile>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>

namespace {
QString automaticBasis(const BackendVerificationContext &context)
{
    QMap<int,int> files;
    for(const auto &value:context.basis.value("files").toArray()) {
        const auto file=value.toObject();const int type=file.value("file_type").toInt();
        if(type!=1 && type!=2 && type!=4)continue;
        const int id=file.value("id").toInt();if(id<=0 || files.contains(type))return {};
        files.insert(type,id);
    }
    if(!files.contains(1) || !files.contains(2) || !files.contains(4))return {};
    QJsonArray ids;for(int id:files)ids.append(id);
    return QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact));
}
bool saveAutomaticAcceptance(QSqlDatabase db,const BackendVerificationSnapshot &snapshot)
{
    if(snapshot.context.sourceKind!="STATION_AUTO_YX")return true;
    const auto frozen=automaticBasis(snapshot.context);
    if(frozen.isEmpty() || snapshot.context.basis.value("outputSequence").toString()!="0-1-0"
        || snapshot.context.channels.isEmpty() || !StationAutoSummary::completed(snapshot))return true;
    QHash<int,QHash<QString,QString>> phases;
    for(const auto &event:snapshot.lifecycle)if(event.action=="AUTO_RESULT") {
        const auto result=QJsonDocument::fromJson(event.reason.toUtf8()).object();
        phases[result.value("masterId").toInt()][result.value("stage").toString()]=result.value("status").toString();
    }
    for(const auto &row:StationAutoSummary::rows(snapshot)) {
        const auto &point=row.mapping;
        if(point.rcdPointId<=0 || point.masterIoa<=0 || point.masterIoa>0xffffff || !row.mappingReason.isEmpty())continue;
        const QStringList required=snapshot.context.basis.value("sequenceVersion").toInt()>=3
            ?QStringList{"INIT","ACTION","RESET"}:QStringList{"INIT","BASELINE","ACTION","RESET","FINAL"};
        bool full=true;for(const auto &stage:required)
            full &= phases.value(point.masterPointId).value(stage)=="PASS";
        const bool passed=row.status=="PASS" && full;
        if(!passed && (row.localStatus=="UNTESTED" || row.localStatus=="SKIP" || row.localStatus=="SENDING"))continue;
        if(!ReacceptanceStore::recordStationAuto(db,snapshot.runId,snapshot.checkRevisionId,point.masterPointType,
            point.masterIoa,point.masterPointName,point.scdReference,passed?QStringLiteral("PASS"):QStringLiteral("FAIL"),frozen))return false;
    }
    return true;
}
QString fileHash(const QString &path,QString *error)
{
    QFile file(path);if(!file.open(QIODevice::ReadOnly)){if(error)*error=QStringLiteral("后台日志副本无法读取：%1").arg(file.errorString());return {};}
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while(!file.atEnd()){const auto block=file.read(65536);if(block.isEmpty() && file.error()!=QFileDevice::NoError){if(error)*error=file.errorString();return {};}hash.addData(block);}
    return QString::fromLatin1(hash.result().toHex());
}
QString withDatabase(const QString &directory, bool readOnly, const std::function<QString(QSqlDatabase&)> &operation,
                     int busyTimeoutMs = 1000)
{
    if (!QFileInfo(QDir(directory).filePath("project.db")).isFile()) return QStringLiteral("工程数据库不存在。");
    const QString name="qml-backend-"+QUuid::createUuid().toString(); QString error;
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",name);
        auto url=QUrl::fromLocalFile(QDir(directory).filePath("project.db")); url.setQuery(readOnly?"mode=ro":"mode=rw");
        db.setDatabaseName(url.toString(QUrl::FullyEncoded));
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=%1").arg(busyTimeoutMs));
        if (!db.open()) error=db.lastError().text();
        else if(!BackendVerificationStore::validateSchema(db,&error)){}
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
            const int selected=s.runId;s=store.loadSnapshot(selected,&error);s.directory=directory;
        }
        db.rollback();return error;
    });return s;
}
QString BackendVerificationRepository::capture(const QString &directory,int &runId,const MasterStationYxEvent &event,const QString &operatorName)
{
    int savedId=runId;
    const auto error=withDatabase(directory,false,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();
        BackendVerificationStore store;store.setDatabase(db);
        if(savedId<=0){BackendVerificationContext context;context.operatorName=operatorName;
            MappingStore mappings;mappings.setDatabase(db);QString error;context.mappings=mappings.loadPointMappings(1,&error);
            if(!error.isEmpty()){db.rollback();return error;}savedId=store.beginRun(1,context);
        }
        if(savedId<=0 || !store.appendMasterEvent(savedId,event)) {db.rollback();return QStringLiteral("任务遥信持久化失败，本轮不能进行后台比对。");}
        if(!db.commit())return db.lastError().text();return QString();
    });if(error.isEmpty())runId=savedId;return error;
}
QString BackendVerificationRepository::finish(const QString &directory,int runId)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){BackendVerificationStore store;store.setDatabase(db);return store.finishRun(runId)?QString():QStringLiteral("后台验证轮次结束状态保存失败。");});
}
BackendCaptureWriteResult BackendVerificationRepository::writeCapture(const BackendCaptureWrite &request)
{
    QMutexLocker lock(&stationCaptureWriteMutex());
    BackendCaptureWriteResult result;result.runId=request.runId;
    int selected=request.runId;
    result.error=withDatabase(request.directory,false,[&](QSqlDatabase &db){
        // Reserve the writer before reading metadata; a deferred read-to-write upgrade
        // can fail immediately against another checkpoint writer despite the busy timeout.
        QSqlQuery begin(db);
        if(!begin.exec("BEGIN IMMEDIATE"))return begin.lastError().text();
        BackendVerificationStore store;store.setDatabase(db);
        if(selected<=0 && !request.events.isEmpty() && !request.strict){
            BackendVerificationContext context;context.operatorName=request.operatorName;
            MappingStore mappings;mappings.setDatabase(db);QString error;
            context.mappings=mappings.loadPointMappings(1,&error);
            if(!error.isEmpty()){db.rollback();return error;}
            selected=store.beginRun(1,context);
        }
        if(selected<=0){
            if(request.events.isEmpty() && !request.strict){db.rollback();return QString();}
            db.rollback();return QStringLiteral("采集轮次不存在，证据未保存。");
        }
        QString error;const auto metadata=store.loadMetadata(selected,&error);
        if(!error.isEmpty() || metadata.state!="RUNNING" || (metadata.checkKind=="SOE")!=request.strict){
            db.rollback();return error.isEmpty()?QStringLiteral("采集轮次状态或类型不匹配。"):error;
        }
        if(request.strict){
            const QSet<int> channels(metadata.context.channels.cbegin(),metadata.context.channels.cend());
            const QSet<quint32> ioas(metadata.context.expectedIoas.cbegin(),metadata.context.expectedIoas.cend());
            for(const auto &event:request.events)if(!channels.contains(event.channel) || !ioas.contains(event.ioa) || !event.receivedTime.isValid()){
                db.rollback();return QStringLiteral("SOE 样本不属于冻结任务或缺少接收时刻。");
            }
        }
        if(!store.appendMasterEvents(selected,request.events,&error)){
            db.rollback();return error;
        }
        if(request.finish && !store.finishCapture(selected,request.completed,request.reason,request.operatorName,&error)){
            db.rollback();return QStringLiteral("SOE/后台采集终态保存失败：%1").arg(error);
        }
        result.startedAt=metadata.startedAt;
        if(request.finish){
            const auto finished=store.loadMetadata(selected,&error);
            if(!error.isEmpty()){db.rollback();return error;}
            result.finishedAt=finished.finishedAt;
        }
        if(!db.commit())return db.lastError().text();return QString();
    },stationCaptureBusyTimeoutMs);
    if(result.error.isEmpty())result.runId=selected;
    else result.error=QStringLiteral("采集证据保存失败，请停止验收并重试保存：%1").arg(result.error);
    return result;
}
QString BackendVerificationRepository::replaceHistory(const QString &directory,int runId,const QVector<BackendHistoryEventRecord>&events,const QString &source,const QString &sha256,const QString &operatorName)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){BackendVerificationStore store;store.setDatabase(db);QString error;const auto state=store.runState(runId,&error);
        if(!error.isEmpty())return error;if(state!="CAPTURED" && state!="VERIFIED")return QStringLiteral("该轮次未完整采集，不能替换日志。");
        QString digestError;const auto digest=fileHash(source,&digestError);if(!digestError.isEmpty())return digestError;
        if(!sha256.isEmpty() && digest!=sha256)return QStringLiteral("后台日志副本在登记前发生变化，旧修订已保留。");
        if(!db.transaction())return db.lastError().text();
        const auto previous=store.loadMetadata(runId,&error);
        if(!error.isEmpty() || !store.replaceHistoryEvents(runId,events,source,true,digest,operatorName)
            || (previous.context.sourceKind=="STATION_AUTO_YX" && !ReacceptanceStore::invalidateStationAuto(db,runId,previous.checkRevisionId))) {
            db.rollback();return QStringLiteral("后台日志保存失败，旧日志和结果已保留。");
        }
        if(!db.commit())return db.lastError().text();return QString();});
}
QString BackendVerificationRepository::replaceResults(const QString &directory,int runId,const QVector<BackendVerifyResult>&results,
    const QString &checkKind,double threshold,int windowSeconds,int toleranceMs,const QString &operatorName)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){BackendVerificationStore store;store.setDatabase(db);QString error;const auto state=store.runState(runId,&error);
        if(!error.isEmpty())return error;if(state!="CAPTURED" && state!="VERIFIED")return QStringLiteral("该轮次未完整采集，不能保存比对结果。");
        const auto snapshot=store.loadMetadata(runId,&error);if(!error.isEmpty())return error;
        const auto digest=fileHash(snapshot.sourceFile,&error);if(!error.isEmpty())return error;
        if(snapshot.sourceSha256.isEmpty() || digest!=snapshot.sourceSha256)return QStringLiteral("后台日志副本 SHA-256 不符，拒绝追加核对结论。");
        if(!db.transaction())return db.lastError().text();
        if(!store.replaceResults(runId,results,checkKind,threshold,windowSeconds,toleranceMs,operatorName)) {
            db.rollback();return QStringLiteral("比对结果保存失败，未覆盖原有记录。");
        }
        const auto saved=store.loadSnapshot(runId,&error);
        if(!error.isEmpty() || !saveAutomaticAcceptance(db,saved)) {
            db.rollback();return QStringLiteral("版本重验结果保存失败，核对修订未提交。");
        }
        if(!db.commit())return db.lastError().text();return QString();});
}

BackendVerificationSnapshot BackendVerificationRepository::readSoe(const QString &directory,const QString &kind,const QString &id)
{
    BackendVerificationSnapshot s;s.directory=directory;
    s.error=withDatabase(directory,true,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();
        BackendVerificationStore store;store.setDatabase(db);QString error;
        const int run=store.relatedRunId(1,kind,id,&error);
        if(error.isEmpty() && run>0){s=store.loadSnapshot(run,&error);s.directory=directory;}
        db.rollback();return error;
    });return s;
}
QString BackendVerificationRepository::beginCapture(const QString &directory,const BackendVerificationContext &context,int &runId)
{
    if(context.sourceKind.trimmed().isEmpty() || context.sourceRunId.trimmed().isEmpty()
        || context.operatorName.trimmed().isEmpty() || context.channels.isEmpty() || context.expectedIoas.isEmpty())
        return QStringLiteral("SOE 来源批次、操作员、参与通道及冻结点集不能为空。");
    QSet<int> channels;QSet<quint32> ioas;
    for(int id:context.channels){if(id<0 || id>3 || channels.contains(id))return QStringLiteral("SOE 参与通道无效或重复。");channels.insert(id);}
    for(quint32 ioa:context.expectedIoas){if(!ioa || ioa>0xffffff || ioas.contains(ioa))return QStringLiteral("SOE 冻结点地址无效或重复。");ioas.insert(ioa);}
    int selected=-1;
    const auto error=withDatabase(directory,false,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();
        BackendVerificationStore store;store.setDatabase(db);QString detail;
        selected=store.relatedRunId(1,context.sourceKind,context.sourceRunId,&detail);
        if(!detail.isEmpty()){db.rollback();return detail;}
        if(selected>0){
            if(!store.matchesContext(selected,context)){db.rollback();return QStringLiteral("SOE 冻结依据、映射或通道已变化，不能续采原批次。");}
            if(!store.resumeSoeRun(selected,context.operatorName)){db.rollback();return QStringLiteral("SOE 续采状态保存失败，旧记录已保留。");}
        }else selected=store.beginSoeRun(1,context);
        if(selected<=0){db.rollback();return QStringLiteral("SOE 空轮次创建失败，不能使用此前结论。");}
        if(!db.commit())return db.lastError().text();return QString();
    });if(error.isEmpty())runId=selected;return error;
}
QString BackendVerificationRepository::captureSoe(const QString &directory,int runId,const MasterStationYxEvent &event)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();
        BackendVerificationStore store;store.setDatabase(db);QString error;const auto snapshot=store.loadMetadata(runId,&error);
        if(!error.isEmpty()){db.rollback();return error;}
        if(snapshot.checkKind!="SOE" || snapshot.state!="RUNNING"){db.rollback();return QStringLiteral("SOE 轮次未在采集中。");}
        if(!snapshot.context.channels.contains(event.channel) || !snapshot.context.expectedIoas.contains(event.ioa)
            || !event.receivedTime.isValid()){db.rollback();return QStringLiteral("SOE 样本不属于冻结任务或缺少接收时刻。");}
        if(!store.appendMasterEvent(runId,event)){db.rollback();return QStringLiteral("SOE 样本保存失败，请停止验收并处理保存故障。");}
        if(!db.commit())return db.lastError().text();return QString();
    });
}
QString BackendVerificationRepository::finishCapture(const QString &directory,int runId,bool completed,const QString &reason,const QString &operatorName)
{
    return withDatabase(directory,false,[&](QSqlDatabase &db){BackendVerificationStore store;store.setDatabase(db);
        return store.finishCapture(runId,completed,reason,operatorName)?QString():QStringLiteral("SOE/后台采集终态保存失败。");});
}

BackendVerificationSnapshot BackendVerificationRepository::readRevision(const QString &directory,int runId,int revisionId)
{
    BackendVerificationSnapshot s;s.directory=directory;
    s.error=withDatabase(directory,true,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();BackendVerificationStore store;store.setDatabase(db);QString error;
        s=store.loadRevision(runId,revisionId,&error);s.directory=directory;db.rollback();return error;
    });return s;
}
BackendVerificationSnapshot BackendVerificationRepository::readHistoryRevision(const QString &directory,int runId,int revisionId)
{
    BackendVerificationSnapshot s;s.directory=directory;
    s.error=withDatabase(directory,true,[&](QSqlDatabase &db){
        if(!db.transaction())return db.lastError().text();BackendVerificationStore store;store.setDatabase(db);QString error;
        s=store.loadHistoryRevision(runId,revisionId,&error);s.directory=directory;db.rollback();return error;
    });return s;
}
