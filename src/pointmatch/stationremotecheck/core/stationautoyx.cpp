#include "stationautoyx.h"
#include "stationremotecheckpolicy.h"
#include <algorithm>

StationAutoYx::StationAutoYx(PointMatchTransport *transport, QObject *parent)
    : QObject(parent), m_transport(transport)
{
    qRegisterMetaType<StationAutoYxResult>();
    m_dispatchTimer.setSingleShot(true);
    m_dispatchTimer.setTimerType(Qt::PreciseTimer);
    m_deadlineTimer.setSingleShot(true);
    connect(&m_dispatchTimer, &QTimer::timeout, this, &StationAutoYx::dispatch);
    connect(&m_deadlineTimer, &QTimer::timeout, this, &StationAutoYx::checkDeadlines);
    connect(transport, &PointMatchTransport::soeSampleReceived, this, &StationAutoYx::receive);
    connect(transport, &PointMatchTransport::updateFinished, this,
        [this](quint64 request, PointMatchTransport::UpdateResult result) {
            if (!m_requests.contains(request)) return;
            const int id = m_requests.take(request);
            if (m_pending.contains(id)) {
                m_pending[id].updateAccepted = result == PointMatchTransport::UpdateResult::Updated;
                if (result != PointMatchTransport::UpdateResult::Updated)
                    settle(id, "FAIL", QStringLiteral("61850 更新未成功；本轮不重发此点。"));
                else if (m_stopping) settle(id, "SKIP", QStringLiteral("已停止，保留实际写入值。"));
                else if (m_pending[id].received == m_channels)
                    settle(id, m_pending[id].error.isEmpty() ? "PASS" : "FAIL", m_pending[id].error);
            }
            if (m_active && !m_paused && !m_stopping && !m_dispatchTimer.isActive())
                m_dispatchTimer.start(m_interval);
            finishIfReady();
        });
    connect(transport, &PointMatchTransport::channelStateChanged, this, [this] {
        if (!m_active) return;
        QSet<int> online;
        for (const auto &v : m_transport->acceptanceChannels()) {
            const auto c = v.toMap();
            if (c.value("connected").toBool()) online.insert(c.value("channel").toInt());
        }
        if (!m_transport->is61850ServerRunning() || !m_transport->hasRequiredReportReceivers()
            || !std::all_of(m_channels.cbegin(), m_channels.cend(), [&](int c) { return online.contains(c); }))
            interrupt(QStringLiteral("参与通道或 61850 服务断开。"));
    });
}

QVector<StationAutoYxPoint> StationAutoYx::prepare(const QVector<PointMappingRecord> &rows, PointMatchTransport *transport)
{
    QVector<StationAutoYxPoint> points;
    QHash<int, int> addresses;
    QHash<QString, int> references;
    for (const auto &m : rows) {
        if (m.masterPointType != PointType::YX) continue;
        ++addresses[m.masterIoa];
        if (!m.scdReference.isEmpty()) ++references[m.scdReference];
    }
    for (const auto &m : rows) {
        if (m.masterPointType != PointType::YX) continue;
        StationAutoYxPoint point; point.mapping = m;
        bool current = false;
        if (m.masterPointName.trimmed().isEmpty()) point.error = QStringLiteral("主站点名为空。");
        else if (m.masterIoa <= 0 || m.masterIoa > 0xffffff || addresses.value(m.masterIoa) != 1)
            point.error = QStringLiteral("主站遥信 IOA 无效或重复。");
        else if (!StationRemoteCheckPolicy::hasRcdScdMapping(m))
            point.error = m.testReason.isEmpty() ? QStringLiteral("缺少唯一的主站—RCD—SCD 遥信关联。") : m.testReason;
        else if (m.rcdComposite || m.rcdNegative < 0 || m.rcdNegative > 1)
            point.error = QStringLiteral("此点没有可直接变位的唯一布尔输入或极性无效。");
        else if (m.masterIoa != StationRemoteCheckPolicy::protocolIoa(m))
            point.error = QStringLiteral("主站 IOA 与关联 RCD 点号不一致。");
        else if (references.value(m.scdReference) != 1)
            point.error = QStringLiteral("多个主站点关联同一模拟输入，不能分别发送一次变位。");
        else if (!transport->is61850PointReady(m.scdReference, PointType::YX)
                 || !transport->readYXValue(m.scdReference, current))
            point.error = QStringLiteral("目标 IED 未接入或无法读取当前遥信值。");
        point.input = !current;
        point.expected = point.input != (m.rcdNegative == 1);
        points.append(point);
    }
    std::sort(points.begin(), points.end(), [](const auto &a, const auto &b) {
        return a.mapping.masterPointNo == b.mapping.masterPointNo
            ? a.mapping.masterPointId < b.mapping.masterPointId : a.mapping.masterPointNo < b.mapping.masterPointNo;
    });
    return points;
}

bool StationAutoYx::start(const QVector<StationAutoYxPoint> &points, const QVector<int> &channels, int interval, int timeout)
{
    if (m_active || points.isEmpty() || points.size() > 10000 || channels.isEmpty()
        || interval < 10 || interval > 300000 || timeout < 1 || timeout > 600000) return false;
    QSet<int> ids;
    for (const auto &point : points) {
        if (point.mapping.masterPointId <= 0 || ids.contains(point.mapping.masterPointId)) return false;
        ids.insert(point.mapping.masterPointId);
    }
    m_channels = QSet<int>(channels.cbegin(), channels.cend());
    if (m_channels.size() != channels.size()) return false;
    for (int channel : m_channels) if (channel < 0 || channel > 3) return false;
    m_points = points; m_next = 0; m_interval = interval; m_timeout = timeout;
    m_pending.clear(); m_requests.clear(); m_byIoa.clear();
    m_active = true; m_paused = m_stopping = false; m_elapsed.start();
    m_dispatchTimer.start(0); emit changed(); return true;
}

void StationAutoYx::dispatch()
{
    if (!m_active || m_paused || m_stopping || !m_requests.isEmpty()) return;
    while (m_next < m_points.size()) {
        const auto point = m_points[m_next++];
        const int id = point.mapping.masterPointId;
        if (!point.error.isEmpty()) {
            emit resultReady({id, "SKIP", {}, {}, point.error}); continue;
        }
        bool current=false;
        if(!m_transport->is61850PointReady(point.mapping.scdReference,PointType::YX)
            || !m_transport->readYXValue(point.mapping.scdReference,current) || current==point.input){
            emit resultReady({id,"SKIP",{},{},QStringLiteral("目标信号未就绪或当前值已改变；未发送，须重新开始任务。")});continue;
        }
        Pending pending; pending.point = point; pending.sentAt = QDateTime::currentDateTimeUtc();
        pending.deadline = m_elapsed.elapsed() + m_timeout;
        m_pending.insert(id, pending); m_byIoa.insert(quint32(point.mapping.masterIoa), id);
        const auto request = m_transport->requestUpdate(point.mapping.scdReference, PointType::YX, point.input, pending.sentAt);
        if (!request) settle(id, "FAIL", QStringLiteral("61850 更新请求被拒绝；本轮不重发此点。"));
        else { m_requests.insert(request, id); emit dispatched(id, point.input, point.expected); }
        m_dispatchTimer.start(m_interval); checkDeadlines(); return;
    }
    finishIfReady();
}

void StationAutoYx::receive(const PointMatchSoeSample &sample)
{
    if (!m_active || m_stopping || sample.cause != 3 || !m_channels.contains(sample.channel)) return;
    const int id = m_byIoa.value(sample.ioa);
    if (!m_pending.contains(id)) return;
    auto &pending = m_pending[id];
    if (!sample.receivedTime.isValid() || sample.receivedTime < pending.sentAt) return;
    if (sample.sourceTime.isValid() && sample.sourceTime < pending.sentAt.addMSecs(-1000)) return;
    // The first post-dispatch event from each channel is the observed transition.
    if (pending.received.contains(sample.channel)) return;
    pending.received.insert(sample.channel);
    if (sample.quality != 0 || sample.value != pending.point.expected)
        pending.error += QStringLiteral("通道 %1 状态或品质不符；").arg(sample.channel + 1);
    if (pending.updateAccepted && pending.received == m_channels)
        settle(id, pending.error.isEmpty() ? "PASS" : "FAIL", pending.error);
    checkDeadlines();
}

void StationAutoYx::settle(int id, const QString &status, const QString &reason)
{
    if (!m_pending.contains(id)) return;
    const auto pending = m_pending.take(id);
    m_byIoa.remove(quint32(pending.point.mapping.masterIoa));
    emit resultReady({id, status, pending.point.expected ? QStringLiteral("合") : QStringLiteral("分"),
        QStringLiteral("%1/%2 通道").arg(pending.received.size()).arg(m_channels.size()), reason});
    finishIfReady();
}

void StationAutoYx::checkDeadlines()
{
    if (!m_active) return;
    m_deadlineTimer.stop();
    const auto ids = m_pending.keys();
    for (int id : ids) if (m_pending.contains(id) && m_pending[id].deadline <= m_elapsed.elapsed()) {
        // A protocol update still in flight must settle before the owner can release its lock.
        if (m_requests.values().contains(id)) { interrupt(QStringLiteral("61850 更新回执超时，等待请求收尾。")); return; }
        settle(id, "TIMEOUT", QStringLiteral("未在超时内收到全部参与通道的本点变位。"));
    }
    qint64 nearest = 600001;
    for (const auto &p : m_pending) nearest = qMin(nearest, p.deadline - m_elapsed.elapsed());
    if (m_active && !m_pending.isEmpty()) m_deadlineTimer.start(int(qMax(qint64(1), nearest)));
    finishIfReady();
}

void StationAutoYx::finishIfReady()
{
    if (!m_active || !m_requests.isEmpty() || !m_pending.isEmpty() || (!m_stopping && m_next < m_points.size())) return;
    m_active = false; m_paused = false; m_dispatchTimer.stop(); m_deadlineTimer.stop();
    emit finished(!m_stopping, m_stopping ? QStringLiteral("任务已中断，已写入信号保持实际值。") : QStringLiteral("自动发送与 104 接收检查已结束，请导入本轮后台日志。"));
    emit changed();
}
void StationAutoYx::interrupt(const QString &reason)
{
    if (!m_active || m_stopping) return;
    m_stopping = true; m_dispatchTimer.stop(); m_deadlineTimer.stop();
    const auto ids = m_pending.keys();
    for (int id : ids) if (!m_requests.values().contains(id)) settle(id, "SKIP", reason);
    const auto requests = m_requests.keys();
    for (auto request : requests) m_transport->cancelUpdate(request);
    finishIfReady(); emit changed();
}
void StationAutoYx::pause() { if (m_active && !m_stopping) { m_paused = true; m_dispatchTimer.stop(); emit changed(); } }
void StationAutoYx::resume() { if (m_active && m_paused && !m_stopping) { m_paused = false; m_dispatchTimer.start(m_interval); emit changed(); } }
void StationAutoYx::stop() { interrupt(QStringLiteral("操作员停止自动发送。")); }
void StationAutoYx::prepareForTeardown()
{
    stop();
    const auto ids = m_pending.keys(); m_requests.clear();
    for (int id : ids) settle(id, "UNKNOWN", QStringLiteral("退出时协议请求未取得终态，发送结果未知。"));
    finishIfReady();
}
