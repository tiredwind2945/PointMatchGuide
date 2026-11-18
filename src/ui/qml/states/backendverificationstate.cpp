#include "backendverificationstate.h"
#include "importpagestate.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include <QtConcurrentRun>
#include <QFileInfo>
#include "pointmatch/stationremotecheck/store/stationautorepository.h"
#include "logging/logcategories.h"

BackendVerificationState::BackendVerificationState(ImportPageState *imports,QObject *parent):QObject(parent),m_imports(imports)
{
    m_captureFlushTimer.setSingleShot(true);
    m_captureFlushTimer.setInterval(10);
    connect(&m_captureFlushTimer,&QTimer::timeout,this,&BackendVerificationState::savePendingCapture);
    connect(&m_captureSaver,&QFutureWatcher<BackendCaptureWriteResult>::finished,this,[this]{
        if(m_captureWriting)completeCaptureWrite(m_captureSaver.result());
    });
    connect(imports,&ImportPageState::projectChanged,this,&BackendVerificationState::reload);
    connect(&m_reader,&QFutureWatcher<BackendVerificationSnapshot>::finished,this,[this]{
        m_reading=false;
        if(m_readGeneration!=m_generation){if(m_reloadPending)reload();return;}
        m_snapshot=m_reader.result();m_message=m_snapshot.error;m_operationFailed=!m_snapshot.error.isEmpty();m_importNotice.clear();
        if(m_message.isEmpty()&&m_snapshot.state=="RUNNING")m_message=QStringLiteral("最近一轮采集未正常结束，请重新执行遥信任务。");
        publish();
    });
    connect(&m_worker,&QFutureWatcher<BackendVerificationCompletion>::finished,this,[this]{
        m_working=false;const auto result=m_worker.result();m_message=result.error.isEmpty()?result.message:result.error;
        m_operationFailed=!result.error.isEmpty();
        if(result.error.isEmpty() || result.committed){
            if(result.snapshot.runId!=m_snapshot.runId || result.snapshot.historyRevisionId!=m_snapshot.historyRevisionId)
                m_importNotice=result.importNotice;
            m_snapshot=result.snapshot;
        }
        else if(!result.snapshot.error.isEmpty()){m_snapshot=result.snapshot;m_snapshot.results.clear();}
        publish();
    });
}
BackendVerificationState::~BackendVerificationState()
{
    disconnect(&m_captureSaver,nullptr,this,nullptr);
    waitForCaptureWrites();
    m_reader.waitForFinished();m_worker.waitForFinished();
}
void BackendVerificationState::waitForCaptureWrites()
{
    m_captureFlushTimer.stop();
    if(m_capturing)finishCapture(false,QStringLiteral("工程状态销毁"));
    while(m_captureWriting){m_captureSaver.waitForFinished();completeCaptureWrite(m_captureSaver.result());}
}
bool BackendVerificationState::canImport()const
{return m_imports->accounts()->canOperate()&&!historical()&&!m_reading&&!m_working&&!m_captureWriting&&!m_finishPending&&!m_capturing&&!m_captureFailed&&m_snapshot.error.isEmpty()&&m_snapshot.runId>0
    &&(strictSoe()||m_snapshot.context.sourceKind=="STATION_AUTO_YX"||!m_snapshot.master.isEmpty())&&(m_snapshot.state=="CAPTURED"||m_snapshot.state=="VERIFIED");}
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
        {"nameThreshold",m_snapshot.nameThreshold},{"windowSeconds",m_snapshot.windowSeconds},{"toleranceMs",m_snapshot.checkKind=="SOE" && m_snapshot.context.sourceKind=="STATION_AUTO_YX"?m_snapshot.context.basis.value("soeToleranceMs").toInt():m_snapshot.toleranceMs}};
}
QVariantMap BackendVerificationState::logImportSummary()const
{
    const auto localTime=[](const QDateTime &time){return time.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz");};
    const bool validRun=m_snapshot.startedAt.isValid() && m_snapshot.finishedAt.isValid()
        && m_snapshot.startedAt<=m_snapshot.finishedAt;
    QString runRange;
    if(validRun)runRange=localTime(m_snapshot.startedAt)+QStringLiteral(" ～ ")+localTime(m_snapshot.finishedAt);
    else if(m_snapshot.startedAt.isValid() && !m_snapshot.finishedAt.isValid())
        runRange=localTime(m_snapshot.startedAt)+QStringLiteral(" ～ 结束时间未记录");
    else runRange=QStringLiteral("未提供有效的执行时间范围");
    QDateTime first,last;int untimed=0;
    for(const auto &event:m_snapshot.history){
        if(!event.time.isValid()){++untimed;continue;}
        if(!first.isValid() || event.time<first)first=event.time;
        if(!last.isValid() || event.time>last)last=event.time;
    }
    return {{"runTimeRange",runRange},{"canCopyRunTime",validRun},
        {"hasLog",!m_snapshot.sourceFile.isEmpty()},{"fileName",QFileInfo(m_snapshot.sourceFile).fileName()},
        {"eventCount",m_snapshot.history.size()},{"untimedEventCount",untimed},
        {"historyTimeRange",first.isValid()?localTime(first)+QStringLiteral(" ～ ")+localTime(last)
                                          :QStringLiteral("无有效日志时标")}};
}
QVariantMap BackendVerificationState::resultSummary()const
{
    int pass=0,exceptions=0;
    for(const auto &result:m_snapshot.results){if(result.status=="PASS")++pass;else ++exceptions;}
    return {{"verified",m_snapshot.state=="VERIFIED"},{"passCount",pass},{"exceptionCount",exceptions},
        {"masterEventCount",m_snapshot.master.size()},{"historyEventCount",m_snapshot.history.size()},
        {"failed",m_operationFailed},{"exported",m_exporting&&!busy()&&!m_operationFailed},{"importNotice",m_importNotice}};
}
QString BackendVerificationState::summary()const
{
    int pass=0,suspect=0,missing=0;for(const auto&r:m_snapshot.results){if(r.status=="PASS")++pass;else if(r.status=="SUSPECT")++suspect;else ++missing;}
    if(m_snapshot.context.sourceKind=="STATION_AUTO_YX"){
        const auto counts=QStringLiteral("104 实收 %1 条   后台日志 %2 条").arg(m_snapshot.master.size()).arg(m_snapshot.history.size());
        return m_snapshot.state=="VERIFIED"?counts+QStringLiteral("   一致 %1   异常 %2").arg(pass).arg(suspect+missing)
                                          :counts+QStringLiteral("   待核对");
    }
    return QStringLiteral("任务遥信 %1   后台日志 %2   一致 %3   可疑 %4   未找到/未映射 %5").arg(m_snapshot.master.size()).arg(m_snapshot.history.size()).arg(pass).arg(suspect).arg(missing);
}
QString BackendVerificationState::source()const
{return m_snapshot.sourceFile.isEmpty()?QStringLiteral("等待导入本轮后台日志"):QFileInfo(m_snapshot.sourceFile).fileName();}
void BackendVerificationState::publish(){m_model.setSnapshot(m_snapshot);emit snapshotChanged();emit changed();}
void BackendVerificationState::reload()
{
    if(executing())return;
    ++m_generation;m_reloadPending=true;m_selectedRevision=0;m_snapshot={};m_detail.clear();m_captureFailed=false;m_operationFailed=false;m_exporting=false;
    m_importNotice.clear();
    m_message=QStringLiteral("正在读取后台核对记录。");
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
    ++m_generation;m_readGeneration=m_generation;m_reading=true;m_selectedRevision=id;m_detail.clear();m_operationFailed=false;m_exporting=false;
    m_importNotice.clear();
    m_message=QStringLiteral("正在读取核对修订。");
    const auto path=m_snapshot.directory;const int run=m_snapshot.runId;
    m_reader.setFuture(QtConcurrent::run([path,run,id]{return id>0?BackendVerificationRepository::readRevision(path,run,id):BackendVerificationRepository::read(path,run);}));emit changed();
}
void BackendVerificationState::selectPreAcceptanceRun(int runId)
{
    if(runId<=0 || busy() || executing() || m_imports->accounts()->locked()
        || m_imports->projectModeId()!=QStringLiteral("master_station_simulation"))return;
    ++m_generation;m_readGeneration=m_generation;m_reading=true;m_selectedRevision=0;m_detail.clear();m_operationFailed=false;m_exporting=false;
    m_importNotice.clear();m_message=QStringLiteral("正在读取该批次 SOE 证据。");
    const auto path=m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path,runId]{return BackendVerificationRepository::readSoe(path,QStringLiteral("MASTER_PREACCEPTANCE"),QString::number(runId));}));emit changed();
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
    if(m_working || m_captureWriting || m_finishPending || m_captureFailed)return QStringLiteral("请先完成后台操作或重试 SOE 证据保存。");
    int runId=-1;
    const auto directory=m_imports->projectDirectory();
    const auto error=BackendVerificationRepository::beginCapture(directory,context,runId);
    if(!error.isEmpty())return error;
    ++m_generation;m_reloadPending=false;m_selectedRevision=0;m_exporting=false;m_importNotice.clear();
    m_snapshot=BackendVerificationRepository::read(directory,runId);
    m_operationFailed=!m_snapshot.error.isEmpty();
    if(!m_snapshot.error.isEmpty())return m_snapshot.error;
    m_captureChannels=QSet<int>(context.channels.cbegin(),context.channels.cend());
    m_captureIoas=QSet<quint32>(context.expectedIoas.cbegin(),context.expectedIoas.cend());
    m_captureStartedAt=QDateTime::currentDateTimeUtc();
    m_capturing=true;m_captureFailed=false;m_finishPending=false;m_pendingEvents.clear();
    m_message=QStringLiteral("正在采集本轮各通道自发 SOE；总召记录不计入专项。");m_detail.clear();publish();
    return {};
}
void BackendVerificationState::acceptSoeSample(const PointMatchSoeSample &sample)
{
    if(m_snapshot.context.basis.value("outputSequence").toString()=="0-1-0")return;
    if(!m_capturing || (!strictSoe() && m_snapshot.context.sourceKind!="STATION_AUTO_YX") || sample.cause!=3
        || !m_captureChannels.contains(sample.channel)
        || !m_captureIoas.contains(sample.ioa))return;
    if(m_snapshot.context.sourceKind=="STATION_AUTO_YX"
        && (!m_automaticDispatchTimes.contains(sample.ioa) || sample.receivedTime<m_automaticDispatchTimes.value(sample.ioa)))return;
    appendSample(sample,m_stage);
}
void BackendVerificationState::acceptAutomaticSample(const PointMatchSoeSample &sample,const QString &stage)
{
    if(!m_capturing || m_snapshot.context.sourceKind!="STATION_AUTO_YX"
        || !m_captureChannels.contains(sample.channel) || !m_captureIoas.contains(sample.ioa)
        || !sample.receivedTime.isValid())return;
    appendSample(sample,stage);
}
void BackendVerificationState::appendSample(const PointMatchSoeSample &sample,const QString &stage)
{
    MasterStationYxEvent event{sample.ioa,sample.value,sample.quality,sample.sourceTime,sample.receivedTime};
    event.channel=sample.channel;event.typeId=sample.typeId;event.cause=sample.cause;
    event.hasFullTimestamp=sample.hasFullTimestamp;event.stage=stage;
    event.captureStartedAt=m_captureStartedAt;
    m_pendingEvents.append(event);
    if(!m_captureFailed && !m_captureFlushTimer.isActive())m_captureFlushTimer.start();
    const int limit=m_snapshot.context.basis.value("outputSequence").toString()=="0-1-0"
        ?qMax(16384,2*int(m_snapshot.context.mappings.size())*int(m_captureChannels.size())):16384;
    if(m_pendingEvents.size()>limit && !m_captureFailed){
        failCapture(QStringLiteral("SOE 证据写入积压，已停止验收；待写证据保留，可重试保存。"));
    }
}
void BackendVerificationState::beginAutomaticCapture(const BackendVerificationSnapshot &snapshot)
{
    ++m_generation;m_reloadPending=false;m_selectedRevision=0;m_snapshot=snapshot;m_operationFailed=false;m_exporting=false;
    m_importNotice.clear();
    m_captureChannels=QSet<int>(snapshot.context.channels.cbegin(),snapshot.context.channels.cend());
    m_captureIoas=QSet<quint32>(snapshot.context.expectedIoas.cbegin(),snapshot.context.expectedIoas.cend());
    m_captureStartedAt=QDateTime::currentDateTimeUtc();m_capturing=true;m_captureFailed=false;
    m_automaticMasterIoas.clear();m_automaticDispatchTimes.clear();
    for(const auto &point:snapshot.context.mappings)m_automaticMasterIoas[point.masterPointId]=quint32(point.masterIoa);
    m_finishPending=false;m_automaticFinishReady=false;m_pendingEvents.clear();m_detail.clear();
    m_message=QStringLiteral("正在采集逐点合分回传，收尾后须导入后台日志。");publish();
}
void BackendVerificationState::markAutomaticDispatch(int masterId)
{
    if(m_automaticMasterIoas.contains(masterId))m_automaticDispatchTimes[m_automaticMasterIoas.value(masterId)]=QDateTime::currentDateTimeUtc();
}
void BackendVerificationState::applyAutomaticResults(const QVector<StationAutoYxResult> &results)
{
    QVector<BackendLifecycleEvent> events;
    for(const auto &result:results){BackendLifecycleEvent event;event.action="AUTO_RESULT";event.state="RUNNING";
        event.timestamp=QDateTime::currentDateTimeUtc();event.reason=StationAutoRepository::resultJson(result);
        m_snapshot.lifecycle.append(event);events.append(event);}
    emit automaticResultsApplied(events);
    emit changed();
}
void BackendVerificationState::finishAutomaticCapture(bool completed,const QString &reason)
{
    if(m_snapshot.context.sourceKind!="STATION_AUTO_YX")return;
    // The automatic owner calls this only after updates and every point result settle.
    // A failed capture may already have stopped reception; its terminal write still waits here.
    m_automaticFinishReady=true;
    if(m_capturing){finishCapture(completed,reason);return;}
    if(!m_finishPending)return;
    if(!m_captureFailed)savePendingCapture();
    emit changed();
}
void BackendVerificationState::savePendingCapture()
{
    if(m_captureWriting || m_captureFailed)return;
    const bool finish=m_finishPending
        && (m_snapshot.context.sourceKind!="STATION_AUTO_YX" || m_automaticFinishReady);
    if(m_pendingEvents.isEmpty() && !finish)return;
    m_captureFlushTimer.stop();
    m_captureRequest={};m_captureRequest.directory=m_snapshot.directory;
    m_captureRequest.runId=m_snapshot.runId;m_captureRequest.strict=strictSoe();
    m_captureRequest.operatorName=m_imports->accounts()->username();
    m_captureRequest.events=std::move(m_pendingEvents);m_pendingEvents.clear();
    m_captureRequest.finish=finish;m_captureRequest.completed=m_finishCompleted;
    m_captureRequest.reason=m_finishReason;
    m_captureWriting=true;const auto request=m_captureRequest;
    m_captureSaver.setFuture(QtConcurrent::run([request]{return BackendVerificationRepository::writeCapture(request);}));
    emit changed();
}
void BackendVerificationState::completeCaptureWrite(const BackendCaptureWriteResult &result)
{
    m_captureWriting=false;
    if(!result.error.isEmpty()){
        m_pendingEvents=m_captureRequest.events+m_pendingEvents;
        failCapture(result.error);return;
    }
    m_snapshot.runId=result.runId;
    if(result.startedAt.isValid())m_snapshot.startedAt=result.startedAt;
    m_snapshot.master+=m_captureRequest.events;
    if(m_captureRequest.finish){
        m_snapshot.finishedAt=result.finishedAt;
        m_snapshot.finishReason=m_captureRequest.reason;
        m_finishPending=false;m_snapshot.state=m_captureRequest.completed?QStringLiteral("CAPTURED"):QStringLiteral("INTERRUPTED");
        m_message=m_snapshot.master.isEmpty()&&!strictSoe()&&m_snapshot.context.sourceKind!="STATION_AUTO_YX"?QStringLiteral("本轮未收到任务遥信，未创建后台验证轮次。")
            :m_captureRequest.completed?QStringLiteral("采集证据已保存，请导入本轮后台日志核对。")
                                      :QStringLiteral("验收中断，采集证据已保存，不能形成专项通过结论。");
    }
    m_model.appendCapture(m_snapshot,m_captureRequest.events);
    emit captureAppended(m_captureRequest.events);
    m_captureRequest={};
    if(!m_captureFailed)savePendingCapture();
    emit changed();
}
void BackendVerificationState::failCapture(const QString &reason)
{
    qCWarning(PointMatchGuide::Logging::databaseCategory).noquote()
        << "backend.capture_save_failed" << "run_id=" << m_snapshot.runId << reason;
    m_captureFlushTimer.stop();
    m_captureFailed=true;m_capturing=false;m_finishPending=true;m_finishCompleted=false;
    m_message=reason;m_finishReason=reason;
    emit captureFailed();emit changed();
}
void BackendVerificationState::retryCaptureSave()
{
    if(!m_imports->accounts()->check() || !m_captureFailed || m_captureWriting)return;
    m_captureFailed=false;savePendingCapture();emit changed();
}
void BackendVerificationState::beginCapture()
{
    ++m_generation;m_reloadPending=false;m_selectedRevision=0;m_capturing=true;m_captureFailed=false;m_operationFailed=false;m_exporting=false;
    m_importNotice.clear();
    m_snapshot={};m_snapshot.directory=m_imports->projectDirectory();m_snapshot.state="RUNNING";
    m_pendingEvents.clear();m_finishPending=false;
    m_message=QStringLiteral("正在采集正式任务遥信；本轮结束后导入后台日志。");m_detail.clear();publish();
}
void BackendVerificationState::acceptEvent(quint32 ioa,bool value,quint8 quality,const QDateTime&source,const QDateTime&received)
{
    if(!m_capturing||m_captureFailed)return;
    MasterStationYxEvent event{ioa,value,quality,source,received};
    m_pendingEvents.append(event);
    if(m_pendingEvents.size()>16384){
        failCapture(QStringLiteral("后台采集证据积压，已停止验收；待写证据保留，可重试保存。"));return;
    }
    if(!m_captureFlushTimer.isActive())m_captureFlushTimer.start();
}
void BackendVerificationState::finishCapture(bool completed,const QString &reason)
{
    if(!m_capturing)return;m_capturing=false;
    m_finishPending=true;m_finishCompleted=completed;m_finishReason=reason;
    if(!m_captureFailed)savePendingCapture();
    if(!m_captureFailed)m_message=QStringLiteral("正在保存采集证据和终态，请等待完成。");
    emit changed();
}
void BackendVerificationState::finishSoeCapture(bool completed,const QString &reason)
{
    if(!strictSoe())return;
    finishCapture(completed,reason);
    emit changed();
}
void BackendVerificationState::importLog(const QUrl&url)
{
    if (!m_imports->accounts()->check()) return;
    if(url.isEmpty())return;
    m_exporting=false;
    if(!canImport()){m_operationFailed=true;m_message=QStringLiteral("请先完成站内遥信对点，再导入本轮后台日志。");emit changed();return;}
    if(!url.isLocalFile()){m_operationFailed=true;m_message=QStringLiteral("请选择本地日志文件。");emit changed();return;}
    m_working=true;m_operationFailed=false;m_message=QStringLiteral("正在导入本轮后台日志。");
    const auto path=m_snapshot.directory;const int id=m_snapshot.runId;const auto actor=m_imports->accounts()->username();
    m_worker.setFuture(QtConcurrent::run([path,id,url,actor]{return BackendVerificationTask::importLog(path,id,url.toLocalFile(),actor);}));emit changed();
}
void BackendVerificationState::verify(double threshold,int window)
{
    if(strictSoe() && m_snapshot.context.sourceKind!="STATION_AUTO_YX"){m_exporting=false;m_operationFailed=true;m_message=QStringLiteral("本轮需要按完整源时标进行 SOE 专项核对，请填写毫秒容差。");emit changed();return;}
    if (!m_imports->accounts()->check()) return;
    if(!canVerify())return;m_working=true;m_operationFailed=false;m_exporting=false;m_message=QStringLiteral("正在核对本轮后台日志。");
    const auto path=m_snapshot.directory;const int id=m_snapshot.runId;const auto actor=m_imports->accounts()->username();
    m_worker.setFuture(QtConcurrent::run([path,id,threshold,window,actor]{return BackendVerificationTask::verify(path,id,threshold,window,actor);}));emit changed();
}
void BackendVerificationState::importAndVerifyLog(const QUrl &url,double threshold,int window)
{
    if(!m_imports->accounts()->check() || url.isEmpty())return;
    m_exporting=false;
    if(!canImport() || m_snapshot.context.sourceKind!="STATION_AUTO_YX"){
        m_operationFailed=true;m_message=QStringLiteral("请等待本轮自动发送、104 检查及证据保存完成后导入日志。");emit changed();return;
    }
    if(!url.isLocalFile()){m_operationFailed=true;m_message=QStringLiteral("请选择本地日志文件。");emit changed();return;}
    m_working=true;m_operationFailed=false;m_message=QStringLiteral("正在导入并核对本轮后台日志。");
    const auto path=m_snapshot.directory;const int id=m_snapshot.runId;const auto actor=m_imports->accounts()->username();
    m_worker.setFuture(QtConcurrent::run([path,id,url,threshold,window,actor]{return BackendVerificationTask::importAndVerifyLog(path,id,url.toLocalFile(),threshold,window,actor);}));emit changed();
}
void BackendVerificationState::verifySoe(double threshold,int window,int tolerance)
{
    if(!m_imports->accounts()->check() || !canVerify() || !strictSoe())return;
    m_working=true;m_operationFailed=false;m_exporting=false;m_message=QStringLiteral("正在进行严格 SOE 核对。");
    const auto path=m_snapshot.directory;const int id=m_snapshot.runId;const auto actor=m_imports->accounts()->username();
    m_worker.setFuture(QtConcurrent::run([path,id,threshold,window,tolerance,actor]{return BackendVerificationTask::verifySoe(path,id,threshold,window,tolerance,actor);}));emit changed();
}
void BackendVerificationState::exportResults(const QUrl&url)
{
    if (!m_imports->accounts()->check()) return;
    if(url.isEmpty()||!canExport())return;
    if(!url.isLocalFile()){m_exporting=false;m_operationFailed=true;m_message=QStringLiteral("请选择本地保存位置。");emit changed();return;}
    m_working=true;m_operationFailed=false;m_exporting=true;m_message=QStringLiteral("正在导出核对明细。");
    const auto path=m_snapshot.directory;const int id=m_snapshot.runId,revision=m_selectedRevision;
    m_worker.setFuture(QtConcurrent::run([path,id,revision,url]{return revision>0?BackendVerificationTask::exportRevision(path,id,revision,url.toLocalFile()):BackendVerificationTask::exportResults(path,id,url.toLocalFile());}));emit changed();
}
void BackendVerificationState::filter(int view,const QString&search,bool problems){m_model.setView(view,search,problems);emit changed();}
void BackendVerificationState::showDetails(int row){m_detail=m_model.details(row);emit changed();}
