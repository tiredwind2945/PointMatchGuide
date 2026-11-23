#include "simulationpagestate.h"
#include "pointmatch/stationremotecheck/store/yxstrategystore.h"
#include "pointmatch/stationremotecheck/store/yxbatchstore.h"
#include "pointmatch/stationremotecheck/core/yxcompositepolicy.h"
#include "projectdata/matching/gatewaynetworkpolicy.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include <QJsonDocument>
#include <QJsonObject>
#include "backendverificationstate.h"
#include "stationremoteautostate.h"
#include "reportpagestate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "qmlpointmatchtransport.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "pointmatch/stationremotecheck/ui/stationremotecheckasyncdata.h"
#include <QtConcurrentRun>
#include <QDir>
#include <QTimer>
#include <cmath>

SimulationPageState::SimulationPageState(ImportPageState *imports, QObject *parent, PointMatchTransport *transport)
    : QObject(parent ? parent : imports), m_imports(imports), m_transport(transport)
{
    if (!m_transport) {
        m_protocol = new QmlPointMatchTransport(qobject_cast<NetworkPageState*>(imports->network()), this);
        m_transport = m_protocol;
    }
    m_backend=new BackendVerificationState(imports,this);
    m_backend->attachTransport(m_transport);
    m_automatic=new StationRemoteAutoState(imports,m_backend,m_transport,this);
    connect(m_automatic,&StationRemoteAutoState::changed,this,&SimulationPageState::changed);
    connect(m_automatic,&StationRemoteAutoState::changed,this,[this]{
        if (m_stopServicesWanted && !busy()) QTimer::singleShot(0, this, [this]{ if (m_stopServicesWanted && !busy()) stopServices(); });
    });
    connect(m_backend,&BackendVerificationState::captureFailed,this,[this]{
        if(m_backend->snapshot().context.sourceKind=="STATION_AUTO_YX")
            m_automatic->stop(m_backend->message());
        else stop();
    });
    connect(m_backend,&BackendVerificationState::changed,this,[this]{
        if(m_stopServicesWanted && m_automatic && m_automatic->canStopServicesWhileUnsettled())
            QTimer::singleShot(0,this,[this]{if(m_stopServicesWanted)stopServices();});
        if(!running() && !m_backend->executing()){
            m_lock.reset();
            if(m_stopServicesWanted)stopServices();
        }
    });
    connect(m_backend,&BackendVerificationState::changed,this,&SimulationPageState::changed);
    m_filter.setSourceModel(&m_model);
    connect(m_transport, &PointMatchTransport::channelStateChanged, this, &SimulationPageState::changed);
    connect(imports, &ImportPageState::projectChanged, this, &SimulationPageState::reload);
    connect(imports, &ImportPageState::busyChanged, this, &SimulationPageState::changed);
    connect(&m_loader, &QFutureWatcher<StationRemoteCheckSnapshot>::finished, this, [this] {
        m_loading=false;
        if (m_readGeneration!=m_generation) { reload(); return; }
        m_snapshot=m_loader.result(); m_message=m_snapshot.error; m_ready=m_message.isEmpty();
        m_model.load(m_snapshot.rows);
        m_compositePointOptions=m_ready?buildCompositeOptions():QVariantList{};
        m_strategyBatches= m_ready ? YxBatchStore::list(m_snapshot.directory) : QVariantList{};
        if (m_protocol) m_protocol->setPoints(m_snapshot.protocolPoints);
        // ReportPageState is created after the default simulation state.
        connect(qobject_cast<ReportPageState*>(m_imports->report()), &ReportPageState::changed,
                this, &SimulationPageState::changed, Qt::UniqueConnection);
        emit changed();
    });
}
SimulationPageState::~SimulationPageState()
{
    stop();
    delete m_automatic;m_automatic=nullptr;
    if (m_engine) m_engine->waitForPendingSave();
    waitForSequenceWrites();
    m_backend->waitForCaptureWrites();
    m_loader.waitForFinished();
}
QObject *SimulationPageState::backend() const { return m_backend; }
QObject *SimulationPageState::automatic() const { return m_automatic; }
bool SimulationPageState::running() const {return strategyActive() || (m_engine && m_engine->isRunning()) || (m_automatic && m_automatic->busy());}
bool SimulationPageState::busy() const { return running() || m_backend->executing(); }
bool SimulationPageState::supported() const { return m_imports->projectMode()==QStringLiteral("站内远动校核"); }
bool SimulationPageState::channel104Ready() const { return m_transport->is104Connected(); }
bool SimulationPageState::serverReady() const { return m_transport->is61850ServerRunning(); }
bool SimulationPageState::receiverReady() const { return m_transport->hasRequiredReportReceivers(); }
QVector<int> SimulationPageState::selectedMappingIds() const
{
    QVector<int> ids;
    for (int row = 0; row < m_model.rowCount(); ++row) {
        if (m_filter.acceptsExecutionRow(row) && m_model.selected(row)
            && StationRemoteCheckPolicy::hasRcdScdMapping(m_model.row(row)))
            ids.append(m_model.row(row).id);
    }
    return ids;
}
bool SimulationPageState::requiresTestValue() const
{
    for (int row = 0; row < m_model.rowCount(); ++row) {
        const auto &point = m_model.row(row);
        if (m_filter.acceptsExecutionRow(row) && m_model.selected(row) && StationRemoteCheckPolicy::hasRcdScdMapping(point)
            && (point.rcdPointType == PointType::YC || point.rcdPointType == PointType::YT)) return true;
    }
    return false;
}
bool SimulationPageState::canStart() const
{
    return m_ready && supported() && !m_loading && !busy() && !m_imports->busy()
        && !qobject_cast<ReportPageState*>(m_imports->report())->exporting()
        && channel104Ready() && serverReady() && receiverReady() && !selectedMappingIds().isEmpty();
}
bool SimulationPageState::hasData() const
{
    if (!m_ready || !supported()) return false;
    for (const auto &point : m_snapshot.rows)
        if (StationRemoteCheckPolicy::hasRcdScdMapping(point)) return true;
    return false;
}
QString SimulationPageState::startHint() const
{
    if (m_loading) return QStringLiteral("正在加载点表…");
    if (!m_ready || !supported()) return QStringLiteral("请先打开有效的站内远动校核工程。");
    QStringList missing;
    if (!channel104Ready()) missing.append(QStringLiteral("104 通道未连接"));
    if (!serverReady()) missing.append(QStringLiteral("61850 服务未启动"));
    else if (!receiverReady()) missing.append(QStringLiteral("等待 61850 接收方接入"));
    if (!missing.isEmpty()) return missing.join(QStringLiteral(" · ")) + QStringLiteral("；请前往通道配置。");
    if (selectedMappingIds().isEmpty()) return QStringLiteral("请勾选至少一个可执行的点位。");
    if (busy() || m_imports->busy() || qobject_cast<ReportPageState*>(m_imports->report())->exporting())
        return QStringLiteral("请等待当前任务结束。");
    return QStringLiteral("通信就绪 · 可开始对点");
}
QString SimulationPageState::progress() const { return m_progress.isEmpty() ? startHint() : m_progress; }
QString SimulationPageState::counts() const
{
    return QStringLiteral("显示 %1 / %2 点 · %3 %4 点 · 本轮通过 %5 · 失败 %6")
        .arg(m_filter.rowCount()).arg(statistics().value("total").toInt())
        .arg(running() ? QStringLiteral("本轮任务") : QStringLiteral("执行范围内已选"))
        .arg(running() ? m_roundTotal : selectedMappingIds().size()).arg(m_pass).arg(m_fail);
}
QVariantList SimulationPageState::bayOptions() const
{
    QMap<int,QString> bays;for(const auto &point:m_snapshot.rows)if(point.bayId>0)bays[point.bayId]=point.bayName;
    return PointMatchTableFilter::bayOptions(bays);
}
void SimulationPageState::setBayFilter(int id)
{
    if(m_imports->accounts()->locked())return;
    bool valid=false;for(const auto &option:bayOptions())valid|=option.toMap().value("id").toInt()==id;
    if(!valid)return;m_filter.setBay(id);emit changed();
}
int SimulationPageState::currentRow() const
{
    const int row = m_model.currentRow();
    return row < 0 ? -1 : m_filter.mapFromSource(m_model.index(row, 0)).row();
}
int SimulationPageState::visibleRowForMapping(int mappingId) const
{
    const int row = m_model.rowForMapping(mappingId);
    return row < 0 ? -1 : m_filter.mapFromSource(m_model.index(row, 0)).row();
}
QVariantMap SimulationPageState::columnFilters() const
{
    QVariantMap filters;
    for (int column = 1; column < m_model.columnCount(); ++column)
        filters.insert(QString::number(column), m_filter.columnFilter(column));
    return filters;
}
int SimulationPageState::visibleSelectionState() const
{
    int executable = 0;
    int selected = 0;
    for (int i = 0; i < m_filter.rowCount(); ++i) {
        const int row = m_filter.mapToSource(m_filter.index(i, 0)).row();
        if (!StationRemoteCheckPolicy::hasRcdScdMapping(m_model.row(row))) continue;
        ++executable;
        if (m_model.selected(row)) ++selected;
    }
    return selected == 0 ? Qt::Unchecked : selected == executable ? Qt::Checked : Qt::PartiallyChecked;
}
void SimulationPageState::event(const QString &text)
{
    m_events.prepend(QDateTime::currentDateTime().toString("HH:mm:ss")+"  "+text);
    while(m_events.size()>100) m_events.removeLast();
}
void SimulationPageState::reload()
{
    if (busy() || m_imports->accounts()->locked()) return;
    ++m_generation; if(m_loading) return;
    m_filter.setBay(0);
    m_ready=false; m_model.load({}); m_snapshot={};m_strategyBatches.clear();m_compositePointOptions.clear(); m_details.clear(); m_events.clear(); m_pass=m_fail=0;
    m_progress.clear(); m_roundTotal=0;
    if(!m_imports->hasProject()) { m_message=QStringLiteral("请先打开工程。"); emit changed(); return; }
    m_loading=true; m_readGeneration=m_generation; const auto path=m_imports->projectDirectory();
    m_loader.setFuture(QtConcurrent::run([path]{ return StationRemoteCheckRepository::read(path); })); emit changed();
}
void SimulationPageState::filter(int type, const QString &scope, const QString &search, bool failed)
{
    if (m_imports->accounts()->locked()) return;
    // A running task freezes execution inputs, while display filters remain usable.
    m_filter.filter(running() ? m_filter.pointType() : type,
        running() ? m_filter.scope() : scope, search, failed);
    emit changed();
}
void SimulationPageState::clearResults()
{
    if (busy() || m_loading || m_imports->accounts()->locked()) return;
    m_model.clearDisplayResults();
    m_filter.filter(m_filter.pointType(), m_filter.scope(), m_filter.search(), false);
    m_pass = m_fail = m_roundTotal = 0;
    m_progress = QStringLiteral("就绪 · 显示结果已清空");
    emit changed();
}
void SimulationPageState::setColumnFilter(int column, const QString &text)
{
    if (running() || m_imports->accounts()->locked()) return;
    m_filter.setColumnFilter(column, text);
    emit changed();
}
void SimulationPageState::clearColumnFilters()
{
    if (m_imports->accounts()->locked()) return;
    m_filter.clearColumnFilters();
    emit changed();
}
void SimulationPageState::selectRow(int row, bool selected)
{ if(running() || m_imports->accounts()->locked()) return; m_model.selectRow(m_filter.mapToSource(m_filter.index(row,0)).row(),selected); emit changed(); }
void SimulationPageState::selectVisible(bool selected)
{
    if(busy() || m_imports->accounts()->locked())return;
    for(int row=0;row<m_filter.rowCount();++row) {
        const int source=m_filter.mapToSource(m_filter.index(row,0)).row();
        if(StationRemoteCheckPolicy::hasRcdScdMapping(m_model.row(source)))m_model.selectRow(source,selected);
    }
    emit changed();
}
void SimulationPageState::clearSelection()
{
    if(busy() || m_imports->accounts()->locked())return;
    for(int row=0;row<m_model.rowCount();++row)m_model.selectRow(row,false);
    emit changed();
}
void SimulationPageState::toggleVisible()
{
    if(running() || m_imports->accounts()->locked()) return;
    QVector<int> rows; bool all=true;
    for(int i=0;i<m_filter.rowCount();++i) { const int r=m_filter.mapToSource(m_filter.index(i,0)).row(); if(!StationRemoteCheckPolicy::hasRcdScdMapping(m_model.row(r))) continue; rows.append(r); all &= m_model.selected(r); }
    for(int r: rows) m_model.selectRow(r,!all); emit changed();
}
void SimulationPageState::showDetails(int row)
{
    const auto index=m_filter.mapToSource(m_filter.index(row,0)); if(!index.isValid()) return;
    const auto &r=m_model.row(index.row());
    m_details=QStringLiteral("RCD：%1 · %2\nRCD Reference：%3\nSCD Reference：%4\nIED：%5\n104 IOA：%6\n关联：%7\n最近结果：%8\n原因：%9")
        .arg(r.rcdPointNo).arg(r.rcdPointName,r.rcdReference,r.scdReference,r.iedName).arg(StationRemoteCheckPolicy::protocolIoa(r)).arg(r.mappingStatus,r.checkStatus,r.testReason);
    emit changed();
}
void SimulationPageState::start(const QString &text, int interval)
{
    if(busy() || m_loading || m_imports->busy() || qobject_cast<ReportPageState*>(m_imports->report())->exporting()) return;
    const auto ids = selectedMappingIds();
    const bool needsValue = requiresTestValue();
    bool ok=false; const double value=needsValue ? text.toDouble(&ok) : 0.0;
    if(!m_ready || !supported()) m_message=QStringLiteral("本阶段支持站内远动校核工程，请先打开对应工程。");
    else if(ids.isEmpty()) m_message=QStringLiteral("请勾选至少一个可执行的点位。");
    else if(interval<10 || interval>300000) m_message=QStringLiteral("请填写 10–300000 ms 的间隔。");
    else if(needsValue && (!ok || !std::isfinite(value) || std::abs(value)>1e30)) m_message=QStringLiteral("请填写有效测试值（有限数值，绝对值不超过 1e30）。");
    else if(!m_transport->is104Connected() || !m_transport->is61850ServerRunning() || !m_transport->hasRequiredReportReceivers()) m_message=QStringLiteral("请先连接当前 104 通道、启动 61850，并等待接收方接入。");
    else {
        if (!m_imports->accounts()->authorize(this,"START_STATION_ACCEPTANCE",QStringLiteral("站内远动校核：%1 个点，%2，间隔 %3 ms").arg(ids.size()).arg(needsValue ? QStringLiteral("测试值 %1").arg(text) : QStringLiteral("合/分规则")).arg(interval),[this,text,interval]{start(text,interval);})) return;
        m_snapshot.operatorName=m_imports->accounts()->username();
        m_lock=std::make_unique<QLockFile>(QDir(m_snapshot.directory).filePath(".qmlimport.lock")); m_lock->setStaleLockTime(0);
        if(!m_lock->tryLock(0)) { m_lock.reset(); m_message=QStringLiteral("工程正在导入、校验或保存，请稍后重试。"); emit changed(); return; }
        m_snapshot.parameters.sendIntervalMs=interval;
        auto *network=qobject_cast<NetworkPageState*>(m_imports->network());
        const int channel=network->fields().value("activeChannel").toInt();
        m_snapshot.channelDescription=QStringLiteral("远动机 %1 (%2)").arg(channel+1).arg(network->channels().value(channel).toMap().value("ip").toString());
        auto data = std::make_shared<StationRemoteCheckAsyncData>(std::make_shared<StationRemoteCheckRepository>(m_snapshot));
        m_engine=std::make_unique<StationRemoteCheckEngine>(m_transport,std::move(data),nullptr);
        connect(m_engine.get(), &StationRemoteCheckEngine::pointStarted,this,[this,ids](int i,int total,const QString &name){m_model.setCurrentMapping(ids.value(i-1));m_progress=QStringLiteral("执行中 · %1 / %2 · %3").arg(i).arg(total).arg(name); emit changed(); emit pointStarted(ids.value(i-1));});
        connect(m_engine.get(), &StationRemoteCheckEngine::pointFinished,this,[this](const PtmResult &r){m_model.apply(r); if(r.status=="PASS")++m_pass; else ++m_fail; event(r.name+" · "+r.status+" "+r.reason); emit changed();});
        // Persist the capture completion before releasing the shared project lock.
        m_backend->attachEngine(m_engine.get());
        connect(m_engine.get(), &StationRemoteCheckEngine::finished,this,[this](int,int,int,PtmFinishReason reason){
            m_model.endSession();
            if(!m_backend->executing())m_lock.reset(); m_progress=reason==PtmFinishReason::Completed?QStringLiteral("本轮已完成"):reason==PtmFinishReason::UserStopped?QStringLiteral("已停止 · 保留已完成结果"):QStringLiteral("通道断开 · 任务已中止"); event(m_progress); emit changed();
        });
        m_pass=m_fail=0; m_roundTotal=ids.size(); m_model.beginSession(ids); m_message.clear(); event(QStringLiteral("开始站内远动校核")); m_engine->startSelected(1,ids,value);
    }
    emit changed();
}
void SimulationPageState::pause() { if(running() && !strategyActive()) {m_engine->pause();m_progress=QStringLiteral("已暂停 · 继续后按原规则恢复当前点");emit changed();} }
void SimulationPageState::resume() {if(!m_imports->accounts()->check())return;if(paused()) {m_engine->resume();m_progress=QStringLiteral("执行中");emit changed();} }
void SimulationPageState::stop() {m_imports->accounts()->invalidate(this);if(m_automatic)m_automatic->stop();if(m_sequence && m_sequence->active())m_sequence->stop();else if(m_strategy && m_strategy->active())m_strategy->stop();else if(m_engine && m_engine->isRunning())m_engine->stop();}
void SimulationPageState::stopServices() {
    m_stopServicesWanted=true; stop();
    if(busy() && (!m_automatic || !m_automatic->canStopServicesWhileUnsettled())) return;
    m_stopServicesWanted=false;
    qobject_cast<NetworkPageState*>(m_imports->network())->finishStopServices();
}

QVariantList SimulationPageState::buildCompositeOptions() const
{
    QVariantList rows;
    for(const auto& p:m_snapshot.rows)if(m_snapshot.composites.contains(p.id)) {
        QString error=m_snapshot.composites.value(p.id).value("error").toString();
        if(error.isEmpty())YxCompositePolicy::stages(m_snapshot.composites.value(p.id),&error);
        rows.append(QVariantMap{{"mappingId",p.id},{"label",QStringLiteral("%1 · %2%3%4").arg(p.rcdPointNo).arg(p.rcdPointName,m_snapshot.composites.value(p.id).value("inverted").toBool()?QStringLiteral(" · 输出取反"):QString(),error.isEmpty()?QString():QStringLiteral(" · 不可执行：")+error)}});
    }
    return rows;
}
void SimulationPageState::startComposite(int mappingId,int holdMs,int timeoutMs)
{ if(mappingId>0)startStrategyImpl(holdMs,timeoutMs,false,{}, {},mappingId); }
void SimulationPageState::startStrategy(int holdMs,int timeoutMs,bool resume)
{ startStrategyImpl(holdMs,timeoutMs,resume,{}); }
void SimulationPageState::startAutoReset(int holdMs,int timeoutMs,int delayMs,int toleranceMs,int skewMs,bool resume)
{ startStrategyImpl(holdMs,timeoutMs,resume,{{"delayMs",delayMs},{"toleranceMs",toleranceMs},{"skewMs",skewMs}}); }
void SimulationPageState::resumeStrategyBatch(const QString& runId)
{
    if(runId.isEmpty() || !m_ready || busy() || m_loading)return;
    QString error;const auto saved=YxBatchStore::read(m_snapshot.directory,runId,&error,false);
    if(!error.isEmpty()){m_message=error;emit changed();return;}
    if(!saved.value("sequence").toMap().isEmpty()) {
        const auto settings=saved.value("sequence").toMap();
        startSequence(settings.value("kind").toString(),settings.value("holdMs").toInt(),settings.value("timeoutMs").toInt(),settings.value("offset").toDouble(),settings.value("tolerance").toDouble(),runId);return;
    }
    startStrategyImpl(saved.value("holdMs").toInt(),saved.value("timeoutMs").toInt(),true,saved.value("autoReset").toMap(),runId);
}
void SimulationPageState::startStrategyImpl(int holdMs,int timeoutMs,bool resume,const QVariantMap& autoResetSettings,const QString& batchId,int compositeId)
{
    if(!m_ready || !supported() || m_loading || busy() || m_imports->busy()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting()
        || !channel104Ready() || !serverReady() || !receiverReady()
        || !m_imports->accounts()->canOperate() || m_imports->accounts()->locked()) return;
    auto ids=compositeId>0?QVector<int>{compositeId}:selectedMappingIds();
    QVariantMap previous;
    if(resume) {
        previous=YxBatchStore::read(m_snapshot.directory,batchId,&m_message);
        if(previous.isEmpty() || !m_message.isEmpty()){emit changed();return;}
        if(!batchId.isEmpty()) {ids.clear();for(const auto& v:previous.value("points").toList())ids.append(v.toMap().value("mappingId").toInt());}
    }
    if(ids.isEmpty()){m_message=QStringLiteral("请勾选至少一个普通遥信。");emit changed();return;}
    QVariantList points;
    for(int id:ids) {
        PointMappingRecord point;for(const auto& p:m_snapshot.rows)if(p.id==id){point=p;break;}
        bool isComposite=compositeId==point.id;
        for(const auto& v:previous.value("points").toList())if(v.toMap().value("mappingId").toInt()==point.id && !v.toMap().value("composite").toMap().isEmpty())isComposite=true;
        if(!isComposite && (!m_snapshot.ordinaryYxMappingIds.contains(point.id) || point.rcdPointType!=1 || point.scdPointType!=1 || gatewayNetworkTarget(point.scdReference).isValid())) {
            m_message=QStringLiteral("批次包含不可执行点；仅支持普通遥信，不支持遥控、合成或通信中断信号。");emit changed();return;
        }
        QVariantMap basis{{"mappingId",point.id},{"bayId",point.bayId},{"bayName",point.bayName},{"baySource",point.baySource},{"type",point.rcdPointType},{"ioa",StationRemoteCheckPolicy::protocolIoa(point)},
            {"reference",point.scdReference},{"name",point.rcdPointName},{"ied",point.iedName},{"rcdId",point.rcdPointId},
            {"scdId",point.scdPointId},{"rcdReference",point.rcdReference},{"files",m_snapshot.files}};
        if(m_snapshot.invertedYxMappingIds.contains(point.id)) {
            basis["inverted"]=true;
        }
        if(isComposite) {
            const auto definition=m_snapshot.composites.value(point.id);
            if(point.id<=0 || definition.isEmpty()){m_message=QStringLiteral("原合成点不存在，不能执行。");emit changed();return;}
            basis["composite"]=definition;
            basis["reference"]=definition.value("inputs").toList().value(0).toMap().value("reference");
        }
        basis=QJsonDocument(QJsonObject::fromVariantMap(basis)).object().toVariantMap();
        m_message=YxStrategy::validate(basis,m_transport->acceptanceChannels(),holdMs,timeoutMs);
        if(!m_message.isEmpty()){emit changed();return;}points.append(basis);
    }
    if(!m_imports->accounts()->authorize(this,"START_YX_STRATEGY",QStringLiteral("%1遥信策略批次：%2 点 · %3")
        .arg(resume?QStringLiteral("继续"):QStringLiteral("新建")).arg(ids.size()).arg(!points.first().toMap().value("composite").toMap().isEmpty()?QStringLiteral("合成逻辑"):(autoResetSettings.isEmpty()?QStringLiteral("0→1→0"):QStringLiteral("延时自动复归"))),
        [this,holdMs,timeoutMs,resume,autoResetSettings,batchId,compositeId]{startStrategyImpl(holdMs,timeoutMs,resume,autoResetSettings,batchId,compositeId);})) return;
    m_lock=std::make_unique<QLockFile>(QDir(m_snapshot.directory).filePath(".qmlimport.lock"));m_lock->setStaleLockTime(0);
    if(!m_lock->tryLock(0)){m_lock.reset();m_message=QStringLiteral("工程被其他任务占用。");emit changed();return;}
    // 取得工程锁后重读，防止授权等待期间另一个进程推进了同一批次。
    if(resume) {
        previous=YxBatchStore::read(m_snapshot.directory,batchId,&m_message);
        if(previous.isEmpty() || !m_message.isEmpty()){m_lock.reset();emit changed();return;}
    }
    const auto path=m_snapshot.directory;
    m_preparedSoeSourceKind.clear();m_preparedSoeRunId.clear();
    m_strategy=std::make_unique<YxBatch>(m_transport,[this,path](const QVariantMap& batch,const QVariantMap& point){
        const auto error=YxBatchStore::save(path,batch,point);
        return error.isEmpty()?captureSoeCheckpoint(QStringLiteral("YX_BATCH"),batch):error;
    });
    connect(m_strategy.get(),&YxBatch::changed,this,[this]{m_message=m_strategy->message();m_progress=m_message;emit changed();});
    connect(m_strategy.get(),&YxBatch::pointStarted,this,[this](int id){m_model.setCurrentMapping(id);emit changed();emit pointStarted(id);});
    connect(m_strategy.get(),&YxBatch::pointFinished,this,[this](const QVariantMap& saved){
        const auto basis=saved.value("basis").toMap();PtmResult result;result.mappingId=basis.value("mappingId").toInt();result.name=basis.value("name").toString();
        result.status=saved.value("state")=="PASS"?"PASS":"FAIL";result.sent=YxStrategyStore::strategyName(saved);result.reason=m_strategy->message();
        m_model.apply(result);if(result.status=="PASS")++m_pass;else ++m_fail;event(result.reason);emit changed();
    });
    connect(m_strategy.get(),&YxBatch::finished,this,[this]{
        m_backend->finishSoeCapture(m_strategy->snapshot().value("state")=="COMPLETED",m_strategy->message());
        m_model.endSession();if(!m_backend->executing())m_lock.reset();m_strategyBatches=YxBatchStore::list(m_snapshot.directory);emit changed();
        if(m_stopServicesWanted)stopServices();
    });
    m_pass=m_fail=0;for(const auto& r:previous.value("results").toList())if(r.toMap().value("state")=="PASS")++m_pass;
    m_roundTotal=ids.size();m_model.beginSession(ids);
    for(const auto& v:previous.value("results").toList())if(v.toMap().value("state")=="PASS") {
        PtmResult result;result.mappingId=v.toMap().value("mappingId").toInt();result.status="PASS";
        result.sent=autoResetSettings.isEmpty()?QStringLiteral("0→1→0"):QStringLiteral("延时自动复归");
        result.reason=QStringLiteral("原批次已通过，本次继验保留。");m_model.apply(result);
    }
    if(!m_strategy->start(points,m_transport->acceptanceChannels(),holdMs,timeoutMs,m_imports->accounts()->username(),previous,autoResetSettings)) {
        m_model.endSession();m_lock.reset();m_message=m_strategy->message();
    }
    emit changed();
}
void SimulationPageState::retryStrategySave() {if(m_sequence && m_sequence->active())m_sequence->retrySave();else if(m_strategy && m_strategy->active())m_strategy->retrySave();}
