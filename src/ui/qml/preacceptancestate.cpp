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
    m_filter.setSourceModel(&m_model);
    connect(imports, &ImportPageState::projectChanged, this, &PreAcceptanceState::reload);
    connect(imports->accounts(), &AccountState::changed, this, &PreAcceptanceState::changed);
    connect(m_transport, &PointMatchTransport::channelStateChanged, this,
        [this]
        {
            if (!m_transport->is104Connected() && (active() || m_starting))
                requestFinish("INTERRUPTED");
            emit changed();
        });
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
                m_sequence = 0;
                m_latest.clear();
                m_confirmed.clear();
                m_updates.clear();
                m_selected = 0;
                populate(m_run.points);
                m_message = QStringLiteral("预验收已开始，请现场发点并人工确认。");
            }
            for (const auto& c : m_request.confirmations)
            {
                const auto key = PreAcceptancePolicy::key(c.type, c.ioa);
                m_confirmed[key] = c;
                update(key);
            }
            if (!m_request.finishState.isEmpty())
            {
                m_run = { };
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
            m_pendingConfirmations = m_request.confirmations + m_pendingConfirmations;
        }
    }
    if (active())
    {
        PreAcceptanceWrite r;
        r.runId = m_run.id;
        r.events = m_pendingEvents;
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
        && !m_imports->accounts()->locked() && m_transport->is104Connected() && !network->busy()
        && network->preview().isEmpty() && !qobject_cast<ReportPageState*>(m_imports->report())->exporting();
}
bool PreAcceptanceState::canConfirm() const
{
    return active() && !m_stopping && !m_persistenceFailed && m_points.contains(m_selected)
        && m_pendingConfirmations.isEmpty() && m_request.confirmations.isEmpty()
        && m_imports->accounts()->canOperate() && !m_imports->accounts()->locked();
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
void PreAcceptanceState::reload()
{
    if (executing())
        return;
    ++m_generation;
    m_ready = false;
    m_basis = { };
    m_latest.clear();
    m_confirmed.clear();
    m_updates.clear();
    m_pendingEvents.clear();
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
void PreAcceptanceState::populate(const QVector<MasterPointRecord>& points)
{
    m_points.clear();
    QVector<PointMatchTableRow> rows;
    for (const auto& p : points)
    {
        const auto k = PreAcceptancePolicy::key(p.pointType, p.ioa);
        m_points[k] = p;
        PointMatchTableRow r;
        r.key = QString::number(k);
        r.type = p.pointType;
        r.status = "PENDING";
        r.cells = { pointTypeName(p.pointType), QString::number(p.ioa), p.name, QString(),
            QStringLiteral("待接收"), QString(), QString(), QStringLiteral("未测"), QString(), QString(),
            QString() };
        rows.append(r);
    }
    m_model.load({ "类型", "IOA", "主站点名", "104接收/命令值", "品质/回执", "协议时标", "接收次数",
                     "人工结论", "现场说明", "确认人", "确认时间" },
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
    m_model.apply(row);
}
void PreAcceptanceState::receive(PreAcceptanceEvent e)
{
    if (!active() || m_stopping || m_persistenceFailed || e.ioa == 0 || e.ioa > 0xffffff)
        return;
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
    ++m_updates[key];
    m_pendingEvents.append(e);
    update(key);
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
    e.value = value;
    e.success = success;
    e.note = description;
    receive(e);
}
void PreAcceptanceState::start()
{
    if (!canStart())
        return;
    auto* monitor = qobject_cast<MasterStationMonitor*>(m_imports->masterMonitor());
    auto* commands = qobject_cast<MasterStationCommandState*>(monitor->commands());
    if (commands->busy() || commands->prepared() || commands->awaitingConfirmation())
    {
        m_message = QStringLiteral("请先完成或撤销已有遥控/遥调，再开始预验收。");
        emit changed();
        return;
    }
    if (!m_imports->accounts()->authorize(this, "START_MASTER_PREACCEPTANCE",
            QStringLiteral("开始厂站侧模拟主站人工预验收"), [this] { start(); }))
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
    m_starting = true;
    m_stopping = false;
    m_persistenceFailed = false;
    m_finishState.clear();
    m_request = { };
    m_request.begin = true;
    auto* network = qobject_cast<NetworkPageState*>(m_imports->network());
    m_request.run.channel = network->fields().value("activeChannel").toInt();
    const auto channel = network->channels().value(m_request.run.channel).toMap();
    m_request.run.endpoint = channel.value("ip").toString() + ":"
        + network->fields().value("port104").toString() + "/" + network->fields().value("asdu").toString();
    m_request.run.validationSummary
        = qobject_cast<ValidationPageState*>(m_imports->validation())->acceptanceSummary();
    m_request.run.startedAt = QDateTime::currentDateTimeUtc();
    m_request.run.operatorName = m_imports->accounts()->identity().username;
    if (m_request.run.operatorName.isEmpty())
        m_request.run.operatorName = QStringLiteral("本地操作员");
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
    c.operatorName = m_run.operatorName;
    c.acceptedAt = QDateTime::currentDateTimeUtc();
    const auto error = PreAcceptancePolicy::validateConfirmation(m_run, { m_latest.value(m_selected) }, c);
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
    if (m_pendingEvents.isEmpty() && m_pendingConfirmations.isEmpty() && m_finishState.isEmpty())
        return;
    m_request = { };
    m_request.runId = m_run.id;
    m_request.events = std::move(m_pendingEvents);
    m_pendingEvents.clear();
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
    m_filter.filter(type, text, issues);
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
