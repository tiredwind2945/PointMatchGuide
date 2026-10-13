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
{return m_imports->accounts()->canOperate()&&!historical()&&!m_reading&&!m_working&&!m_capturing&&!m_captureFailed&&m_snapshot.error.isEmpty()&&m_snapshot.runId>0
    &&(strictSoe()||!m_snapshot.master.isEmpty())&&(m_snapshot.state=="CAPTURED"||m_snapshot.state=="VERIFIED");}
bool BackendVerificationState::canExport()const
{return m_imports->accounts()->canOperate()&&!busy()&&!m_capturing&&!m_captureFailed&&m_snapshot.error.isEmpty()&&m_snapshot.runId>0
    &&!m_snapshot.results.isEmpty()&&m_snapshot.state=="VERIFIED";}
QVariantList BackendVerificationState::revisions()const
{
    QVariantList values{QVariantMap{{"id",0},{"title",QStringLiteral("当前投影 · 新增日志/核对形成新修订")}}};
    for(const auto &revision:m_snapshot.checkRevisions)values.append(QVariantMap{{"id",revision.id},
        {"title",QStringLiteral("核对修订 %1 · %2 · %3 · 只读").arg(revision.revision).arg(revision.operatorName,revision.createdAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"))}});
    return values;
}
QVariantMap BackendVerificationState::revisionSummary()const
{
    for(const auto &revision:m_snapshot.checkRevisions)if(revision.id==m_snapshot.checkRevisionId)return {{"id",revision.id},{"revision",revision.revision},
        {"runId",m_snapshot.runId},{"sourceKind",m_snapshot.context.sourceKind},{"sourceRunId",m_snapshot.context.sourceRunId},
        {"operatorName",revision.operatorName},{"createdAt",revision.createdAt.toLocalTime().toString(Qt::ISODateWithMs)},
        {"sourceEventCount",revision.sourceEventCount},{"sourceSha256",m_snapshot.sourceSha256},{"sourceFile",m_snapshot.sourceFile},
        {"checkKind",revision.checkKind},{"nameThreshold",revision.nameThreshold},{"windowSeconds",revision.windowSeconds},{"toleranceMs",revision.toleranceMs}};
    return {{"id",0},{"revision",0},{"runId",m_snapshot.runId},{"sourceKind",m_snapshot.context.sourceKind},{"sourceRunId",m_snapshot.context.sourceRunId},
        {"sourceEventCount",m_snapshot.master.size()},{"sourceSha256",m_snapshot.sourceSha256},
        {"sourceFile",m_snapshot.sourceFile},{"operatorName",QString()},{"createdAt",QString()},{"checkKind",m_snapshot.checkKind},
        {"nameThreshold",m_snapshot.nameThreshold},{"windowSeconds",m_snapshot.windowSeconds},{"toleranceMs",m_snapshot.toleranceMs}};
}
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
    if(executing())return;
    ++m_generation;m_reloadPending=true;m_selectedRevision=0;m_snapshot={};m_detail.clear();m_captureFailed=false;
    if(m_reading){publish();return;}
    if(!m_imports->hasProject()){m_reloadPending=false;m_message=QStringLiteral("请先打开工程。");publish();return;}
    m_reading=true;m_reloadPending=false;m_readGeneration=m_generation;const auto path=m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path]{return BackendVerificationRepository::read(path);}));publish();
}
void BackendVerificationState::selectRevision(int id)
{
    if(id<0 || id==m_selectedRevision || busy() || executing() || m_imports->accounts()->locked() || m_snapshot.runId<=0)return;
    bool exists=id==0;for(const auto &revision:m_snapshot.checkRevisions)exists|=revision.id==id;
    if(!exists){m_message=QStringLiteral("所选核对修订不存在。");emit changed();return;}
    ++m_generation;m_readGeneration=m_generation;m_reading=true;m_selectedRevision=id;m_detail.clear();
    const auto path=m_snapshot.directory;const int run=m_snapshot.runId;
    m_reader.setFuture(QtConcurrent::run([path,run,id]{return id>0?BackendVerificationRepository::readRevision(path,run,id):BackendVerificationRepository::read(path,run);}));emit changed();
}
void BackendVerificationState::attachEngine(StationRemoteCheckEngine *engine)
{
    connect(engine,&StationRemoteCheckEngine::pointStarted,this,[this]{if(!m_capturing)beginCapture();});
    connect(engine,&StationRemoteCheckEngine::acceptedMasterYx,this,&BackendVerificationState::acceptEvent);
    connect(engine,&StationRemoteCheckEngine::finished,this,[this](int,int,int,PtmFinishReason reason){
        finishCapture(reason==PtmFinishReason::Completed, reason==PtmFinishReason::Completed?QString():QStringLiteral("验收停止或通信中断"));
    });
}
void BackendVerificationState::attachTransport(PointMatchTransport *transport)
{
    connect(transport,&PointMatchTransport::soeSampleReceived,this,&BackendVerificationState::acceptSoeSample,Qt::UniqueConnection);
}
QString BackendVerificationState::beginSoeCapture(const BackendVerificationContext &context)
{
    if(historical())return QStringLiteral("正在只读查看历史核对修订，请返回当前投影后再开始或继验。");
    if(m_capturing) {
        return m_snapshot.context.sourceKind==context.sourceKind && m_snapshot.context.sourceRunId==context.sourceRunId
            ? QString() : QStringLiteral("另一验收轮次仍在采集 SOE。");
    }
    if(m_working || m_captureFailed)return QStringLiteral("请先完成后台操作或重试 SOE 证据保存。");
    int runId=-1;
    const auto directory=m_imports->projectDirectory();
    const auto error=BackendVerificationRepository::beginCapture(directory,context,runId);
    if(!error.isEmpty())return error;
    ++m_generation;m_reloadPending=false;m_selectedRevision=0;
    m_snapshot=BackendVerificationRepository::read(directory,runId);
    if(!m_snapshot.error.isEmpty())return m_snapshot.error;
    m_captureStartedAt=QDateTime::currentDateTimeUtc();
    m_capturing=true;m_captureFailed=false;m_finishPending=false;m_pendingEvents.clear();
    m_message=QStringLiteral("正在采集本轮各通道自发 SOE；总召记录不计入专项。");m_detail.clear();publish();
    return {};
}
void BackendVerificationState::acceptSoeSample(const PointMatchSoeSample &sample)
{
    if(!m_capturing || !strictSoe() || sample.cause!=3
        || !m_snapshot.context.channels.contains(sample.channel)
        || !m_snapshot.context.expectedIoas.contains(sample.ioa))return;
    MasterStationYxEvent event{sample.ioa,sample.value,sample.quality,sample.sourceTime,sample.receivedTime};
    event.channel=sample.channel;event.typeId=sample.typeId;event.cause=sample.cause;
    event.hasFullTimestamp=sample.hasFullTimestamp;event.stage=m_stage;
    event.captureStartedAt=m_captureStartedAt;
    m_pendingEvents.append(event);
    if(m_captureFailed){publish();return;}
    if(!savePendingCapture())emit captureFailed();
    publish();
}
bool BackendVerificationState::savePendingCapture()
{
    while(!m_pendingEvents.isEmpty()) {
        const auto &event=m_pendingEvents.first();
        const auto error=strictSoe()?BackendVerificationRepository::captureSoe(m_snapshot.directory,m_snapshot.runId,event)
            :BackendVerificationRepository::capture(m_snapshot.directory,m_snapshot.runId,event,m_imports->accounts()->username());
        if(!error.isEmpty()){m_captureFailed=true;m_message=error;return false;}
        m_snapshot.master.append(event);m_pendingEvents.removeFirst();
    }
    if(m_finishPending && m_snapshot.runId>0) {
        const auto error=BackendVerificationRepository::finishCapture(m_snapshot.directory,m_snapshot.runId,m_finishCompleted,m_finishReason,m_imports->accounts()->username());
        if(!error.isEmpty()){m_captureFailed=true;m_message=error;return false;}
        m_snapshot.state=m_finishCompleted?QStringLiteral("CAPTURED"):QStringLiteral("INTERRUPTED");
    }
    m_captureFailed=false;m_finishPending=false;
    return true;
}
void BackendVerificationState::retryCaptureSave()
{
    if(!m_imports->accounts()->check() || !m_captureFailed)return;
    if(savePendingCapture())m_message=QStringLiteral("SOE 采集证据已保存；不会自动重新执行验收。");
    publish();
}
void BackendVerificationState::beginCapture()
{
    ++m_generation;m_reloadPending=false;m_selectedRevision=0;m_capturing=true;m_captureFailed=false;
    m_snapshot={};m_snapshot.directory=m_imports->projectDirectory();m_snapshot.state="RUNNING";
    m_pendingEvents.clear();m_finishPending=false;
    m_message=QStringLiteral("正在采集正式任务遥信；本轮结束后导入后台日志。");m_detail.clear();publish();
}
void BackendVerificationState::acceptEvent(quint32 ioa,bool value,quint8 quality,const QDateTime&source,const QDateTime&received)
{
    if(!m_capturing||m_captureFailed)return;
    MasterStationYxEvent event{ioa,value,quality,source,received};
    m_pendingEvents.append(event);
    if(!savePendingCapture())emit captureFailed();
    publish();
}
void BackendVerificationState::finishCapture(bool completed,const QString &reason)
{
    if(!m_capturing)return;m_capturing=false;
    m_finishPending=true;m_finishCompleted=completed;m_finishReason=reason;
    if(!m_captureFailed)savePendingCapture();
    if(!m_captureFailed)m_message=m_snapshot.master.isEmpty()?QStringLiteral("本轮未收到任务遥信，未创建后台验证轮次。"):QStringLiteral("遥信采集已结束，请导入本轮后台日志。");
    publish();
}
void BackendVerificationState::finishSoeCapture(bool completed,const QString &reason)
{
    if(!strictSoe())return;
    finishCapture(completed,reason);
    if(!m_captureFailed)m_message=completed?QStringLiteral("本轮 SOE 采集已结束，请导入后台日志核对；零事件也需核查漏报。")
        :QStringLiteral("验收中断，SOE 证据保留，继验完成前不能形成专项通过结论。");
    publish();
}
void BackendVerificationState::importLog(const QUrl&url)
{
    if (!m_imports->accounts()->check()) return;
    if(url.isEmpty())return;if(!canImport()){m_message=QStringLiteral("请先完成站内遥信对点，再导入本轮后台日志。");emit changed();return;}
    if(!url.isLocalFile()){m_message=QStringLiteral("请选择本地日志文件。");emit changed();return;}
    m_working=true;const auto path=m_snapshot.directory;const int id=m_snapshot.runId;const auto actor=m_imports->accounts()->username();
    m_worker.setFuture(QtConcurrent::run([path,id,url,actor]{return BackendVerificationTask::importLog(path,id,url.toLocalFile(),actor);}));emit changed();
}
void BackendVerificationState::verify(double threshold,int window)
{
    if(strictSoe()){m_message=QStringLiteral("本轮需要按完整源时标进行 SOE 专项核对，请填写毫秒容差。");emit changed();return;}
    if (!m_imports->accounts()->check()) return;
    if(!canVerify())return;m_working=true;const auto path=m_snapshot.directory;const int id=m_snapshot.runId;const auto actor=m_imports->accounts()->username();
    m_worker.setFuture(QtConcurrent::run([path,id,threshold,window,actor]{return BackendVerificationTask::verify(path,id,threshold,window,actor);}));emit changed();
}
void BackendVerificationState::verifySoe(double threshold,int window,int tolerance)
{
    if(!m_imports->accounts()->check() || !canVerify() || !strictSoe())return;
    m_working=true;const auto path=m_snapshot.directory;const int id=m_snapshot.runId;const auto actor=m_imports->accounts()->username();
    m_worker.setFuture(QtConcurrent::run([path,id,threshold,window,tolerance,actor]{return BackendVerificationTask::verifySoe(path,id,threshold,window,tolerance,actor);}));emit changed();
}
void BackendVerificationState::exportResults(const QUrl&url)
{
    if (!m_imports->accounts()->check()) return;
    if(url.isEmpty()||!canExport())return;if(!url.isLocalFile()){m_message=QStringLiteral("请选择本地保存位置。");emit changed();return;}
    m_working=true;const auto path=m_snapshot.directory;const int id=m_snapshot.runId,revision=m_selectedRevision;
    m_worker.setFuture(QtConcurrent::run([path,id,revision,url]{return revision>0?BackendVerificationTask::exportRevision(path,id,revision,url.toLocalFile()):BackendVerificationTask::exportResults(path,id,url.toLocalFile());}));emit changed();
}
void BackendVerificationState::filter(int view,const QString&search,bool problems){m_model.setView(view,search,problems);emit changed();}
void BackendVerificationState::showDetails(int row){m_detail=m_model.details(row);emit changed();}
