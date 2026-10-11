#include "backendverificationstate.h"
#include "importpagestate.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include <QtConcurrentRun>
#include <QFileInfo>

BackendVerificationState::BackendVerificationState(ImportPageState *imports,QObject *parent):QObject(parent),m_imports(imports)
{
    connect(imports,&ImportPageState::projectChanged,this,&BackendVerificationState::reload);
    connect(&m_reader,&QFutureWatcher<BackendVerificationSnapshot>::finished,this,[this]{
        m_reading=false;
        if(m_readGeneration!=m_generation){if(m_reloadPending)reload();return;}
        m_snapshot=m_reader.result();m_message=m_snapshot.error;
        if(m_message.isEmpty()&&m_snapshot.state=="RUNNING")m_message=QStringLiteral("最近一轮采集未正常结束，请重新执行遥信任务。");
        publish();
    });
    connect(&m_worker,&QFutureWatcher<BackendVerificationCompletion>::finished,this,[this]{
        m_working=false;const auto result=m_worker.result();m_message=result.error.isEmpty()?result.message:result.error;
        if(result.error.isEmpty())m_snapshot=result.snapshot;
        else if(!result.snapshot.error.isEmpty()){m_snapshot=result.snapshot;m_snapshot.results.clear();}
        publish();
    });
}
BackendVerificationState::~BackendVerificationState(){m_reader.waitForFinished();m_worker.waitForFinished();}
bool BackendVerificationState::canImport()const
{return m_imports->accounts()->canOperate()&&!m_working&&!m_capturing&&!m_captureFailed&&m_snapshot.error.isEmpty()&&m_snapshot.runId>0&&!m_snapshot.master.isEmpty()&&(m_snapshot.state=="CAPTURED"||m_snapshot.state=="VERIFIED");}
QString BackendVerificationState::summary()const
{
    int pass=0,suspect=0,missing=0;for(const auto&r:m_snapshot.results){if(r.status=="PASS")++pass;else if(r.status=="SUSPECT")++suspect;else ++missing;}
    return QStringLiteral("任务遥信 %1   后台日志 %2   一致 %3   可疑 %4   未找到/未映射 %5").arg(m_snapshot.master.size()).arg(m_snapshot.history.size()).arg(pass).arg(suspect).arg(missing);
}
QString BackendVerificationState::source()const
{return m_snapshot.sourceFile.isEmpty()?QStringLiteral("等待导入本轮后台日志"):QFileInfo(m_snapshot.sourceFile).fileName();}
void BackendVerificationState::publish(){m_model.setSnapshot(m_snapshot);emit changed();}
void BackendVerificationState::reload()
{
    if(m_working||m_capturing)return;
    ++m_generation;m_reloadPending=true;m_snapshot={};m_detail.clear();m_captureFailed=false;
    if(m_reading){publish();return;}
    if(!m_imports->hasProject()){m_reloadPending=false;m_message=QStringLiteral("请先打开工程。");publish();return;}
    m_reading=true;m_reloadPending=false;m_readGeneration=m_generation;const auto path=m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path]{return BackendVerificationRepository::read(path);}));publish();
}
void BackendVerificationState::attachEngine(StationRemoteCheckEngine *engine)
{
    connect(engine,&StationRemoteCheckEngine::pointStarted,this,[this]{if(!m_capturing)beginCapture();});
    connect(engine,&StationRemoteCheckEngine::acceptedMasterYx,this,&BackendVerificationState::acceptEvent);
    connect(engine,&StationRemoteCheckEngine::finished,this,[this]{finishCapture();});
}
void BackendVerificationState::beginCapture()
{
    ++m_generation;m_reloadPending=false;m_capturing=true;m_captureFailed=false;
    m_snapshot={};m_snapshot.directory=m_imports->projectDirectory();m_snapshot.state="RUNNING";
    m_message=QStringLiteral("正在采集正式任务遥信；本轮结束后导入后台日志。");m_detail.clear();publish();
}
void BackendVerificationState::acceptEvent(quint32 ioa,bool value,quint8 quality,const QDateTime&source,const QDateTime&received)
{
    if(!m_capturing||m_captureFailed)return;
    MasterStationYxEvent event{ioa,value,quality,source,received};
    const auto error=BackendVerificationRepository::capture(m_snapshot.directory,m_snapshot.runId,event);
    if(!error.isEmpty()){m_captureFailed=true;m_message=error;}
    else m_snapshot.master.append(event);
    publish();
}
void BackendVerificationState::finishCapture()
{
    if(!m_capturing)return;m_capturing=false;
    if(!m_captureFailed&&m_snapshot.runId>0){const auto error=BackendVerificationRepository::finish(m_snapshot.directory,m_snapshot.runId);if(!error.isEmpty()){m_captureFailed=true;m_message=error;}else m_snapshot.state="CAPTURED";}
    if(!m_captureFailed)m_message=m_snapshot.master.isEmpty()?QStringLiteral("本轮未收到任务遥信，未创建后台验证轮次。"):QStringLiteral("遥信采集已结束，请导入本轮后台日志。");
    publish();
}
void BackendVerificationState::importLog(const QUrl&url)
{
    if (!m_imports->accounts()->check()) return;
    if(url.isEmpty())return;if(!canImport()){m_message=QStringLiteral("请先完成站内遥信对点，再导入本轮后台日志。");emit changed();return;}
    if(!url.isLocalFile()){m_message=QStringLiteral("请选择本地日志文件。");emit changed();return;}
    m_working=true;const auto path=m_snapshot.directory;const int id=m_snapshot.runId;
    m_worker.setFuture(QtConcurrent::run([path,id,url]{return BackendVerificationTask::importLog(path,id,url.toLocalFile());}));emit changed();
}
void BackendVerificationState::verify(double threshold,int window)
{
    if (!m_imports->accounts()->check()) return;
    if(!canVerify())return;m_working=true;const auto path=m_snapshot.directory;const int id=m_snapshot.runId;
    m_worker.setFuture(QtConcurrent::run([path,id,threshold,window]{return BackendVerificationTask::verify(path,id,threshold,window);}));emit changed();
}
void BackendVerificationState::exportResults(const QUrl&url)
{
    if (!m_imports->accounts()->check()) return;
    if(url.isEmpty()||!canExport())return;if(!url.isLocalFile()){m_message=QStringLiteral("请选择本地保存位置。");emit changed();return;}
    m_working=true;const auto path=m_snapshot.directory;const int id=m_snapshot.runId;
    m_worker.setFuture(QtConcurrent::run([path,id,url]{return BackendVerificationTask::exportResults(path,id,url.toLocalFile());}));emit changed();
}
void BackendVerificationState::filter(int view,const QString&search,bool problems){m_model.setView(view,search,problems);emit changed();}
void BackendVerificationState::showDetails(int row){m_detail=m_model.details(row);emit changed();}
