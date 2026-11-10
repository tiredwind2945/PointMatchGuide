#include "backendverificationtask.h"
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/stationremotecheck/report/backendverificationexport.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QTemporaryDir>
#include <cmath>
#include <QCryptographicHash>
#include <QStringList>

namespace {
QString sourceHash(const QString &path,QString &error)
{
    QFile file(path);if(!file.open(QIODevice::ReadOnly)){error=QStringLiteral("后台日志副本无法读取：%1").arg(file.errorString());return {};}
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while(!file.atEnd()){const auto block=file.read(65536);if(block.isEmpty() && file.error()!=QFileDevice::NoError){error=file.errorString();return {};}hash.addData(block);}
    return QString::fromLatin1(hash.result().toHex());
}
bool verifySource(const BackendVerificationSnapshot &snapshot,QString &error)
{
    const auto digest=sourceHash(snapshot.sourceFile,error);if(!error.isEmpty())return false;
    if(snapshot.sourceSha256.isEmpty() || digest!=snapshot.sourceSha256){error=QStringLiteral("后台日志副本 SHA-256 与冻结修订不符，拒绝核对；既有过程记录保留。");return false;}
    return true;
}
bool acquire(QLockFile &lock, BackendVerificationCompletion &out)
{
    lock.setStaleLockTime(0);
    if(lock.tryLock(0))return true;
    out.error=QStringLiteral("工程正在执行任务，请稍后重试。");return false;
}
bool read(const QString &directory,int id,BackendVerificationCompletion &out)
{
    if(id<=0){out.error=QStringLiteral("请先完成站内遥信对点，采集实际收到的任务遥信。");return false;}
    out.snapshot=BackendVerificationRepository::read(directory,id);out.error=out.snapshot.error;
    if(out.error.isEmpty() && out.snapshot.state!="CAPTURED" && out.snapshot.state!="VERIFIED")out.error=QStringLiteral("该轮次未完成采集，不能比对或导出。");
    if(out.error.isEmpty() && out.snapshot.checkKind!="SOE" && out.snapshot.context.sourceKind!="STATION_AUTO_YX" && out.snapshot.master.isEmpty())out.error=QStringLiteral("本轮没有任务遥信。");
    return out.error.isEmpty();
}
}
BackendVerificationCompletion BackendVerificationTask::importLog(const QString &directory,int id,const QString &source,const QString &operatorName)
{
    BackendVerificationCompletion out;QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));
    if(!acquire(lock,out))return out;
    out=importLogLocked(directory,id,source,operatorName);
    if(out.error.isEmpty())out.message+=QStringLiteral("\n当前核对已失效，请重新核对本轮日志。");
    return out;
}
BackendVerificationCompletion BackendVerificationTask::importLogLocked(const QString &directory,int id,const QString &source,const QString &operatorName)
{
    BackendVerificationCompletion out;if(!read(directory,id,out))return out;
    const QString folder=QDir(directory).filePath("files/backend");
    if(!QDir().mkpath(folder)){out.error=QStringLiteral("无法创建后台日志目录。");return out;}
    QTemporaryDir staging(folder+"/import-XXXXXX");
    const QString file=staging.filePath(QFileInfo(source).fileName());
    if(!staging.isValid()||!QFile::copy(source,file)){out.error=QStringLiteral("后台日志复制失败，请检查源文件。");return out;}
    const auto beforeHash=sourceHash(file,out.error);if(!out.error.isEmpty())return out;
    HistoryEventParser parser;const auto status=parser.parseFile(file);
    if(!status){out.error=status.error().message;return out;}
    if(out.snapshot.checkKind=="SOE" && !parser.issues().isEmpty()){
        out.error=QStringLiteral("SOE 日志含 %1 条异常记录，严格核对不能跳过原始事件；旧日志和结果已保留。").arg(parser.issues().size());return out;
    }
    if(parser.events().isEmpty()){
        out.error=QStringLiteral("文件中没有可用于比对的遥信变位记录。东方电子请导入“历史事项表”；操作记录、停闪及人工置入不作为遥信证据。");return out;
    }
    QVector<BackendHistoryEventRecord> records;
    for(const auto&e:parser.events())records.append({e.seq,e.level,e.time,e.station,e.bay,e.device,e.object,e.action,e.sourceLine,e.evidence});
    const auto digest=sourceHash(file,out.error);if(!out.error.isEmpty())return out;
    if(digest!=beforeHash){out.error=QStringLiteral("后台日志副本在解析期间变化，旧修订已保留。");return out;}
    if(!QFile::setPermissions(file,QFileDevice::ReadOwner|QFileDevice::ReadUser|QFileDevice::ReadGroup|QFileDevice::ReadOther)){
        out.error=QStringLiteral("无法将后台日志证据副本设置为只读，旧修订已保留。");return out;}
    out.error=BackendVerificationRepository::replaceHistory(directory,id,records,file,digest,operatorName);
    if(!out.error.isEmpty())return out;
    out.committed=true;
    staging.setAutoRemove(false);
    out.snapshot=BackendVerificationRepository::read(directory,id);out.error=out.snapshot.error;
    out.message=QStringLiteral("已追加 %1 条日志的新修订（%2）；旧日志和核对修订已保留。").arg(records.size()).arg(parser.encoding());
    QStringList notices;
    if(parser.ignoredRows()){
        notices.append(QStringLiteral("已排除 %1 条非遥信变位记录").arg(parser.ignoredRows()));
        out.message+=QStringLiteral("\n已排除 %1 条非遥信变位记录。").arg(parser.ignoredRows());
    }
    int invalidRecorded=0;
    for(const auto &record:records)if(record.evidence.contains("recordedTimeIssue"))++invalidRecorded;
    if(invalidRecorded){
        notices.append(QStringLiteral("%1 条记录时间无效，使用有效源时标").arg(invalidRecorded));
        out.message+=QStringLiteral("\n%1 条后台记录时间无效，已保留原值并使用各自的有效源时标，未修补记录时间。").arg(invalidRecorded);
    }
    if(!parser.issues().isEmpty()){
        notices.append(QStringLiteral("已跳过 %1 条异常记录").arg(parser.issues().size()));
        out.message+=QStringLiteral("\n跳过 %1 条异常记录：").arg(parser.issues().size());
        for(int i=0;i<qMin(20,int(parser.issues().size()));++i){const auto&issue=parser.issues()[i];out.message+=QStringLiteral("\n第 %1 行：%2").arg(issue.lineNumber).arg(issue.message);}
    }
    if(!notices.isEmpty())out.importNotice=notices.join(QStringLiteral("；"))+QStringLiteral("。");
    return out;
}
BackendVerificationCompletion BackendVerificationTask::verify(const QString &directory,int id,double threshold,int window,const QString &operatorName)
{
    BackendVerificationCompletion out;QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));
    if(!acquire(lock,out))return out;
    return verifyLocked(directory,id,threshold,window,operatorName);
}
BackendVerificationCompletion BackendVerificationTask::verifyLocked(const QString &directory,int id,double threshold,int window,const QString &operatorName)
{
    BackendVerificationCompletion out;
    if(!std::isfinite(threshold)||threshold<0||threshold>1||window<1||window>3600){out.error=QStringLiteral("名称阈值应为 0–1，时间窗应为 1–3600 秒。");return out;}
    if(!read(directory,id,out))return out;
    const bool automatic=out.snapshot.context.sourceKind=="STATION_AUTO_YX";
    const bool strict=out.snapshot.checkKind=="SOE";
    if(strict && !automatic){out.error=QStringLiteral("该轮次必须使用严格 SOE 时标核对。");return out;}
    const int tolerance=strict?out.snapshot.context.basis.value("soeToleranceMs").toInt(-1):0;
    if(strict && (tolerance<0 || tolerance>300000)){out.error=QStringLiteral("本轮缺少有效的冻结 SOE 时标容差。");return out;}
    if(out.snapshot.history.isEmpty()){out.error=QStringLiteral("请先导入本轮后台日志。");return out;}
    if(!verifySource(out.snapshot,out.error))return out;
    QVector<HistoryEvent> events;
    for(const auto&r:out.snapshot.history){HistoryEvent e;e.seq=r.seq;e.level=r.level;e.time=r.time;e.station=r.station;e.bay=r.bay;e.device=r.device;e.object=r.object;e.action=r.action;e.sourceLine=r.sourceLine;e.evidence=r.evidence;events.append(e);}
    const auto results=automatic
        ?BackendVerifier::verifyAutomatic(out.snapshot,events,threshold,window,strict?tolerance:-1)
        :BackendVerifier::verify(out.snapshot.master,events,out.snapshot.mappings,threshold,window);
    out.error=BackendVerificationRepository::replaceResults(directory,id,results,strict?QStringLiteral("SOE"):QStringLiteral("LOG"),threshold,window,tolerance,operatorName);
    if(!out.error.isEmpty())return out;
    out.committed=true;
    out.snapshot=BackendVerificationRepository::read(directory,id);out.error=out.snapshot.error;
    out.message=QStringLiteral("比对完成，结果已保存。");return out;
}
BackendVerificationCompletion BackendVerificationTask::importAndVerifyLog(const QString &directory,int id,const QString &source,double threshold,int window,const QString &operatorName)
{
    BackendVerificationCompletion out;
    if(!std::isfinite(threshold)||threshold<0||threshold>1||window<1||window>3600){out.error=QStringLiteral("名称阈值应为 0–1，时间窗应为 1–3600 秒。");return out;}
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));
    if(!acquire(lock,out)||!read(directory,id,out))return out;
    if(out.snapshot.context.sourceKind!="STATION_AUTO_YX"){
        out.error=QStringLiteral("只有当前站内自动任务支持导入后自动核对。");return out;
    }
    auto imported=importLogLocked(directory,id,source,operatorName);
    if(!imported.error.isEmpty())return imported;
    auto checked=verifyLocked(directory,id,threshold,window,operatorName);
    checked.importNotice=imported.importNotice;
    // Import and check are separate revisions. A check failure must still publish
    // the committed import so a former VERIFIED projection cannot remain visible.
    checked.committed=checked.committed||imported.committed;
    if(checked.snapshot.runId<=0)checked.snapshot=imported.snapshot;
    if(checked.error.isEmpty())checked.message=checked.message+"\n"+imported.message;
    else checked.error+=QStringLiteral("\n日志已导入，核对尚未完成，可重试核对。\n")+imported.message;
    return checked;
}
BackendVerificationCompletion BackendVerificationTask::exportResults(const QString &directory,int id,const QString &destination)
{
    BackendVerificationCompletion out;QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));if(!acquire(lock,out)||!read(directory,id,out))return out;
    out.error=BackendVerificationExport::write(destination,out.snapshot);
    if(out.error.isEmpty())out.message=QStringLiteral("比对明细已导出：%1").arg(destination);return out;
}

BackendVerificationCompletion BackendVerificationTask::verifySoe(const QString &directory,int id,double threshold,int window,int tolerance,const QString &operatorName)
{
    BackendVerificationCompletion out;
    if(!std::isfinite(threshold)||threshold<0||threshold>1||window<1||window>3600||tolerance<0||tolerance>300000){
        out.error=QStringLiteral("名称阈值应为 0–1，匹配窗应为 1–3600 秒，SOE 容差应为 0–300000 ms。");return out;}
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));if(!acquire(lock,out)||!read(directory,id,out))return out;
    if(out.snapshot.checkKind!="SOE" || out.snapshot.context.expectedIoas.isEmpty()){
        out.error=QStringLiteral("该轮次没有冻结的 SOE 验收任务依据。");return out;}
    if(out.snapshot.sourceFile.isEmpty()){out.error=QStringLiteral("请先导入该批次的后台 SOE 日志。");return out;}
    if(!verifySource(out.snapshot,out.error))return out;
    QVector<HistoryEvent> history;
    for(const auto &r:out.snapshot.history){HistoryEvent e;e.seq=r.seq;e.level=r.level;e.time=r.time;e.station=r.station;
        e.bay=r.bay;e.device=r.device;e.object=r.object;e.action=r.action;e.sourceLine=r.sourceLine;e.evidence=r.evidence;history.append(e);}
    const auto results=BackendVerifier::verifySoe(out.snapshot.master,history,out.snapshot.context,threshold,window,tolerance);
    out.error=BackendVerificationRepository::replaceResults(directory,id,results,QStringLiteral("SOE"),threshold,window,tolerance,operatorName);
    if(!out.error.isEmpty())return out;
    out.snapshot=BackendVerificationRepository::read(directory,id);out.error=out.snapshot.error;
    out.message=QStringLiteral("严格 SOE 核对已保存；核对完成不代表专项通过，请检查漏报、多报、顺序及毫秒时差。");return out;
}

BackendVerificationCompletion BackendVerificationTask::exportRevision(const QString &directory,int id,int revisionId,const QString &destination)
{
    if(revisionId<=0)return exportResults(directory,id,destination);
    BackendVerificationCompletion out;QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));if(!acquire(lock,out))return out;
    out.snapshot=BackendVerificationRepository::readRevision(directory,id,revisionId);out.error=out.snapshot.error;
    if(!out.error.isEmpty())return out;
    out.error=BackendVerificationExport::write(destination,out.snapshot);
    if(out.error.isEmpty())out.message=QStringLiteral("历史核对修订及完整过程记录已导出：%1").arg(destination);return out;
}
