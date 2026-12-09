#include "preacceptancestate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "reportpagestate.h"
#include "validationpagestate.h"
#include "masterstationmonitor.h"
#include "masterstationcommandstate.h"
#include "qmlpointmatchtransport.h"
#include "pointmatch/masterstationsimulation/core/preacceptancepolicy.h"
#include "projectdata/pointtypes.h"
#include <QDir>
#include <QtConcurrentRun>
namespace
{
QStringList offlineChannels(const QVariantList& channels)
{
    QStringList offline;
    for (const auto& value : channels) {
        const auto channel = value.toMap();
        if (channel.value("connected").toBool()) continue;
        const auto endpoint = channel.value("endpoint").toString().section('/', 0, 0);
        auto label = QStringLiteral("通道 %1").arg(channel.value("channel").toInt() + 1);
        if (!endpoint.isEmpty() && endpoint != QStringLiteral("当前通道"))
            label += QStringLiteral("（%1）").arg(endpoint);
        offline.append(label);
    }
    return offline;
}
QString stateName(const QString& s)
{
    if (s == "PASS")
        return QStringLiteral("人工确认通过");
    if (s == "FAIL")
        return QStringLiteral("人工确认失败");
    return QStringLiteral("未测");
}
}
PreAcceptanceState::PreAcceptanceState(ImportPageState* imports, PointMatchTransport* transport)
    : QObject(imports)
    , m_imports(imports)
    , m_transport(transport
              ? transport
              : new QmlPointMatchTransport(qobject_cast<NetworkPageState*>(imports->network()), this))
    , m_model(this)
    , m_filter(this)
{
    m_model.setStatusPresentation(PointMatchTableModel::StatusPresentation::ManualConfirmation, 11, 12);
    m_filter.setSourceModel(&m_model);
    connect(&m_model, &PointMatchTableModel::bayOptionsChanged, this, &PreAcceptanceState::bayOptionsChanged);
    m_filter.setSearchColumns({2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
    m_comparisonTimer.setSingleShot(true);
    connect(&m_comparisonTimer, &QTimer::timeout, this, &PreAcceptanceState::checkComparisons);
    connect(imports, &ImportPageState::projectChanged, this, &PreAcceptanceState::reload);
    connect(imports->accounts(), &AccountState::changed, this, &PreAcceptanceState::changed);
    connect(m_transport, &PointMatchTransport::channelStateChanged, this,
        [this]
        {
            if (!channelsReady() && (active() || m_starting)) {
                const auto offline = offlineChannels(m_transport->acceptanceChannels());
                const auto cause = offline.isEmpty() ? QStringLiteral("参与验收的 104 通道与本轮记录不一致")
                    : QStringLiteral("参与验收通道断线：%1").arg(offline.join(QStringLiteral("、")));
                m_alert = cause + QStringLiteral("，本轮已中断；已保存记录可在报告查看，重连后可选择原批次继验。");
                requestFinish("INTERRUPTED");
            }
            emit changed();
        });
    if (!m_transport->hasChannelSamples()) {
    connect(m_transport, &PointMatchTransport::yxReceived, this,
        [this](quint32 ioa, bool value, quint8 quality, const QDateTime& time)
        {
            PreAcceptanceEvent e;
            e.type = 1;
            e.ioa = ioa;
            e.value = value ? QStringLiteral("1") : QStringLiteral("0");
            e.quality = quality;
            e.protocolTime = time;
            receive(e);
        });
    connect(m_transport, &PointMatchTransport::ycReceived, this,
        [this](quint32 ioa, float value, quint8 quality, const QDateTime& time)
        {
            PreAcceptanceEvent e;
            e.type = 2;
            e.ioa = ioa;
            e.value = QString::number(value, 'g', 9);
            e.quality = quality;
            e.protocolTime = time;
            receive(e);
        });
    }
    connect(m_transport, &PointMatchTransport::channelYxReceived, this,
        [this](int channel, quint32 ioa, bool value, quint8 quality, const QDateTime& time) {
            PreAcceptanceEvent e; e.channel=channel; e.type=1; e.ioa=ioa;
            e.value=value ? "1" : "0"; e.quality=quality; e.protocolTime=time; receive(e);
        });
    connect(m_transport, &PointMatchTransport::channelYcReceived, this,
        [this](int channel, quint32 ioa, float value, quint8 quality, const QDateTime& time) {
            PreAcceptanceEvent e; e.channel=channel; e.type=2; e.ioa=ioa;
            e.value=QString::number(value, 'g', 9); e.quality=quality; e.protocolTime=time; receive(e);
        });
    connect(m_transport, &PointMatchTransport::soeSampleReceived, this, [this](const PointMatchSoeSample &sample) {
        if(!active() || m_stopping || m_persistenceFailed || !m_soeCapturing || sample.cause!=3
            || !sample.receivedTime.isValid() || !m_points.contains(PreAcceptancePolicy::key(PointType::YX,sample.ioa)))return;
        bool included=false;for(const auto &channel:PreAcceptancePolicy::channels(m_run))
            included|=channel.toMap().value("channel").toInt()==sample.channel;
        if(!included)return;
        MasterStationYxEvent event{sample.ioa,sample.value,sample.quality,sample.sourceTime,sample.receivedTime};
        event.channel=sample.channel;event.typeId=sample.typeId;event.cause=sample.cause;
        event.hasFullTimestamp=sample.hasFullTimestamp;event.captureStartedAt=m_soeCaptureStartedAt;
        m_pendingSoeEvents.append(event);
        if(m_pendingSoeEvents.size()>4096){m_message=QStringLiteral("SOE 记录积压，停止预验收。");requestFinish("INTERRUPTED");}
        else flush();
    });
    connect(&m_reader, &QFutureWatcher<PreAcceptanceSnapshot>::finished, this,
        [this]
        {
            m_loading = false;
            if (m_generation != m_readGeneration)
            {
                reload();
                return;
            }
            m_basis = m_reader.result();
            m_ready = m_basis.error.isEmpty();
            m_message = m_basis.error;
            if (m_ready)
                populate(m_basis.points);
            emit changed();
        });
    connect(&m_writer, &QFutureWatcher<PreAcceptanceCompletion>::finished, this,
        [this]
        {
            m_writing = false;
            const auto out = m_writer.result();
            if (!out.error.isEmpty())
            {
                m_pendingEvents = m_request.events + m_pendingEvents;
                m_pendingSoeEvents = m_request.soeEvents + m_pendingSoeEvents;
                m_pendingConfirmations = m_request.confirmations + m_pendingConfirmations;
                if (!m_request.finishState.isEmpty())
                    m_finishState = m_request.finishState;
                m_message = out.error;
                m_persistenceFailed = true;
                m_stopping = true;
                if (m_starting)
                {
                    m_starting = false;
                    m_stopping = false;
                    m_lock.reset();
                }
                emit changed();
                return;
            }
            if (m_starting)
            {
                m_starting = false;
                m_run = out.run;
                m_run.id = out.runId;
                m_soeCapturing=out.soeCapture;m_soeCaptureStartedAt=QDateTime::currentDateTimeUtc();
                m_sequence = out.lastSequence;
                m_latest.clear();
                m_channelLatest.clear();
                m_deadlines.clear();
                m_comparisonTimer.stop();
                m_confirmed.clear();
                for (const auto& c : out.confirmations)
                    m_confirmed[PreAcceptancePolicy::key(c.type, c.ioa)] = c;
                m_updates.clear();
                m_selected = 0;
                populate(m_run.points);
                for (auto key : m_confirmed.keys()) update(key);
                if (!channelsReady()) {
                    m_stopping = true; m_finishState = "INTERRUPTED";
                    const auto offline = offlineChannels(m_transport->acceptanceChannels());
                    m_message = offline.isEmpty() ? QStringLiteral("创建预验收期间 104 通道配置发生变化，本轮已中断。")
                        : QStringLiteral("创建预验收期间 104 通道断开：%1，本轮已中断。").arg(offline.join(QStringLiteral("、")));
                } else m_message = m_request.resume ? QStringLiteral("已恢复原批次；已有结论保留，请重新同步发点后继续确认。")
                                             : QStringLiteral("预验收已开始，请现场发点并人工确认。");
            }
            for (const auto& c : m_request.confirmations)
            {
                const auto key = PreAcceptancePolicy::key(c.type, c.ioa);
                m_confirmed[key] = c;
                update(key);
            }
            if (!m_request.finishState.isEmpty())
            {
                for (int i = m_basis.resumableRuns.size() - 1; i >= 0; --i)
                    if (m_basis.resumableRuns[i].id == out.runId) m_basis.resumableRuns.removeAt(i);
                if (out.run.state != "COMPLETED") m_basis.resumableRuns.prepend(out.run);
                for(int i=m_basis.soeRuns.size()-1;i>=0;--i)if(m_basis.soeRuns[i].id==out.runId)m_basis.soeRuns.removeAt(i);
                m_basis.soeRuns.prepend(out.run);
                m_run = { };
                m_soeCapturing=false;
                m_stopping = false;
                m_persistenceFailed = false;
                m_finishState.clear();
                m_lock.reset();
                m_message = QStringLiteral("预验收批次已结束，记录已保存。");
            }
            if (m_stopServices && !executing())
            {
                m_stopServices = false;
                qobject_cast<NetworkPageState*>(m_imports->network())->finishStopServices();
            }
            m_request = { };
            flush();
            emit changed();
        });
}
PreAcceptanceState::~PreAcceptanceState()
{
    disconnect(m_transport, nullptr, this, nullptr);
    m_reader.waitForFinished();
    m_writer.waitForFinished();
    if (m_writer.future().resultCount() > 0)
    {
        const auto out = m_writer.result();
        if (m_starting && out.error.isEmpty())
            m_run = out.run;
        if (m_writing && !out.error.isEmpty())
        {
            m_pendingEvents = m_request.events + m_pendingEvents;
            m_pendingSoeEvents = m_request.soeEvents + m_pendingSoeEvents;
            m_pendingConfirmations = m_request.confirmations + m_pendingConfirmations;
        }
    }
    if (active())
    {
        PreAcceptanceWrite r;
        r.runId = m_run.id;
        r.run.operatorName = m_operatorName;
        r.events = m_pendingEvents;
        r.soeEvents = m_pendingSoeEvents;
        r.confirmations = m_pendingConfirmations;
        r.finishState = "INTERRUPTED";
        PreAcceptanceRepository::write(m_imports->projectDirectory(), r);
    }
}
bool PreAcceptanceState::canStart() const
{
    auto* network = qobject_cast<NetworkPageState*>(m_imports->network());
    return m_imports->projectModeId() == "master_station_simulation" && m_ready && !busy()
        && !m_imports->busy() && !m_imports->pointMatchBusy() && m_imports->accounts()->canOperate()
        && !m_imports->accounts()->locked() && m_transport->is104Connected() && channelsReady() && !network->busy()
        && network->preview().isEmpty() && !qobject_cast<ReportPageState*>(m_imports->report())->exporting();
}
QString PreAcceptanceState::startHint() const
{
    if (m_imports->projectModeId() != "master_station_simulation")
        return QStringLiteral("请先打开有效的主站模拟工程。");
    if (m_loading) return QStringLiteral("正在加载主站点表…");
    if (!m_ready) return QStringLiteral("请先导入有效的主站点表。");
    if (!m_imports->accounts()->canOperate() || m_imports->accounts()->locked())
        return QStringLiteral("当前账号没有操作权限或已锁定。");
    if (busy() || m_imports->busy() || m_imports->pointMatchBusy()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting())
        return QStringLiteral("请先结束当前任务并完成记录保存。");
    const auto* network = qobject_cast<NetworkPageState*>(m_imports->network());
    if (network->busy() || !network->preview().isEmpty()) return QStringLiteral("请先完成当前通道操作或网络方案确认。");
    const auto channels = m_transport->acceptanceChannels();
    if (channels.isEmpty())
        return QStringLiteral("通信未就绪：未配置启用的 104 通道。请在“通道建立”页面完成配置。");
    if (!m_transport->is104Connected() || !channelsReady()) {
        const auto offline = offlineChannels(channels);
        const auto summary = offline.size() == channels.size()
            ? QStringLiteral("104 通道未连接") : QStringLiteral("104 通道未全部连接");
        return QStringLiteral("通信未就绪：%1。请在“通道建立”页面检查%2。").arg(summary,
            offline.isEmpty() ? QStringLiteral("当前 104 通道") : offline.join(QStringLiteral("、")));
    }
    return QStringLiteral("全部启用通道在线后开始，共同冻结主站点表与验收依据；接收和命令回执不自动判为通过。");
}
bool PreAcceptanceState::canConfirm() const
{
    return active() && !m_stopping && !m_persistenceFailed && m_points.contains(m_selected)
        && m_pendingConfirmations.isEmpty() && m_request.confirmations.isEmpty()
        && m_imports->accounts()->canOperate() && !m_imports->accounts()->locked();
}
bool PreAcceptanceState::canClearDisplay() const
{
    return m_ready && !busy() && !m_starting && !m_persistenceFailed
        && m_imports->accounts()->canOperate() && !m_imports->accounts()->locked()
        && m_pendingEvents.isEmpty() && m_pendingConfirmations.isEmpty()
        && m_request.events.isEmpty() && m_request.confirmations.isEmpty()
        && m_finishState.isEmpty();
}
QString PreAcceptanceState::counts() const
{
    int pass = 0, fail = 0;
    for (const auto& c : m_confirmed)
    {
        pass += c.status == "PASS";
        fail += c.status == "FAIL";
    }
    int unknown = 0;
    for (auto k : m_latest.keys())
        unknown += !m_points.contains(k);
    return QStringLiteral("主站点 %1 · 人工通过 %2 · 失败 %3 · 未测 %4 · 未知点 %5 · 本轮事件 %6")
        .arg(m_points.size())
        .arg(pass)
        .arg(fail)
        .arg(m_points.size() - pass - fail)
        .arg(unknown)
        .arg(m_sequence);
}
QVariantMap PreAcceptanceState::selection() const
{
    const auto p = m_points.value(m_selected);
    return { { "name", p.name }, { "type", p.pointType }, { "ioa", p.ioa },
        { "known", m_points.contains(m_selected) } };
}
int PreAcceptanceState::exceptionCount() const
{
    int count = 0;
    for (const auto& row : m_model.rows())
        if ((!m_filterType || row.type == m_filterType) && PointMatchTableFilter::isException(row))
            ++count;
    return count;
}
void PreAcceptanceState::reload()
{
    if (executing())
        return;
    ++m_generation;
    m_ready = false;
    m_basis = { };
    m_filter.setBay(0);
    m_latest.clear();
    m_channelLatest.clear();
    m_deadlines.clear();
    m_comparisonTimer.stop();
    m_alert.clear();
    m_confirmed.clear();
    m_updates.clear();
    m_pendingEvents.clear();
    m_pendingSoeEvents.clear();
    m_pendingConfirmations.clear();
    m_sequence = 0;
    m_selected = 0;
    populate({ });
    if (m_loading)
        return;
    if (m_imports->projectModeId() != "master_station_simulation")
    {
        emit changed();
        return;
    }
    m_loading = true;
    m_readGeneration = m_generation;
    const auto path = m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path] { return PreAcceptanceRepository::read(path); }));
    emit changed();
}
void PreAcceptanceState::clearDisplay()
{
    if (!canClearDisplay())
        return;
    m_latest.clear();
    m_channelLatest.clear();
    m_deadlines.clear();
    m_comparisonTimer.stop();
    m_alert.clear();
    m_alertPoint = 0;
    m_confirmed.clear();
    m_updates.clear();
    m_sequence = 0;
    m_selected = 0;
    populate(m_basis.points);
    m_failuresOnly = false;
    m_filter.filter(m_filterType, m_search, false);
    m_message = QStringLiteral("已清空本地显示；已保存批次、验收证据和报告保留。");
    emit changed();
}
void PreAcceptanceState::populate(const QVector<MasterPointRecord>& points)
{
    m_points.clear();
    QVector<PointMatchTableRow> rows;
    for (const auto& p : points)
    {
        const auto k = PreAcceptancePolicy::key(p.pointType, p.ioa);
        m_points[k] = p;
        PointMatchTableRow r;
        r.bayId = p.bayId; r.bayName = p.bayName;
        r.key = QString::number(k);
        r.type = p.pointType;
        r.status = "PENDING";
        r.availability = "WAITING";
        r.availabilityReason = p.pointType <= 2
            ? QStringLiteral("待接收本轮各通道有效样本，暂不能确认通过。")
            : QStringLiteral("待取得本轮成功执行回执，暂不能确认通过。");
        r.cells = { pointTypeName(p.pointType), QString::number(p.ioa), p.name, QString(),
            QStringLiteral("待接收"), QString(), QString(), QStringLiteral("未测"), QString(), QString(),
            QString(), QStringLiteral("待接收"), QString() };
        rows.append(r);
    }
    m_model.load({ "类型", "IOA", "主站点名", "104接收/命令值", "品质/回执", "协议时标", "接收次数",
                     "人工结论", "现场说明", "确认人", "确认时间", "校核状态", "各通道样本" },
        std::move(rows));
}
void PreAcceptanceState::update(quint64 key)
{
    auto row = m_model.row(QString::number(key));
    if (row.key.isEmpty())
    {
        row.key = QString::number(key);
        row.type = int(key >> 32);
        row.cells = QStringList { pointTypeName(row.type), QString::number(quint32(key)),
            QStringLiteral("未知点上送"), QString(), QString(), QString(), QString(),
            QStringLiteral("不在验收点表"), QString(), QString(), QString() };
    }
    const auto e = m_latest.value(key);
    if (e.sequence)
    {
        row.cells[3] = e.value;
        row.cells[4] = e.kind == "COMMAND"
            ? (e.success ? QStringLiteral("执行回执成功") : QStringLiteral("执行失败"))
            : QStringLiteral("0x%1").arg(e.quality, 2, 16, QLatin1Char('0'));
        row.cells[5] = e.protocolTime.isValid() ? e.protocolTime.toString(Qt::ISODateWithMs)
                                                : QStringLiteral("无协议时标");
        row.cells[6] = QString::number(m_updates.value(key));
    }
    const auto c = m_confirmed.value(key);
    row.status = c.status.isEmpty() ? (!m_points.contains(key) ? "UNEXPECTED" : "PENDING") : c.status;
    if (!c.status.isEmpty())
    {
        row.cells[7] = stateName(c.status);
        row.cells[8] = c.note;
        row.cells[9] = c.operatorName;
        row.cells[10] = c.acceptedAt.toString(Qt::ISODateWithMs);
    }
    const auto comparison = PreAcceptancePolicy::compare(m_run, samples(key), row.type, quint32(key), e.sequence);
    while (row.cells.size() < 13) row.cells.append(QString());
    row.cells[11] = e.sequence ? (comparison.consistent ? QStringLiteral("一致（仍需人工确认）") : comparison.issue) : QStringLiteral("待接收");
    row.cells[12] = PreAcceptancePolicy::describe(m_run, comparison);
    row.availability = "READY";
    row.availabilityReason.clear();
    if (!m_points.contains(key)) {
        row.availability = "BLOCKED";
        row.availabilityReason = QStringLiteral("不在工程主站点表，不能归入预验收。");
    } else if (!e.sequence || !comparison.consistent) {
        row.availability = "WAITING";
        row.availabilityReason = e.sequence ? comparison.issue + QStringLiteral("；暂不能确认通过。")
            : QStringLiteral("缺少本轮有效样本或成功执行回执，暂不能确认通过。");
    }
    if (active() && e.sequence && !comparison.consistent) row.status = "FAIL";
    m_model.apply(row);
}
void PreAcceptanceState::receive(PreAcceptanceEvent e)
{
    if (!active() || m_stopping || m_persistenceFailed || e.ioa == 0 || e.ioa > 0xffffff)
        return;
    bool included = false;
    for (const auto& v : PreAcceptancePolicy::channels(m_run))
        included |= v.toMap().value("channel").toInt() == e.channel;
    if (!included) return;
    e.sequence = ++m_sequence;
    e.receivedAt = QDateTime::currentDateTimeUtc();
    const auto key = PreAcceptancePolicy::key(e.type, e.ioa);
    if (!m_points.contains(key))
        e.note = QStringLiteral("未知 IOA 或类型不匹配");
    else if (e.kind == "RECEIVE" && e.quality)
        e.note = QStringLiteral("104 品质异常");
    else if (e.kind == "RECEIVE" && !e.protocolTime.isValid())
        e.note = QStringLiteral("无协议时标");
    m_latest[key] = e;
    m_channelLatest[key][e.channel] = e;
    ++m_updates[key];
    m_pendingEvents.append(e);
    update(key);
    if (e.type <= 2) {
        const auto comparison = PreAcceptancePolicy::compare(m_run, samples(key), e.type, e.ioa, e.sequence);
        if (comparison.consistent) {
            m_deadlines.remove(key);
            if (m_alertPoint == key) { m_alert.clear(); m_alertPoint=0; }
        } else if (!m_deadlines.contains(key)) {
            m_deadlines[key] = e.receivedAt.addMSecs(m_run.comparisonWindowMs);
            if (!m_comparisonTimer.isActive()) m_comparisonTimer.start(m_run.comparisonWindowMs);
        }
    }
    if (m_pendingEvents.size() > 4096 || m_latest.size() > 20000)
    {
        m_message = QStringLiteral("接收记录积压，停止预验收。");
        requestFinish("INTERRUPTED");
    }
    flush();
    emit changed();
}
void PreAcceptanceState::commandObserved(
    int type, quint32 ioa, const QString& value, bool success, const QString& description)
{
    PreAcceptanceEvent e;
    e.type = type;
    e.ioa = ioa;
    e.kind = "COMMAND";
    e.channel = m_run.channel;
    e.value = value;
    e.success = success;
    e.note = description;
    receive(e);
}
QVariantList PreAcceptanceState::resumableRuns() const
{
    QVariantList result;
    for (const auto& r : m_basis.resumableRuns)
        result.append(QVariantMap{{"id", r.id}, {"label", QStringLiteral("批次 %1 · %2 · %3")
            .arg(r.id).arg(r.startedAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"), r.state)}});
    return result;
}
QVariantList PreAcceptanceState::soeRuns() const
{
    QVariantList result;
    for(const auto &run:m_basis.soeRuns)result.append(QVariantMap{{"id",run.id},{"label",QStringLiteral("批次 %1 · %2 · %3")
        .arg(run.id).arg(run.startedAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"),run.state)}});
    return result;
}
void PreAcceptanceState::start() { startRun(0); }
void PreAcceptanceState::resume(int runId)
{
    if (runId <= 0) return;
    startRun(runId);
}
void PreAcceptanceState::startRun(int runId)
{
    if (!canStart()) {
        m_message = startHint();
        emit changed();
        return;
    }
    auto* monitor = qobject_cast<MasterStationMonitor*>(m_imports->masterMonitor());
    auto* commands = qobject_cast<MasterStationCommandState*>(monitor->commands());
    if (commands->busy() || commands->prepared() || commands->awaitingConfirmation())
    {
        m_message = QStringLiteral("请先完成或撤销已有遥控/遥调，再开始预验收。");
        emit changed();
        return;
    }
    if (!m_imports->accounts()->authorize(this, "START_MASTER_PREACCEPTANCE",
            QStringLiteral("开始或继续厂站侧模拟主站人工预验收"), [this, runId] { startRun(runId); }))
        return;
    m_lock = std::make_unique<QLockFile>(QDir(m_imports->projectDirectory()).filePath(".qmlimport.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0))
    {
        m_lock.reset();
        m_message = QStringLiteral("工程正在执行其他任务。");
        emit changed();
        return;
    }
    if (runId > 0) {
        bool found = false;
        for (const auto& r : m_basis.resumableRuns) found |= r.id == runId;
        if (!found) {
            m_lock.reset(); m_message = QStringLiteral("未找到可继验批次，请刷新基准。"); emit changed(); return;
        }
    }
    m_starting = true;
    m_stopping = false;
    m_persistenceFailed = false;
    m_finishState.clear();
    m_request = { };
    m_request.begin = runId == 0;
    m_request.resume = runId > 0;
    m_request.runId = runId;
    auto* network = qobject_cast<NetworkPageState*>(m_imports->network());
    m_request.run.channel = network->fields().value("activeChannel").toInt();
    const auto channel = network->channels().value(m_request.run.channel).toMap();
    m_request.run.endpoint = channel.value("ip").toString() + ":"
        + network->fields().value("port104").toString() + "/" + network->fields().value("asdu").toString();
    m_request.run.channels = m_transport->acceptanceChannels();
    for (auto& v : m_request.run.channels) { auto c=v.toMap(); c.remove("connected"); v=c; }
    m_request.run.comparisonWindowMs = m_windowMs;
    m_request.run.ycTolerancePct = m_ycTolerance;
    m_alert.clear();
    m_request.run.validationSummary
        = qobject_cast<ValidationPageState*>(m_imports->validation())->acceptanceSummary();
    m_request.run.startedAt = QDateTime::currentDateTimeUtc();
    m_request.run.operatorName = m_imports->accounts()->identity().username;
    if (m_request.run.operatorName.isEmpty())
        m_request.run.operatorName = QStringLiteral("本地操作员");
    m_operatorName = m_request.run.operatorName;
    m_writing = true;
    const auto path = m_imports->projectDirectory();
    const auto r = m_request;
    m_writer.setFuture(QtConcurrent::run([path, r] { return PreAcceptanceRepository::write(path, r); }));
    emit changed();
}
void PreAcceptanceState::confirm(const QString& status, const QString& note)
{
    if (!canConfirm() || !m_imports->accounts()->check())
        return;
    PreAcceptanceConfirmation c;
    c.type = int(m_selected >> 32);
    c.ioa = quint32(m_selected);
    c.sampleSequence = m_latest.value(m_selected).sequence;
    c.status = status;
    c.note = note.trimmed();
    c.operatorName = m_operatorName;
    c.acceptedAt = QDateTime::currentDateTimeUtc();
    const auto error = PreAcceptancePolicy::validateConfirmation(m_run, samples(m_selected), c);
    if (!error.isEmpty())
    {
        m_message = error;
        emit changed();
        return;
    }
    m_pendingConfirmations.append(c);
    flush();
    emit changed();
}
void PreAcceptanceState::flush()
{
    if (m_writing || !active() || m_persistenceFailed)
        return;
    if (m_pendingEvents.isEmpty() && m_pendingSoeEvents.isEmpty() && m_pendingConfirmations.isEmpty() && m_finishState.isEmpty())
        return;
    m_request = { };
    m_request.runId = m_run.id;
    m_request.run.operatorName = m_operatorName;
    m_request.events = std::move(m_pendingEvents);
    m_pendingEvents.clear();
    m_request.soeEvents = std::move(m_pendingSoeEvents);
    m_pendingSoeEvents.clear();
    m_request.confirmations = std::move(m_pendingConfirmations);
    m_pendingConfirmations.clear();
    m_request.finishState = m_finishState;
    m_finishState.clear();
    m_writing = true;
    const auto path = m_imports->projectDirectory();
    const auto r = m_request;
    m_writer.setFuture(QtConcurrent::run([path, r] { return PreAcceptanceRepository::write(path, r); }));
    emit changed();
}
void PreAcceptanceState::requestFinish(const QString& state)
{
    m_imports->accounts()->invalidate(this);
    m_stopping = true;
    m_comparisonTimer.stop();
    m_deadlines.clear();
    m_finishState = state;
    flush();
    emit changed();
}
void PreAcceptanceState::finish()
{
    if (!active() || m_persistenceFailed)
        return;
    auto* monitor = qobject_cast<MasterStationMonitor*>(m_imports->masterMonitor());
    auto* commands = qobject_cast<MasterStationCommandState*>(monitor->commands());
    if (commands->busy() || commands->prepared() || commands->awaitingConfirmation())
    {
        m_message = QStringLiteral("请先完成或撤销本轮遥控/遥调，再结束预验收。");
        emit changed();
        return;
    }
    auto confirmed = m_confirmed;
    for (const auto& c : m_request.confirmations)
        confirmed[PreAcceptancePolicy::key(c.type, c.ioa)] = c;
    for (const auto& c : m_pendingConfirmations)
        confirmed[PreAcceptancePolicy::key(c.type, c.ioa)] = c;
    int untested = 0;
    for (auto k : m_points.keys())
        untested += !confirmed.contains(k) || confirmed.value(k).status == "UNTESTED";
    requestFinish(untested ? "INCOMPLETE" : "COMPLETED");
}
void PreAcceptanceState::retrySave()
{
    if (!active() || m_writing || !m_persistenceFailed)
        return;
    m_persistenceFailed = false;
    if (m_finishState.isEmpty())
        m_finishState = "INTERRUPTED";
    flush();
}
void PreAcceptanceState::stopServices()
{
    m_stopServices = true;
    if (active() || m_starting)
        requestFinish("INTERRUPTED");
    else
    {
        m_stopServices = false;
        qobject_cast<NetworkPageState*>(m_imports->network())->finishStopServices();
    }
}
void PreAcceptanceState::filter(int type, const QString& text, bool issues)
{
    const bool changedFilter = m_filterType != type || m_failuresOnly != issues;
    m_filterType = type;
    m_failuresOnly = issues;
    m_search = text;
    m_filter.filter(type, text, issues);
    if (changedFilter)
        emit changed();
}
void PreAcceptanceState::setBayFilter(int id)
{
    if(m_imports->accounts()->locked())return;
    bool valid=false;for(const auto &option:bayOptions())valid|=option.toMap().value("id").toInt()==id;
    if(!valid)return;m_filter.setBay(id);m_selected=0;emit changed();
}
void PreAcceptanceState::select(int row)
{
    bool ok = false;
    const auto key = m_filter.keyAt(row).toULongLong(&ok);
    if (ok)
    {
        m_selected = key;
        emit changed();
    }
}

bool PreAcceptanceState::channelsReady() const
{
    const auto live = m_transport->acceptanceChannels();
    if (live.isEmpty()) return false;
    for (const auto& v : live) if (!v.toMap().value("connected").toBool()) return false;
    const auto required = active() ? m_run.channels : m_starting ? m_request.run.channels : QVariantList{};
    for (const auto& v : required) {
        bool found=false;
        for (const auto& l : live)
            found |= l.toMap().value("channel") == v.toMap().value("channel")
                && l.toMap().value("endpoint") == v.toMap().value("endpoint");
        if (!found) return false;
    }
    return true;
}
QVector<PreAcceptanceEvent> PreAcceptanceState::samples(quint64 key) const
{
    QVector<PreAcceptanceEvent> result;
    for (const auto& e : m_channelLatest.value(key)) result.append(e);
    return result;
}
QString PreAcceptanceState::channelSummary() const
{
    QStringList names;
    const auto channels = active() ? m_run.channels : m_transport->acceptanceChannels();
    for (const auto& v : channels) {
        const auto c=v.toMap();
        names << QStringLiteral("通道 %1 [%2]%3").arg(c.value("channel").toInt()+1)
            .arg(c.value("endpoint").toString(), !active() && !c.value("connected").toBool() ? QStringLiteral(" 未连接") : QString());
    }
    return QStringLiteral("参与验收：%1").arg(names.join(QStringLiteral("；")));
}
void PreAcceptanceState::configureComparison(int windowMs, double tolerancePct)
{
    if (busy() || m_imports->accounts()->locked() || !m_imports->accounts()->canOperate()) return;
    PreAcceptanceRun r; r.endpoint="配置"; r.comparisonWindowMs=windowMs; r.ycTolerancePct=tolerancePct;
    m_message=PreAcceptancePolicy::validateRun(r);
    if (m_message.isEmpty()) { m_windowMs=windowMs; m_ycTolerance=tolerancePct; }
    emit changed();
}
void PreAcceptanceState::checkComparisons()
{
    if (!active() || m_stopping) return;
    const auto now=QDateTime::currentDateTimeUtc();
    int next=m_run.comparisonWindowMs;
    for (auto it=m_deadlines.begin(); it!=m_deadlines.end();) {
        const auto remaining=now.msecsTo(it.value());
        if (remaining>0) { next=qMin(next,int(remaining)); ++it; continue; }
        const auto key=it.key();
        const auto c=PreAcceptancePolicy::compare(m_run,samples(key),int(key>>32),quint32(key),m_latest.value(key).sequence);
        if (!c.consistent) { m_alertPoint=key; m_alert=QStringLiteral("%1 · IOA %2：%3").arg(pointTypeName(int(key>>32))).arg(quint32(key)).arg(c.issue); }
        update(key);
        it=m_deadlines.erase(it);
    }
    if (!m_deadlines.isEmpty()) m_comparisonTimer.start(qMax(1,next));
    emit changed();
}
