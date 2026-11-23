#include "stationremoteautostate.h"
#include "backendverificationstate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "reportpagestate.h"
#include "pointmatch/stationremotecheck/store/stationautorepository.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "pointmatch/common/core/projectmode.h"
#include "logging/logcategories.h"
#include <QtConcurrentRun>
#include <QJsonArray>
#include <QStringList>
#include <QUuid>
#include <QDir>
#include <QSettings>
#include <algorithm>

namespace {
QJsonArray targetPlans(const StationRemoteCheckSnapshot &snapshot)
{
    QJsonArray plans;
    for (const auto &point : snapshot.masterRows) {
        const auto choices = snapshot.childChoices.value(point.masterPointId);
        const int id = snapshot.selectedChildren.value(point.masterPointId);
        QVariantMap selected;
        for (const auto &value : choices) if (value.toMap().value("id").toInt() == id) selected = value.toMap();
        plans.append(QJsonObject{{"masterId", point.masterPointId}, {"childId", id},
            {"childName", selected.value("text").toString()}, {"childReference", selected.value("reference").toString()},
            {"children", QJsonArray::fromVariantList(choices)}});
    }
    return plans;
}
}

StationRemoteAutoState::StationRemoteAutoState(ImportPageState *imports,BackendVerificationState *backend,
    PointMatchTransport *transport,QObject *parent)
    :QObject(parent),m_imports(imports),m_backend(backend),m_transport(transport),m_engine(transport)
{
    QSettings settings;
    m_strictSoeEnabled=settings.value(QStringLiteral("stationRemote/strictSoe"),false).toBool();
    m_soeToleranceMs=qBound(0,settings.value(QStringLiteral("stationRemote/soeToleranceMs"),0).toInt(),300000);
    m_filter.setSourceModel(&m_model);
    connect(imports,&ImportPageState::projectChanged,this,&StationRemoteAutoState::reload);
    connect(imports,&ImportPageState::busyChanged,this,&StationRemoteAutoState::changed);
    connect(transport,&PointMatchTransport::channelStateChanged,this,[this]{
        if(m_preparing && !m_startCancelled){
            const auto error=pendingStartError();
            if(!error.isEmpty()){m_startCancelled=true;m_startCancelReason=error;}
        }
        refreshLiveConnection();refreshReadiness();emit changed();
    });
    connect(transport,&PointMatchTransport::soeSampleReceived,this,[this](const PointMatchSoeSample &sample){
        if(sample.cause==3 && sample.quality==0)m_model.receiveLiveValue(sample.channel,sample.ioa,sample.value);
    });
    connect(backend,&BackendVerificationState::snapshotChanged,this,&StationRemoteAutoState::refreshRows);
    connect(backend,&BackendVerificationState::automaticResultsApplied,this,[this](const auto &events){
        if(hasCurrentRun())updateRows(m_projection.appendResults(events));
    });
    connect(backend,&BackendVerificationState::captureAppended,this,[this](const auto &events){
        if(hasCurrentRun())updateRows(m_projection.appendCapture(events,m_backend->snapshot().state));
    });
    connect(backend,&BackendVerificationState::changed,this,[this]{
        if(!busy() && !m_backend->executing())m_lock.reset();
        const auto &snapshot=m_backend->snapshot();
        if(!hasCurrentRun() || snapshot.state!="CAPTURED" || !snapshot.sourceFile.isEmpty())m_logPromptPending=false;
        if(hasCurrentRun() && snapshot.runId==m_liveRunId && snapshot.runId!=m_promptedRunId
            && snapshot.state=="CAPTURED" && snapshot.sourceFile.isEmpty() && !busy() && !m_backend->executing()){
            m_promptedRunId=snapshot.runId;m_logPromptPending=true;
        }
        emit changed();
    });
    connect(&m_reader,&QFutureWatcher<StationRemoteCheckSnapshot>::finished,this,[this]{
        m_loading=false;if(m_readGeneration!=m_generation){reload();return;}
        m_snapshot=m_reader.result();m_message=m_snapshot.error;
        const auto prepared=StationAutoYx::prepare(m_snapshot.masterRows,nullptr,m_snapshot.selectedChildren);
        m_executableTargets.clear();
        for(const auto &point:prepared)if(point.error.isEmpty())m_executableTargets.append(point.mapping);
        refreshRows();refreshLiveConnection();refreshReadiness();emit changed();
    });
    connect(&m_starter,&QFutureWatcher<BackendVerificationSnapshot>::finished,this,[this]{
        const auto communicationError=pendingStartError();
        m_preparing=false;const auto snapshot=m_starter.result();
        if(!snapshot.error.isEmpty()){
            m_message=snapshot.error;
            qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
                << "station.auto_start_failed" << m_message;
            m_lock.reset();refreshRows();emit changed();return;
        }
        m_liveRunId=snapshot.runId;m_backend->beginAutomaticCapture(snapshot);
        if(m_startCancelled || !communicationError.isEmpty()){
            m_message=m_startCancelled?m_startCancelReason:communicationError;
            qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
                << "station.auto_interrupted" << "run_id=" << snapshot.runId << m_message;
            m_backend->finishAutomaticCapture(false,m_message);emit changed();return;
        }
        if(!m_engine.start(m_prepared,snapshot.context.channels,m_interval,m_snapshot.parameters.timeoutMs,m_startReceivers)){
            qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
                << "station.auto_start_failed" << "run_id=" << snapshot.runId << QStringLiteral("自动发送参数、点集或通信状态无效。");
            m_backend->finishAutomaticCapture(false,QStringLiteral("自动发送参数或点集无效。"));
        }
        emit changed();
    });
    connect(&m_saver,&QFutureWatcher<QString>::finished,this,&StationRemoteAutoState::completeSave);
    connect(&m_settingsSaver,&QFutureWatcher<QString>::finished,this,[this]{
        m_settingsSaving=false;auto error=m_settingsSaver.result();
        if(error.isEmpty()){
            m_snapshot.parameters.sendIntervalMs=m_pendingInterval;
            QSettings settings;settings.setValue(QStringLiteral("stationRemote/strictSoe"),m_pendingStrictSoeEnabled);
            settings.setValue(QStringLiteral("stationRemote/soeToleranceMs"),m_pendingSoeToleranceMs);settings.sync();
            if(settings.status()==QSettings::NoError){m_strictSoeEnabled=m_pendingStrictSoeEnabled;m_soeToleranceMs=m_pendingSoeToleranceMs;}
            else error=QStringLiteral("发送间隔已保存，但 SOE 设置保存失败，请检查应用配置的写入权限。");
        }
        m_message=error.isEmpty()?QStringLiteral("校核设置已保存。"):error;emit changed();
    });
    connect(&m_childSaver, &QFutureWatcher<QString>::finished, this, [this] {
        m_childSaving = false; const auto error = m_childSaver.result();
        if (error.isEmpty()) reload();
        else { m_message = error; refreshRows(); emit changed(); }
    });
    connect(&m_engine,&StationAutoYx::changed,this,[this]{
        const auto progress=m_engine.progress();
        if(!m_engine.active() || (progress.stage!="ACTION" && progress.stage!="RESET")
            || (progress.stage=="ACTION" && !progress.currentPointId))m_currentPointId=0;
        if(!busy() && !m_backend->executing())m_lock.reset();
        emit changed();
    });
    connect(&m_engine,&StationAutoYx::stageStarted,this,[this](int id,const QString &stage){
        m_dispatched[id]=stage;m_model.checking(id,stage);
        if(stage=="ACTION" || stage=="RESET") {m_currentPointId=id;emit currentPointDispatched(id);}
        emit changed();
    });
    connect(&m_engine,&StationAutoYx::sampleCaptured,m_backend,&BackendVerificationState::acceptAutomaticSample);
    connect(&m_engine,&StationAutoYx::simulatedValueUpdated,&m_model,&StationAutoModel::updateSimulatedValue);
    connect(&m_engine,&StationAutoYx::unsettledUpdateFinished,this,[this](quint64 request,PointMatchTransport::UpdateResult result){
        const char *status=result==PointMatchTransport::UpdateResult::Updated?"Updated"
            :result==PointMatchTransport::UpdateResult::Cancelled?"Cancelled"
            :result==PointMatchTransport::UpdateResult::TimedOut?"TimedOut":"Rejected";
        qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
            << "station.auto_late_update" << "run_id=" << m_backend->snapshot().runId
            << "request_id=" << request << "result=" << status << QStringLiteral("迟到终态已到达，原未知记录保留。");
    });
    connect(&m_engine,&StationAutoYx::resultReady,this,[this](const StationAutoYxResult &result){m_pending.append(result);flushResults();});
    connect(&m_engine,&StationAutoYx::finished,this,[this](bool completed,const QString &reason){
        m_finishPending=true;
        if(!m_saveFailed){m_finishCompleted=completed;m_finishReason=reason;m_message=reason;}
        if(!completed)qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
            << "station.auto_interrupted" << "run_id=" << m_backend->snapshot().runId << reason;
        flushResults();finishCapture();emit changed();
    });
}
StationRemoteAutoState::~StationRemoteAutoState(){waitForWrites();m_reader.waitForFinished();}
int StationRemoteAutoState::visibleRowForPoint(int masterId)const
{
    const int row=m_model.rowForPoint(masterId);
    return row<0?-1:m_filter.mapFromSource(m_model.index(row,0)).row();
}
void StationRemoteAutoState::reload()
{
    if(busy())return;
    const QString directory=m_imports->hasProject()?m_imports->projectDirectory():QString();
    if(directory!=m_liveDirectory){
        m_liveDirectory=directory;m_liveConnected=false;m_liveChannels.clear();m_model.clearLiveValues();
    }
    ++m_generation;m_snapshot={};m_detail.clear();m_liveRunId=0;m_promptedRunId=0;m_logPromptPending=false;m_displayCleared=false;
    m_hasCurrentRun=false;m_hasReadableTarget=false;m_executableTargets.clear();
    if(m_loading)return;
    if(!m_imports->hasProject() || m_imports->projectModeId()!=QLatin1String(ProjectMode::kStationRemoteCheck)){refreshRows();emit changed();return;}
    m_loading=true;m_readGeneration=m_generation;const auto path=m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path]{return StationRemoteCheckRepository::read(path);}));emit changed();
}
void StationRemoteAutoState::refreshLiveConnection()
{
    QVector<int> channels;bool connected=m_imports->hasProject()
        && m_imports->projectModeId()==QLatin1String(ProjectMode::kStationRemoteCheck)
        && m_transport->is61850ServerRunning() && m_transport->is104Connected();
    for(const auto &value:m_transport->acceptanceChannels()){
        const auto channel=value.toMap();channels.append(channel.value("channel").toInt());
        connected &= channel.value("connected").toBool();
    }
    std::sort(channels.begin(),channels.end());connected &= !channels.isEmpty();
    if(!connected){if(m_liveConnected){m_liveConnected=false;m_liveChannels.clear();m_model.clearLiveValues();}return;}
    if(!m_liveConnected || channels!=m_liveChannels){
        m_liveConnected=true;m_liveChannels=channels;m_model.resetLiveValues(channels);
    }
}
bool StationRemoteAutoState::canStart()const
{
    return startHint().isEmpty();
}
bool StationRemoteAutoState::canStopServicesWhileUnsettled()const
{
    return m_engine.hasUnsettledUpdate() && !running() && !m_preparing && !m_saving
        && !m_saveFailed && !m_finishPending && !m_settingsSaving && !m_childSaving && !m_backend->executing();
}
int StationRemoteAutoState::intervalMs()const
{
    const int interval=m_snapshot.parameters.sendIntervalMs;
    return interval>=10 && interval<=300000?interval:200;
}
bool StationRemoteAutoState::canConfigure()const
{
    return m_imports->projectModeId()==QLatin1String(ProjectMode::kStationRemoteCheck)
        && ready() && m_imports->accounts()->canOperate() && !m_imports->accounts()->locked()
        && !busy() && !m_backend->busy() && !m_backend->executing() && !m_imports->busy()
        && !m_imports->pointMatchBusy() && !qobject_cast<ReportPageState*>(m_imports->report())->exporting();
}
bool StationRemoteAutoState::needsLogVerification()const
{
    return hasCurrentRun() && m_backend->snapshot().state=="CAPTURED";
}
void StationRemoteAutoState::saveInterval(int interval)
{
    saveSettings(interval,m_strictSoeEnabled,m_soeToleranceMs);
}
void StationRemoteAutoState::saveSettings(int interval,bool strictSoe,int toleranceMs)
{
    if(!m_imports->accounts()->check() || !canConfigure())return;
    if(interval<10 || interval>300000){m_message=QStringLiteral("发送间隔须为 10～300000 ms。");emit changed();return;}
    if(toleranceMs<0 || toleranceMs>300000){m_message=QStringLiteral("SOE 时标容差须为 0～300000 ms。");emit changed();return;}
    m_pendingStrictSoeEnabled=strictSoe;m_pendingSoeToleranceMs=toleranceMs;
    m_pendingInterval=interval;m_settingsSaving=true;m_message=QStringLiteral("正在保存发送间隔。");
    const auto directory=m_snapshot.directory;
    m_settingsSaver.setFuture(QtConcurrent::run([directory,interval]{return StationAutoRepository::saveInterval(directory,interval);}));emit changed();
}
QString StationRemoteAutoState::startHint()const
{
    if(m_imports->projectModeId()!=QLatin1String(ProjectMode::kStationRemoteCheck))return QStringLiteral("请打开站内远动校核工程。");
    if(!m_imports->accounts()->canOperate() || m_imports->accounts()->locked())return QStringLiteral("当前账号没有操作权限或已锁定。");
    if(m_loading)return QStringLiteral("正在读取主站遥信点表。");
    if(!ready())return QStringLiteral("请导入 SCD、RCD 和含遥信的主站点表，检查关联。");
    if(m_snapshot.masterRows.size()>10000)return QStringLiteral("单轮主站遥信最多 10000 点，请检查主站点表。");
    if(m_engine.hasUnsettledUpdate())return QStringLiteral("上轮 61850 更新结果尚未返回，请等待协议收尾并核对现场状态。");
    if(qobject_cast<NetworkPageState*>(m_imports->network())->stoppingServices())
        return QStringLiteral("正在停止通信服务，请等待结束后重新建立通道。");
    if(busy() || m_backend->busy() || m_backend->executing() || m_imports->busy()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting())return QStringLiteral("请等待当前任务及证据保存完成。");
    if(m_backend->historical())return QStringLiteral("请返回当前核对修订后开始新任务。");
    const auto channels=m_transport->acceptanceChannels();int connected=0;
    for(const auto &value:channels)connected+=value.toMap().value("connected").toBool();
    QStringList missing;
    if(channels.isEmpty())missing.append(QStringLiteral("未配置启用的网关机 104 通道"));
    else if(connected!=channels.size() || !m_transport->is104Connected())
        missing.append(connected>0?QStringLiteral("网关机 104 通道未全部连接"):QStringLiteral("网关机 104 通道未连接"));
    if(!m_transport->is61850ServerRunning())missing.append(QStringLiteral("61850 服务未启动"));
    else {
        const auto issue=m_transport->stationReceiverIssue(m_transport->stationReceiverSnapshot());
        if(!issue.isEmpty())missing.append(issue);
    }
    if(!missing.isEmpty())return QStringLiteral("通信未就绪：%1。请在“通道建立”页面完成连接。").arg(missing.join(QStringLiteral("；")));
    if(m_executableTargets.isEmpty())return QStringLiteral("主站遥信尚无可执行的唯一映射，请修复主站—RCD—SCD 关联。");
    if(!m_hasReadableTarget)return QStringLiteral("没有可自动变位的遥信：目标 IED 未接入或无法读取当前遥信值。");
    return {};
}
bool StationRemoteAutoState::completed()const
{
    return hasCurrentRun() && StationAutoSummary::completed(m_backend->snapshot());
}
QString StationRemoteAutoState::message()const
{
    if(m_saveFailed)return m_message;
    if(m_engine.hasUnsettledUpdate())return QStringLiteral("本轮已中断，61850 更新结果未知；等待协议收尾并核对现场状态。");
    if(hasCurrentRun() && !busy() && m_finishCompleted && m_message==m_finishReason)return phase();
    return m_message;
}
bool StationRemoteAutoState::hasCurrentRun()const
{
    return !m_preparing && m_hasCurrentRun;
}
bool StationRemoteAutoState::matchesCurrentRun()const
{
    if(m_preparing)return false;
    const auto &snapshot=m_backend->snapshot();QJsonArray files;
    for(const auto &file:m_snapshot.files)files.append(QJsonObject::fromVariantMap(file.toMap()));
    for (const auto &value : snapshot.context.basis.value("points").toArray()) {
        const auto point = value.toObject(); const int id = point.value("masterId").toInt();
        if (point.value("childId").toInt() != m_snapshot.selectedChildren.value(id)) return false;
    }
    return snapshot.directory==m_snapshot.directory && snapshot.context.basis.value("files").toArray()==files
        && snapshot.context.sourceKind=="STATION_AUTO_YX";
}
QString StationRemoteAutoState::phase()const
{
    if(m_saveFailed)return QStringLiteral("结果保存失败 · 请重试保存");
    if(m_engine.hasUnsettledUpdate())return QStringLiteral("本轮已中断 · 等待 61850 在途更新终态");
    if(m_settingsSaving)return QStringLiteral("正在保存校核设置");
    if(m_preparing)return QStringLiteral("正在创建本轮任务");
    if(running())return m_engine.phase();
    if(m_backend->executing() && hasCurrentRun() && m_backend->snapshot().state!="RUNNING")return QStringLiteral("正在处理后台日志");
    if(busy() || m_backend->executing())return QStringLiteral("正在保存本轮证据");
    const auto &snapshot=m_backend->snapshot();
    if(!hasCurrentRun())return QStringLiteral("待开始自动校核");
    if(snapshot.state=="INTERRUPTED" || snapshot.state=="RUNNING")return QStringLiteral("本轮中断 · 请检查后开始新任务");
    if(completed())return m_allPointsPassed?QStringLiteral("本轮核对已完成 · 全部通过")
                                         :QStringLiteral("本轮核对已完成 · 存在异常，请查看报告");
    return snapshot.sourceFile.isEmpty()?QStringLiteral("自动阶段已结束 · 待导入本轮后台日志")
                                       :QStringLiteral("日志已保存 · 核对未完成");
}
QVariantMap StationRemoteAutoState::nextAction()const
{
    const auto action=[](const QString &text,const QString &kind,bool enabled,const QString &description){
        return QVariantMap{{"text",text},{"kind",kind},{"enabled",enabled},{"description",description}};
    };
    if(m_saveFailed || m_backend->persistenceFailed())
        return action(QStringLiteral("等待证据保存"),"waiting",false,QStringLiteral("请先重试保存本轮结果或证据。"));
    if(m_preparing || running())
        return action(QStringLiteral("等待自动校核"),"waiting",false,QStringLiteral("自动校核及证据保存完成后，继续核对本轮后台日志。"));
    if(busy() || m_backend->capturing() || (m_backend->executing() && m_backend->snapshot().state=="RUNNING"))
        return action(QStringLiteral("等待证据保存"),"waiting",false,QStringLiteral("本轮证据保存完成后才可导入日志。"));
    if(m_backend->busy())return action(QStringLiteral("处理中"),"waiting",false,m_backend->message());
    if(needsLogVerification()){
        const bool imported=!m_backend->snapshot().sourceFile.isEmpty();
        return action(imported?QStringLiteral("继续核对"):QStringLiteral("导入后台日志"),"logs",m_backend->canImport(),
            imported?QStringLiteral("打开本轮日志核对，使用已导入日志继续处理。")
                    :QStringLiteral("导入本轮监控后台遥信日志，完成核对后查看报告。"));
    }
    return action(QStringLiteral("查看执行报告"),"report",completed(),
        completed()?QStringLiteral("查看本轮结论及完整报告；核对完成允许存在异常。")
                   :QStringLiteral("完成本轮自动校核、证据保存及后台日志核对后可查看报告。"));
}
QString StationRemoteAutoState::progressText()const
{
    if(!running() || m_saveFailed)return phase();
    if(interrupting())return m_engine.phase();
    const auto progress=m_engine.progress();
    QString text;
    if(progress.stage=="INIT")
        text=QStringLiteral("全点置分 · %1/%2 点").arg(progress.initialized).arg(progress.total);
    else
        text=QStringLiteral("逐点合分 · 已处理 %1/%2 点 · %3")
            .arg(progress.processed).arg(progress.total)
            .arg(progress.stage=="ACTION"?QStringLiteral("置合"):QStringLiteral("置分"));
    if(paused())text=QStringLiteral("已暂停 · ")+text;
    else if(pausing())text=QStringLiteral("暂停中 · ")+text;
    else if(finishing())text=QStringLiteral("收尾中 · ")+text;
    if(!progress.currentPointName.isEmpty())
        text+=QStringLiteral(" · 当前 %1 %2").arg(progress.currentPointNo).arg(progress.currentPointName);
    return text;
}
void StationRemoteAutoState::refreshRows()
{
    m_hasCurrentRun=matchesCurrentRun();
    auto snapshot=m_backend->snapshot();
    if(snapshot.runId!=m_clearedRunId || snapshot.historyRevisionId!=m_clearedHistoryRevisionId
        || snapshot.checkRevisionId!=m_clearedCheckRevisionId)m_displayCleared=false;
    if(!hasCurrentRun()){
        snapshot={};snapshot.context.mappings=m_snapshot.masterRows;
        snapshot.context.basis["points"]=targetPlans(m_snapshot);
    }
    m_projection.reset(snapshot);
    auto rows=m_projection.rows();
    m_allPointsPassed=!rows.isEmpty() && std::all_of(rows.cbegin(),rows.cend(),[](const auto &row){return row.status=="PASS";});
    updateReadiness(rows);
    m_model.load(std::move(rows),m_displayCleared);
    for(auto it=m_dispatched.cbegin();it!=m_dispatched.cend();++it)m_model.checking(it.key(),it.value());
}
void StationRemoteAutoState::updateReadiness(QVector<StationAutoRow> &rows) const
{
    for(auto &row:rows)row.readinessReason.clear();
    if(m_transport->is61850ServerRunning() && m_transport->hasRequiredReportReceivers()){
        // The table consumes the cached readiness snapshot; execution performs
        // its existing live value checks when the user starts a task.
        for(auto &row:rows)if(row.mappingReason.isEmpty()
            && m_transport->asyncPointReadiness(row.mapping.scdReference,PointType::YX)!=PointMatchReadiness::Ready)
            row.readinessReason=QStringLiteral("目标 IED 未接入或 Reference 暂不可用。");
    }
}
void StationRemoteAutoState::updateRows(QVector<StationAutoRow> rows)
{
    updateReadiness(rows);
    QVector<QPair<int,QString>> checking;
    for(const auto &row:rows){
        const auto stage=m_dispatched.constFind(row.mapping.masterPointId);
        if(stage!=m_dispatched.cend())checking.append({stage.key(),stage.value()});
    }
    m_model.updateRows(std::move(rows),m_displayCleared);
    for(const auto &point:checking)m_model.checking(point.first,point.second);
    const auto statistics=m_model.statistics();
    m_allPointsPassed=statistics.value("total").toInt()>0 && statistics.value("passed")==statistics.value("total");
}
void StationRemoteAutoState::refreshReadiness()
{
    QVector<StationAutoRow> changed;
    const bool online=m_transport->is61850ServerRunning() && m_transport->hasRequiredReportReceivers();
    m_hasReadableTarget=false;
    if(online)for(const auto &target:m_executableTargets){
        bool value=false;
        if(m_transport->is61850PointReady(target.scdReference,PointType::YX)
            && m_transport->readYXValue(target.scdReference,value)){m_hasReadableTarget=true;break;}
    }
    for(int i=0;i<m_model.rowCount();++i){
        const auto &row=m_model.row(i);
        const auto reason=online && row.mappingReason.isEmpty()
            && m_transport->asyncPointReadiness(row.mapping.scdReference,PointType::YX)!=PointMatchReadiness::Ready
            ?QStringLiteral("目标 IED 未接入或 Reference 暂不可用。"):QString();
        if(reason!=row.readinessReason){auto updated=row;updated.readinessReason=reason;changed.append(std::move(updated));}
    }
    m_model.updateRows(std::move(changed));
}
QString StationRemoteAutoState::pendingStartError() const
{
    QSet<int> connected;
    for(const auto &value:m_transport->acceptanceChannels()){
        const auto channel=value.toMap();
        if(channel.value("connected").toBool())connected.insert(channel.value("channel").toInt());
    }
    if(!m_transport->is61850ServerRunning())
        return QStringLiteral("任务创建期间 61850 服务停止，本轮中断，尚未发送。请检查后重新开始。");
    for(int channel:m_startChannels)if(!connected.contains(channel))
        return QStringLiteral("任务创建期间 104 通道 %1 断开，本轮中断，尚未发送。请检查后重新开始。").arg(channel+1);
    const auto issue=m_transport->stationReceiverIssue(m_startReceivers);
    if(!issue.isEmpty())return QStringLiteral("任务创建期间%1，本轮中断，尚未发送。请检查后重新开始。").arg(issue);
    for(const auto &point:m_prepared)if(point.error.isEmpty()
        && !m_transport->is61850PointReady(point.mapping.scdReference,PointType::YX))
        return QStringLiteral("任务创建期间目标 IED 或遥信引用未就绪，本轮中断，尚未发送。请检查后重新开始。");
    return {};
}
void StationRemoteAutoState::start(int interval)
{
    if(interval==0)interval=intervalMs();
    if(!canStart()){m_message=startHint();emit changed();return;}
    if(interval<10 || interval>300000){m_message=QStringLiteral("发送间隔须为 10～300000 ms。");emit changed();return;}
    if(!m_imports->accounts()->authorize(this,"START_STATION_AUTO_YX",
        QStringLiteral("主站点表自动遥信校核：%1 点，先全点输出置分，再逐点输出合→分，阶段间隔 %2 ms。").arg(m_snapshot.masterRows.size()).arg(interval),
        [this,interval]{start(interval);}))return;
    m_prepared=StationAutoYx::prepare(m_snapshot.masterRows,m_transport,m_snapshot.selectedChildren);
    m_preparedIndex.clear();for(int i=0;i<m_prepared.size();++i)m_preparedIndex.insert(m_prepared[i].mapping.masterPointId,i);
    bool executable=false;for(const auto &point:m_prepared)executable|=point.error.isEmpty();
    if(!executable){m_message=QStringLiteral("本轮没有可自动变位的遥信，请检查关联、点号及目标 IED 接入。");emit changed();return;}
    m_lock=std::make_unique<QLockFile>(QDir(m_snapshot.directory).filePath(".qmlimport.lock"));m_lock->setStaleLockTime(0);
    if(!m_lock->tryLock(0)){m_lock.reset();m_message=QStringLiteral("工程正在执行其他任务。");emit changed();return;}
    BackendVerificationContext context;context.sourceKind="STATION_AUTO_YX";
    context.sourceRunId=QUuid::createUuid().toString(QUuid::WithoutBraces);context.operatorName=m_imports->accounts()->username();
    context.mappings=m_snapshot.masterRows;
    for(const auto &value:m_transport->acceptanceChannels())context.channels.append(value.toMap().value("channel").toInt());
    QJsonArray points,files;QSet<quint32> ioas;
    QHash<int,QJsonObject> targets;
    for(const auto &value:targetPlans(m_snapshot))targets[value.toObject().value("masterId").toInt()]=value.toObject();
    for(const auto &point:m_prepared){const auto &m=point.mapping;
        auto plan=targets.value(m.masterPointId);
        plan["mappingId"]=m.id;plan["ioa"]=m.masterIoa;
        plan["initialInput"]=point.input;plan["actionInput"]=!point.input;plan["resetInput"]=point.input;plan["error"]=point.error;
        // A composite output cannot be inferred from one leaf's current value.
        if(!point.childMemberId){plan["initialOutput"]=point.initialOutput;plan["initialChanged"]=point.initialOutput;}
        points.append(plan);
        if(m.masterIoa>0 && m.masterIoa<=0xffffff)ioas.insert(quint32(m.masterIoa));
    }
    context.expectedIoas=ioas.values().toVector();std::sort(context.expectedIoas.begin(),context.expectedIoas.end());
    for(const auto &file:m_snapshot.files)files.append(QJsonObject::fromVariantMap(file.toMap()));
    context.basis={{"points",points},{"files",files},{"intervalMs",interval},{"timeoutMs",m_snapshot.parameters.timeoutMs},
        {"outputSequence","0-1-0"},{"sequenceVersion",3}};
    context.basis["backendCheckKind"]=m_strictSoeEnabled?QStringLiteral("SOE"):QStringLiteral("LOG");
    if(m_strictSoeEnabled)context.basis["soeToleranceMs"]=m_soeToleranceMs;
    context.basis["channels"]=QJsonArray::fromVariantList(m_transport->acceptanceChannels());
    context.basis["commonAddress"]=m_transport->commonAddress();
    m_startReceivers=m_transport->stationReceiverSnapshot();
    context.basis["receivers"]=QJsonArray::fromVariantList(qobject_cast<NetworkPageState*>(m_imports->network())->receivers());
    context.basis["stationReceiverSessions"]=QJsonArray::fromVariantList(m_startReceivers);
    m_startChannels=context.channels;m_startCancelReason.clear();
    m_interval=interval;m_preparing=true;m_startCancelled=false;m_logPromptPending=false;m_displayCleared=false;m_pending.clear();m_writing.clear();m_dispatched.clear();m_message.clear();
    refreshRows();
    const auto path=m_snapshot.directory;
    m_starter.setFuture(QtConcurrent::run([path,context]{int id=-1;BackendVerificationSnapshot snapshot;
        snapshot.error=StationAutoRepository::begin(path,context,id);
        return snapshot.error.isEmpty()?BackendVerificationRepository::read(path,id):snapshot;}));
    emit changed();
}
void StationRemoteAutoState::flushResults()
{
    if(m_saving || m_saveFailed || m_pending.isEmpty())return;
    m_writing=std::move(m_pending);m_pending.clear();m_saving=true;
    const auto path=m_snapshot.directory;const int id=m_backend->snapshot().runId;
    const auto results=m_writing;const auto actor=m_imports->accounts()->username();
    m_saver.setFuture(QtConcurrent::run([path,id,results,actor]{return StationAutoRepository::saveResults(path,id,results,actor);}));emit changed();
}
void StationRemoteAutoState::completeSave()
{
    if(!m_saving)return;m_saving=false;const auto error=m_saver.result();
    if(!error.isEmpty()){
        qCWarning(PointMatchGuide::Logging::databaseCategory).noquote()
            << "station.auto_result_save_failed" << "run_id=" << m_backend->snapshot().runId << error;
        m_pending=m_writing+m_pending;m_writing.clear();m_saveFailed=true;m_message=error;
        m_finishCompleted=false;m_finishReason=error;m_engine.stop(error);emit changed();return;
    }
    const auto results=std::move(m_writing);m_writing.clear();
    for(const auto &result:results){
        const int index=m_preparedIndex.value(result.masterId,-1);
        const bool blocked=result.status=="SKIP" && result.stage=="INIT" && index>=0 && !m_prepared[index].error.isEmpty();
        if(result.status!="FAIL" && result.status!="TIMEOUT" && result.status!="UNKNOWN" && !blocked)continue;
        const auto mapping=index>=0?m_prepared[index].mapping:PointMappingRecord{};
        qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
            << "station.auto_point" << "run_id=" << m_backend->snapshot().runId
            << "master_id=" << result.masterId << "ioa=" << mapping.masterIoa
            << "name=" << mapping.masterPointName << "stage=" << result.stage
            << "status=" << result.status << "reason=" << result.reason;
    }
    for(const auto &result:results)if(m_dispatched.value(result.masterId)==result.stage || result.stage=="CYCLE")m_dispatched.remove(result.masterId);
    m_backend->applyAutomaticResults(results);
    flushResults();finishCapture();emit changed();
}
void StationRemoteAutoState::finishCapture()
{
    if(!m_finishPending || m_saving || m_saveFailed || !m_pending.isEmpty())return;
    m_finishPending=false;m_backend->finishAutomaticCapture(m_finishCompleted,m_finishReason);emit changed();
}
void StationRemoteAutoState::retrySave(){if(!m_imports->accounts()->check() || !m_saveFailed)return;m_saveFailed=false;flushResults();}
void StationRemoteAutoState::clear()
{
    if(!canConfigure() || !m_imports->accounts()->check())return;
    const auto &snapshot=m_backend->snapshot();
    m_clearedRunId=snapshot.runId;m_clearedHistoryRevisionId=snapshot.historyRevisionId;m_clearedCheckRevisionId=snapshot.checkRevisionId;
    m_displayCleared=true;m_detail.clear();refreshRows();emit changed();
}
void StationRemoteAutoState::resume(){if(m_imports->accounts()->check())m_engine.resume();}
void StationRemoteAutoState::finishSending(){m_imports->accounts()->invalidate(this);m_engine.finishSending();}
void StationRemoteAutoState::stop(){stop({});}
void StationRemoteAutoState::stop(const QString &reason)
{
    m_imports->accounts()->invalidate(this);
    if(m_preparing){m_startCancelled=true;m_startCancelReason=reason.isEmpty()?QStringLiteral("任务创建期间已停止，尚未发送。"):reason;}
    m_engine.stop(reason);
}
void StationRemoteAutoState::showDetails(int row)
{
    const auto source=m_filter.mapToSource(m_filter.index(row,0));m_detail=m_model.row(source.row()).detail;emit changed();
}
void StationRemoteAutoState::selectChild(int row, int choice)
{
    if (!canConfigure() || !m_imports->accounts()->check()) return;
    const auto source = m_filter.mapToSource(m_filter.index(row, 0));
    if (!source.isValid()) return;
    const auto &point = m_model.row(source.row());
    if (!point.choiceEnabled || choice < 0 || choice >= point.choices.size()) return;
    const int masterId = point.mapping.masterPointId;
    const int memberId = point.choices[choice].toMap().value("id").toInt();
    if (memberId == m_snapshot.selectedChildren.value(masterId)) return;
    m_childSaving = true; m_message = QStringLiteral("正在保存子信号选择。");
    const auto directory = m_snapshot.directory;
    m_childSaver.setFuture(QtConcurrent::run([directory, masterId, memberId] {
        return StationAutoRepository::selectChild(directory, masterId, memberId);
    })); emit changed();
}
void StationRemoteAutoState::waitForWrites()
{
    disconnect(&m_starter,nullptr,this,nullptr);disconnect(&m_saver,nullptr,this,nullptr);
    disconnect(&m_settingsSaver,nullptr,this,nullptr);m_settingsSaver.waitForFinished();
    disconnect(&m_childSaver,nullptr,this,nullptr);m_childSaver.waitForFinished();
    if(m_preparing){m_starter.waitForFinished();const auto snapshot=m_starter.result();m_preparing=false;
        if(snapshot.error.isEmpty()){m_backend->beginAutomaticCapture(snapshot);m_finishPending=true;m_finishCompleted=false;m_finishReason=QStringLiteral("任务创建期间退出，尚未发送。");}}
    m_engine.prepareForTeardown();
    while(m_saving){m_saver.waitForFinished();completeSave();}
    finishCapture();
    if(m_backend->snapshot().context.sourceKind=="STATION_AUTO_YX")m_backend->waitForCaptureWrites();
}
