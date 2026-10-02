#include "simulationpagestate.h"
#include "backendverificationstate.h"
#include "reportpagestate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "qmlpointmatchtransport.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include <QtConcurrentRun>
#include <QDir>
#include <cmath>

SimulationPageState::SimulationPageState(ImportPageState *imports, QObject *parent, PointMatchTransport *transport)
    : QObject(parent ? parent : imports), m_imports(imports), m_transport(transport)
{
    if (!m_transport) {
        m_protocol = new QmlPointMatchTransport(qobject_cast<NetworkPageState*>(imports->network()), this);
        m_transport = m_protocol;
    }
    m_backend=new BackendVerificationState(imports,this);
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
        if (m_protocol) m_protocol->setPoints(m_snapshot.rows);
        // ReportPageState is created after the default simulation state.
        connect(qobject_cast<ReportPageState*>(m_imports->report()), &ReportPageState::changed,
                this, &SimulationPageState::changed, Qt::UniqueConnection);
        emit changed();
    });
}
SimulationPageState::~SimulationPageState() { stop(); m_loader.waitForFinished(); }
QObject *SimulationPageState::backend() const { return m_backend; }
bool SimulationPageState::busy() const { return running() || m_backend->busy(); }
bool SimulationPageState::supported() const { return m_imports->projectMode()==QStringLiteral("站内远动校核"); }
bool SimulationPageState::channel104Ready() const { return m_transport->is104Connected(); }
bool SimulationPageState::serverReady() const { return m_transport->is61850ServerRunning(); }
bool SimulationPageState::receiverReady() const { return m_transport->hasRequiredReportReceivers(); }
QVector<int> SimulationPageState::selectedMappingIds() const
{
    QVector<int> ids;
    for (int i = 0; i < m_filter.rowCount(); ++i) {
        const int row = m_filter.mapToSource(m_filter.index(i,0)).row();
        if (m_model.selected(row) && StationRemoteCheckPolicy::hasRcdScdMapping(m_model.row(row)))
            ids.append(m_model.row(row).id);
    }
    return ids;
}
bool SimulationPageState::requiresTestValue() const
{
    for (int i = 0; i < m_filter.rowCount(); ++i) {
        const int row = m_filter.mapToSource(m_filter.index(i,0)).row();
        const auto &point = m_model.row(row);
        if (m_model.selected(row) && StationRemoteCheckPolicy::hasRcdScdMapping(point)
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
    int selected=0, executable=0;
    for (int i=0;i<m_filter.rowCount();++i) {
        const int row=m_filter.mapToSource(m_filter.index(i,0)).row();
        if (StationRemoteCheckPolicy::hasRcdScdMapping(m_model.row(row))) ++executable;
        if (m_model.selected(row)) ++selected;
    }
    return QStringLiteral("显示 %1 / %2   %3 %4 点   可执行 %5   本轮通过 %6   失败 %7")
        .arg(m_filter.rowCount()).arg(m_model.rowCount())
        .arg(running() ? QStringLiteral("本轮任务") : QStringLiteral("本次将执行"))
        .arg(running() ? m_roundTotal : selected).arg(executable).arg(m_pass).arg(m_fail);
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
    m_ready=false; m_model.load({}); m_snapshot={}; m_details.clear(); m_events.clear(); m_pass=m_fail=0;
    m_progress.clear(); m_roundTotal=0;
    if(!m_imports->hasProject()) { m_message=QStringLiteral("请先打开工程。"); emit changed(); return; }
    m_loading=true; m_readGeneration=m_generation; const auto path=m_imports->projectDirectory();
    m_loader.setFuture(QtConcurrent::run([path]{ return StationRemoteCheckRepository::read(path); })); emit changed();
}
void SimulationPageState::filter(int type, const QString &scope, const QString &search, bool failed)
{ if(running() || m_imports->accounts()->locked()) return; m_filter.filter(type,scope,search,failed); emit changed(); }
void SimulationPageState::setColumnFilter(int column, const QString &text)
{
    if (running() || m_imports->accounts()->locked()) return;
    m_filter.setColumnFilter(column, text);
    emit changed();
}
void SimulationPageState::clearColumnFilters()
{
    if (running() || m_imports->accounts()->locked()) return;
    m_filter.clearColumnFilters();
    emit changed();
}
void SimulationPageState::selectRow(int row, bool selected)
{ if(running() || m_imports->accounts()->locked()) return; m_model.selectRow(m_filter.mapToSource(m_filter.index(row,0)).row(),selected); emit changed(); }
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
    else if(interval<100 || interval>10000) m_message=QStringLiteral("请填写 100–10000 ms 的间隔。");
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
        m_engine=std::make_unique<StationRemoteCheckEngine>(m_transport,std::make_shared<StationRemoteCheckRepository>(m_snapshot),nullptr);
        connect(m_engine.get(), &StationRemoteCheckEngine::pointStarted,this,[this,ids](int i,int total,const QString &name){m_model.setCurrentMapping(ids.value(i-1));m_progress=QStringLiteral("执行中 · %1 / %2 · %3").arg(i).arg(total).arg(name); emit changed();});
        connect(m_engine.get(), &StationRemoteCheckEngine::pointFinished,this,[this](const PtmResult &r){m_model.apply(r); if(r.status=="PASS")++m_pass; else ++m_fail; event(r.name+" · "+r.status+" "+r.reason); emit changed();});
        // Persist the capture completion before releasing the shared project lock.
        m_backend->attachEngine(m_engine.get());
        connect(m_engine.get(), &StationRemoteCheckEngine::finished,this,[this](int,int,int,PtmFinishReason reason){
            m_model.endSession();
            m_lock.reset(); m_progress=reason==PtmFinishReason::Completed?QStringLiteral("本轮已完成"):reason==PtmFinishReason::UserStopped?QStringLiteral("已停止 · 保留已完成结果"):QStringLiteral("通道断开 · 任务已中止"); event(m_progress); emit changed();
        });
        m_pass=m_fail=0; m_roundTotal=ids.size(); m_model.beginSession(ids); m_message.clear(); event(QStringLiteral("开始站内远动校核")); m_engine->startSelected(1,ids,value);
    }
    emit changed();
}
void SimulationPageState::pause() { if(running()) {m_engine->pause();m_progress=QStringLiteral("已暂停 · 继续后按原规则恢复当前点");emit changed();} }
void SimulationPageState::resume() {if(!m_imports->accounts()->check())return;if(paused()) {m_engine->resume();m_progress=QStringLiteral("执行中");emit changed();} }
void SimulationPageState::stop() {m_imports->accounts()->invalidate(this);if(running())m_engine->stop();}
void SimulationPageState::stopServices() {stop(); auto *n=qobject_cast<NetworkPageState*>(m_imports->network());n->disconnect104();n->stopServer();}
