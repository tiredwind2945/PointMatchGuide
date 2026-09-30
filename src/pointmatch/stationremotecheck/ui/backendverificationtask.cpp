#include "backendverificationtask.h"
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/stationremotecheck/report/backendverificationexport.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QTemporaryDir>
#include <cmath>

namespace {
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
    if(out.error.isEmpty() && out.snapshot.master.isEmpty())out.error=QStringLiteral("本轮没有任务遥信。");
    return out.error.isEmpty();
}
}
BackendVerificationCompletion BackendVerificationTask::importLog(const QString &directory,int id,const QString &source)
{
    BackendVerificationCompletion out;QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));
    if(!acquire(lock,out)||!read(directory,id,out))return out;
    const QString folder=QDir(directory).filePath("files/backend");
    if(!QDir().mkpath(folder)){out.error=QStringLiteral("无法创建后台日志目录。");return out;}
    QTemporaryDir staging(folder+"/import-XXXXXX");
    const QString file=staging.filePath(QFileInfo(source).fileName());
    if(!staging.isValid()||!QFile::copy(source,file)){out.error=QStringLiteral("后台日志复制失败，请检查源文件。");return out;}
    HistoryEventParser parser;const auto status=parser.parseFile(file);
    if(!status){out.error=status.error().message;return out;}
    if(parser.events().isEmpty()){out.error=QStringLiteral("文件中没有有效告警记录。");return out;}
    QVector<BackendHistoryEventRecord> records;
    for(const auto&e:parser.events())records.append({e.seq,e.level,e.time,e.station,e.bay,e.device,e.object,e.action});
    out.error=BackendVerificationRepository::replaceHistory(directory,id,records,file);
    if(!out.error.isEmpty())return out;
    staging.setAutoRemove(false);
    out.snapshot=BackendVerificationRepository::read(directory,id);out.error=out.snapshot.error;
    out.message=QStringLiteral("已导入 %1 条日志（%2）；旧比对结果已失效。").arg(records.size()).arg(parser.encoding());
    if(!parser.issues().isEmpty()){
        out.message+=QStringLiteral("\n跳过 %1 条异常记录：").arg(parser.issues().size());
        for(int i=0;i<qMin(20,int(parser.issues().size()));++i){const auto&issue=parser.issues()[i];out.message+=QStringLiteral("\n第 %1 行：%2").arg(issue.lineNumber).arg(issue.message);}
    }
    return out;
}
BackendVerificationCompletion BackendVerificationTask::verify(const QString &directory,int id,double threshold,int window)
{
    BackendVerificationCompletion out;
    if(!std::isfinite(threshold)||threshold<0||threshold>1||window<1||window>3600){out.error=QStringLiteral("名称阈值应为 0–1，时间窗应为 1–3600 秒。");return out;}
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));if(!acquire(lock,out)||!read(directory,id,out))return out;
    if(out.snapshot.history.isEmpty()){out.error=QStringLiteral("请先导入本轮后台日志。");return out;}
    QVector<HistoryEvent> events;
    for(const auto&r:out.snapshot.history){HistoryEvent e;e.seq=r.seq;e.level=r.level;e.time=r.time;e.station=r.station;e.bay=r.bay;e.device=r.device;e.object=r.object;e.action=r.action;events.append(e);}
    const auto results=BackendVerifier::verify(out.snapshot.master,events,out.snapshot.mappings,threshold,window);
    out.error=BackendVerificationRepository::replaceResults(directory,id,results);
    if(!out.error.isEmpty())return out;
    out.snapshot=BackendVerificationRepository::read(directory,id);out.error=out.snapshot.error;
    out.message=QStringLiteral("比对完成，结果已保存。");return out;
}
BackendVerificationCompletion BackendVerificationTask::exportResults(const QString &directory,int id,const QString &destination)
{
    BackendVerificationCompletion out;QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));if(!acquire(lock,out)||!read(directory,id,out))return out;
    out.error=BackendVerificationExport::write(destination,out.snapshot.results);
    if(out.error.isEmpty())out.message=QStringLiteral("比对明细已导出：%1").arg(destination);return out;
}
