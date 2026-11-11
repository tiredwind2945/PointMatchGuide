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
    m_deadlineTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_dispatchTimer, &QTimer::timeout, this, &StationAutoYx::advance);
    connect(&m_deadlineTimer, &QTimer::timeout, this, &StationAutoYx::checkDeadline);
    connect(transport, &PointMatchTransport::soeSampleReceived, this, &StationAutoYx::receive);
    connect(transport, &PointMatchTransport::updateFinished, this,
        [this](quint64 request, PointMatchTransport::UpdateResult result) {
            if (!m_active || !request || request != m_request) return;
            m_request = 0;
            if (m_stopping) {
                record(m_current, stageName(), result == PointMatchTransport::UpdateResult::Updated ? "SKIP" : "FAIL",
                    m_stopReason + QStringLiteral("；在途更新已取得实际终态。"), m_seen.size(), m_startedAt);
                m_current = -1; complete(false); return;
            }
            m_updateAccepted = result == PointMatchTransport::UpdateResult::Updated;
            if (!m_updateAccepted) settleWrite("FAIL", QStringLiteral("61850 更新未成功，本阶段不重发。"));
            else if (m_phase == Phase::Initializing || m_seen == m_channels)
                settleWrite(m_error.isEmpty() ? "PASS" : "FAIL", m_error);
        });
    connect(transport, &PointMatchTransport::interrogationYxReceived, this,
        [this](int channel, quint64 request, quint32 ioa, bool value, quint8 quality, const QDateTime &time) {
            if (!m_active || m_stopping || !request || m_interrogations.value(channel) != request
                || m_giDone.contains(channel) || !m_byIoa.contains(ioa)) return;
            const int index = m_byIoa.value(ioa);
            auto &values = m_giValues[channel];
            values[index] = values.value(index, true) && !value && quality == 0;
            PointMatchSoeSample sample;
            sample.channel = channel; sample.ioa = ioa; sample.value = value; sample.quality = quality;
            sample.sourceTime = time; sample.receivedTime = QDateTime::currentDateTimeUtc();
            sample.cause = 20; sample.typeId = 1; sample.hasFullTimestamp = time.isValid();
            emit sampleCaptured(sample, stageName());
        });
    connect(transport, &PointMatchTransport::interrogationFinished, this,
        [this](int channel, quint64 request, bool success, const QString &) {
            if (!m_active || m_stopping || !request || m_interrogations.value(channel) != request
                || m_giDone.contains(channel)) return;
            m_giDone.insert(channel);
            if (success) m_giSuccessful.insert(channel);
            if (m_giDone == m_channels) settleInterrogation();
        });
    connect(transport, &PointMatchTransport::channelStateChanged, this, [this] {
        if (!m_active) return;
        if (!channelsReady())
            interrupt(QStringLiteral("参与通道或 61850 服务断开。"));
    });
}

bool StationAutoYx::channelsReady() const
{
    if (!m_transport->is61850ServerRunning() || !m_transport->hasRequiredReportReceivers()) return false;
    QSet<int> online;
    for (const auto &value : m_transport->acceptanceChannels()) {
        const auto channel = value.toMap();
        if (channel.value("connected").toBool()) online.insert(channel.value("channel").toInt());
    }
    return std::all_of(m_channels.cbegin(), m_channels.cend(), [&](int c) { return online.contains(c); });
}

QVector<StationAutoYxPoint> StationAutoYx::prepare(const QVector<PointMappingRecord> &rows, PointMatchTransport *transport,
                                                const QHash<int, int> &childMembers)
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
        StationAutoYxPoint point; point.mapping = m; point.childMemberId = childMembers.value(m.masterPointId);
        const bool child = point.childMemberId > 0 && m.rcdComposite;
        bool current = false;
        if (m.masterPointName.trimmed().isEmpty()) point.error = QStringLiteral("主站点名为空。");
        else if (m.masterIoa <= 0 || m.masterIoa > 0xffffff || addresses.value(m.masterIoa) != 1)
            point.error = QStringLiteral("主站遥信 IOA 无效或重复。");
        else if (!child && !StationRemoteCheckPolicy::hasRcdScdMapping(m))
            point.error = m.testReason.isEmpty() ? QStringLiteral("缺少唯一的主站—RCD—SCD 遥信关联。") : m.testReason;
        else if (child && (m.rcdPointId <= 0 || m.scdPointId <= 0 || m.scdPointType != PointType::YX
                          || m.scdReference.isEmpty() || !m.testReason.isEmpty()))
            point.error = m.testReason.isEmpty() ? QStringLiteral("所选子信号没有唯一布尔 SCD 关联。") : m.testReason;
        else if (!child && (m.rcdComposite || m.rcdNegative < 0 || m.rcdNegative > 1))
            point.error = QStringLiteral("此点没有可直接变位的唯一布尔输入或极性无效。");
        else if (m.masterIoa != StationRemoteCheckPolicy::protocolIoa(m))
            point.error = QStringLiteral("主站 IOA 与关联 RCD 点号不一致。");
        else if (references.value(m.scdReference) != 1)
            point.error = QStringLiteral("多个主站点关联同一模拟输入，不能分别发送一次变位。");
        else if (transport && (!transport->is61850PointReady(m.scdReference, PointType::YX)
                              || !transport->readYXValue(m.scdReference, current)))
            point.error = QStringLiteral("目标 IED 未接入或无法读取当前遥信值。");
        // Child routing follows the master-station mode: write the selected leaf directly.
        point.input = !child && m.rcdNegative == 1;
        point.expected = false;
        point.initialOutput = current != point.input;
        points.append(point);
    }
    std::sort(points.begin(), points.end(), [](const auto &a, const auto &b) {
        return a.mapping.masterPointNo == b.mapping.masterPointNo
            ? a.mapping.masterPointId < b.mapping.masterPointId : a.mapping.masterPointNo < b.mapping.masterPointNo;
    });
    return points;
}

bool StationAutoYx::start(const QVector<StationAutoYxPoint> &points, const QVector<int> &channels, int interval, int timeout,
                          int interrogationTimeout)
{
    if (m_active || points.isEmpty() || points.size() > 10000 || channels.isEmpty()
        || interval < 10 || interval > 300000 || timeout < 1 || timeout > 600000
        || interrogationTimeout < 1 || interrogationTimeout > 600000) return false;
    QSet<int> ids; QHash<quint32, int> byIoa;
    for (int i = 0; i < points.size(); ++i) {
        const auto &point = points[i];
        if (point.mapping.masterPointId <= 0 || ids.contains(point.mapping.masterPointId)) return false;
        ids.insert(point.mapping.masterPointId);
        if (point.error.isEmpty()) {
            const int ioa = point.mapping.masterIoa;
            if (ioa <= 0 || ioa > 0xffffff || byIoa.contains(quint32(ioa))) return false;
            byIoa.insert(quint32(ioa), i);
        }
    }
    const QSet<int> participating(channels.cbegin(), channels.cend());
    if (participating.size() != channels.size()) return false;
    for (int channel : participating) if (channel < 0 || channel > 3) return false;
    m_points = points; m_channels = participating; m_byIoa = byIoa;
    if (!channelsReady()) return false;
    m_interval = interval; m_timeout = timeout; m_interrogationTimeout = interrogationTimeout;
    m_initialized.clear(); m_stages.clear(); m_stageTimes.clear(); m_seen.clear();
    m_interrogations.clear(); m_request = 0; m_current = -1; m_nextInit = m_nextPoint = 0;
    m_processed = 0;
    m_active = true; m_paused = m_stopping = m_finishing = m_pauseRequested = false;
    m_atBoundary = true; m_stopReason.clear(); m_phase = Phase::Initializing;
    m_dispatchTimer.start(0); emit changed(); return true;
}

QString StationAutoYx::stageName() const
{
    switch (m_phase) {
    case Phase::Initializing: return "INIT";
    case Phase::Baseline: return "BASELINE";
    case Phase::Action: return "ACTION";
    case Phase::Reset: return "RESET";
    case Phase::Final: return "FINAL";
    }
    return {};
}
QString StationAutoYx::phase() const
{
    if (m_paused) return QStringLiteral("已暂停 · 分位边界，继续不重发已完成阶段");
    if (finishing()) return QStringLiteral("正在结束本轮 · 完成本点合分及终态校核");
    if (pausing()) return QStringLiteral("正在暂停 · 完成本点合分后停止后续派发");
    switch (m_phase) {
    case Phase::Initializing: return QStringLiteral("正在将全部可执行遥信输出置分");
    case Phase::Baseline: return QStringLiteral("正在总召确认全点分位基线");
    case Phase::Action: return QStringLiteral("逐点校核 · 置合并等待各通道反馈");
    case Phase::Reset: return QStringLiteral("逐点校核 · 置分并等待各通道反馈");
    case Phase::Final: return QStringLiteral("正在总召校核全点最终分位");
    }
    return {};
}
StationAutoYxProgress StationAutoYx::progress() const
{
    StationAutoYxProgress progress;
    progress.stage = stageName();
    progress.total = m_byIoa.size();
    progress.initialized = m_initialized.size();
    progress.processed = m_processed;
    const int current = m_current >= 0 ? m_current : m_phase == Phase::Reset ? m_nextPoint : -1;
    if (current >= 0 && current < m_points.size()) {
        progress.currentPointId = m_points[current].mapping.masterPointId;
        progress.currentPointNo = m_points[current].mapping.masterPointNo;
        progress.currentPointName = m_points[current].mapping.masterPointName;
    }
    return progress;
}
void StationAutoYx::schedule(int delayMs)
{
    if (!m_active || m_stopping) return;
    if (m_atBoundary && m_pauseRequested && !m_finishing) {
        m_paused = true; emit changed(); return;
    }
    m_dispatchTimer.start(qMax(0, delayMs)); emit changed();
}
void StationAutoYx::advance()
{
    if (!m_active || m_paused || m_stopping || m_request || !m_interrogations.isEmpty()) return;
    if (!channelsReady()) { interrupt(QStringLiteral("派发前参与通道或 61850 服务未就绪。")); return; }
    if (m_phase == Phase::Initializing) {
        if (m_finishing) { skipRemaining(); complete(true); return; }
        while (m_nextInit < m_points.size() && !m_points[m_nextInit].error.isEmpty()) {
            record(m_nextInit, "INIT", "SKIP", m_points[m_nextInit].error); ++m_nextInit;
        }
        if (m_nextInit == m_points.size()) {
            if (m_initialized.isEmpty()) { interrupt(QStringLiteral("没有可执行的遥信点。")); return; }
            const int delay=m_stageElapsed.isValid()?int(qMax(qint64(0),qint64(m_interval)-m_stageElapsed.elapsed())):0;
            if(delay>0){schedule(delay);return;}
            beginInterrogation(Phase::Baseline); return;
        }
        write(m_nextInit, false); return;
    }
    if (m_phase == Phase::Reset) { write(m_nextPoint, false); return; }
    if (m_phase == Phase::Action) {
        if (m_finishing) { skipRemaining(); beginInterrogation(Phase::Final); return; }
        while (m_nextPoint < m_points.size() && !m_initialized.contains(m_nextPoint)) {
            record(m_nextPoint, "CYCLE", "SKIP", m_points[m_nextPoint].error); ++m_nextPoint;
        }
        if (m_nextPoint == m_points.size()) { beginInterrogation(Phase::Final); return; }
        write(m_nextPoint, true);
    }
}
void StationAutoYx::write(int index, bool output)
{
    const auto &point = m_points[index];
    if (!m_transport->is61850PointReady(point.mapping.scdReference, PointType::YX)) {
        interrupt(QStringLiteral("目标 IED 或遥信引用未就绪。")); return;
    }
    m_current = index; m_atBoundary = false; m_updateAccepted = false;
    m_seen.clear(); m_earlierSourceTimes.clear(); m_error.clear(); m_startedAt = QDateTime::currentDateTimeUtc(); m_stageElapsed.start();
    m_stages[index] = stageName(); m_stageTimes[index] = m_startedAt;
    const bool input = output != point.input;
    m_deadlineTimer.start(m_timeout);
    m_request = m_transport->requestUpdate(point.mapping.scdReference, PointType::YX, input, m_startedAt);
    if (!m_request) { settleWrite("FAIL", QStringLiteral("61850 更新请求被拒绝。")); return; }
    emit stageStarted(point.mapping.masterPointId, stageName());
    emit dispatched(point.mapping.masterPointId, input, output, stageName()); emit changed();
}
void StationAutoYx::receive(const PointMatchSoeSample &sample)
{
    if (!m_active || m_stopping || sample.cause != 3 || !m_channels.contains(sample.channel)
        || !m_byIoa.contains(sample.ioa) || !sample.receivedTime.isValid()) return;
    const int index = m_byIoa.value(sample.ioa);
    if (!m_stageTimes.contains(index) || sample.receivedTime < m_stageTimes.value(index)) return;
    // Retain late evidence, but never let an earlier stage satisfy this stage.
    const bool late = sample.sourceTime.isValid() && sample.sourceTime < m_stageTimes.value(index);
    emit sampleCaptured(sample, late ? QStringLiteral("LATE") : m_stages.value(index));
    // Source clock offset and delayed buffered events cannot be distinguished here.
    // Keep waiting for fresh evidence, but do not report a received matching state as missing.
    if (late && index == m_current && (m_phase == Phase::Action || m_phase == Phase::Reset)
        && sample.quality == 0 && sample.value == (m_phase == Phase::Action))
        m_earlierSourceTimes[sample.channel] = sample.sourceTime;
    if (late || index != m_current || (m_phase != Phase::Action && m_phase != Phase::Reset)
        || m_seen.contains(sample.channel)) return;
    m_seen.insert(sample.channel);
    const bool expected = m_phase == Phase::Action;
    if (sample.quality != 0 || sample.value != expected)
        m_error += QStringLiteral("通道 %1 状态或品质不符；").arg(sample.channel + 1);
    if (m_updateAccepted && m_seen == m_channels) settleWrite(m_error.isEmpty() ? "PASS" : "FAIL", m_error);
}
void StationAutoYx::record(int index, const QString &stage, const QString &status, const QString &reason,
                           int received, const QDateTime &startedAt)
{
    if (index < 0 || index >= m_points.size()) return;
    emit resultReady({m_points[index].mapping.masterPointId, status,
        stage == "ACTION" ? QStringLiteral("合") : stage == "CYCLE" ? QString() : QStringLiteral("分"),
        stage == "INIT" ? QStringLiteral("61850 更新") : QStringLiteral("%1/%2 通道").arg(received).arg(m_channels.size()), reason, stage,
        startedAt, QDateTime::currentDateTimeUtc()});
}
void StationAutoYx::settleWrite(const QString &status, const QString &reason)
{
    m_deadlineTimer.stop();
    const int index = m_current; m_current = -1;
    // A settled reset finishes processing a point, regardless of its verdict.
    // Skipped points on early termination do not advance execution progress.
    if (m_phase == Phase::Reset) ++m_processed;
    record(index, stageName(), status, reason, m_seen.size(), m_startedAt);
    if ((m_phase == Phase::Initializing || m_phase == Phase::Reset) && status == "FAIL" && !m_updateAccepted) {
        interrupt(QStringLiteral("初始化或复归更新失败，停止本轮。")); return;
    }
    const int delay = int(qMax(qint64(0), qint64(m_interval) - m_stageElapsed.elapsed()));
    if (m_phase == Phase::Initializing) {
        m_initialized.insert(index); ++m_nextInit; m_atBoundary = true;
        if(m_finishing){skipRemaining();complete(true);return;}
        // Initialization writes run consecutively; allow the last update to settle before GI.
        schedule(m_nextInit == m_points.size() ? delay : 0);
    } else if (m_phase == Phase::Action) {
        m_phase = Phase::Reset; schedule(delay);
    } else {
        ++m_nextPoint; m_phase = Phase::Action; m_atBoundary = true; schedule(delay);
    }
}
void StationAutoYx::beginInterrogation(Phase phase)
{
    m_phase = phase; m_current = -1; m_atBoundary = false;
    m_giValues.clear(); m_giDone.clear(); m_giSuccessful.clear();
    m_startedAt = QDateTime::currentDateTimeUtc(); m_deadlineTimer.start(m_interrogationTimeout);
    for (int index : m_initialized) emit stageStarted(m_points[index].mapping.masterPointId, stageName());
    for (int channel : m_channels) {
        const auto request = m_transport->requestInterrogation(channel);
        if (!request) { settleInterrogation(); return; }
        m_interrogations[channel] = request;
    }
    emit changed();
}
void StationAutoYx::releaseInterrogations()
{
    const auto requests = m_interrogations; m_interrogations.clear();
    for (auto it = requests.cbegin(); it != requests.cend(); ++it)
        m_transport->releaseInterrogation(it.key(), it.value());
}
void StationAutoYx::settleInterrogation(bool timedOut)
{
    m_deadlineTimer.stop(); bool allPassed = true;
    for (int index : m_initialized) {
        int good = 0; QStringList issues;
        for (int channel : m_channels) {
            good += m_giSuccessful.contains(channel) && m_giValues.value(channel).value(index, false);
            if (!m_giSuccessful.contains(channel)) issues.append(QStringLiteral("通道 %1 总召未成功结束").arg(channel+1));
            else if (!m_giValues.value(channel).contains(index)) issues.append(QStringLiteral("通道 %1 总召缺点").arg(channel+1));
            else if (!m_giValues.value(channel).value(index)) issues.append(QStringLiteral("通道 %1 分位状态或品质不符").arg(channel+1));
        }
        const bool passed = good == m_channels.size(); allPassed &= passed;
        record(index, stageName(), passed ? "PASS" : timedOut ? "TIMEOUT" : "FAIL",
            issues.join(QStringLiteral("；")), good, m_startedAt);
    }
    releaseInterrogations();
    if (!allPassed) { interrupt(QStringLiteral("全点分位基线或最终态校核失败。")); return; }
    if (m_phase == Phase::Final) { complete(true); return; }
    m_phase = Phase::Action; m_atBoundary = true; schedule(0);
}
void StationAutoYx::checkDeadline()
{
    if (!m_active || m_stopping) return;
    if (m_request) { interrupt(QStringLiteral("61850 更新回执超时，等待实际终态。")); return; }
    if (!m_interrogations.isEmpty()) { settleInterrogation(true); return; }
    if (m_current >= 0) {
        QStringList missing, timestampIssues;
        for (int channel : m_channels) {
            if (m_seen.contains(channel)) continue;
            if (m_earlierSourceTimes.contains(channel))
                timestampIssues.append(QStringLiteral("通道 %1 已收到状态相符的变位，但源时标早于本阶段派发 %2 ms，无法确认阶段归属，请检查校时或迟到缓存。")
                    .arg(channel + 1).arg(m_earlierSourceTimes.value(channel).msecsTo(m_startedAt)));
            else missing.append(QString::number(channel + 1));
        }
        const auto missingReason = missing.isEmpty() ? QString()
            : QStringLiteral("通道 %1 未在期限内回传本阶段变位。").arg(missing.join(QStringLiteral("、")));
        settleWrite(timestampIssues.isEmpty() ? "TIMEOUT" : "FAIL",
            m_error + timestampIssues.join(QStringLiteral("；")) + missingReason);
    }
}
void StationAutoYx::skipRemaining()
{
    for (int i = m_nextPoint; i < m_points.size(); ++i)
        record(i, "CYCLE", "SKIP", m_points[i].error.isEmpty()
            ? QStringLiteral("本轮结束或中断，未完成此点合分校核。") : m_points[i].error);
    m_nextPoint = m_points.size();
}
void StationAutoYx::complete(bool completed)
{
    if (!m_active || m_request) return;
    m_dispatchTimer.stop(); m_deadlineTimer.stop(); releaseInterrogations();
    if (!completed) skipRemaining();
    m_active = m_paused = m_pauseRequested = false;
    emit finished(completed, completed ? QStringLiteral("本轮输出 0→1→0 校核已收尾，请导入后台日志。")
                                      : m_stopReason);
    emit changed();
}
void StationAutoYx::interrupt(const QString &reason)
{
    if (!m_active || m_stopping) return;
    m_stopping = true; m_stopReason = reason;
    m_dispatchTimer.stop(); m_deadlineTimer.stop(); releaseInterrogations();
    if (m_request) m_transport->cancelUpdate(m_request);
    else {
        if (m_current >= 0) record(m_current, stageName(), "SKIP", reason, m_seen.size(), m_startedAt);
        m_current = -1; complete(false);
    }
    emit changed();
}
void StationAutoYx::pause()
{
    if (!m_active || m_stopping || m_finishing) return;
    m_pauseRequested = true;
    if (m_atBoundary && !m_request && m_interrogations.isEmpty()) { m_dispatchTimer.stop(); m_paused = true; }
    emit changed();
}
void StationAutoYx::resume()
{
    if (!m_active || m_stopping || m_finishing) return;
    m_pauseRequested = false;
    if (m_paused) {
        m_paused = false;
        const int delay=m_stageElapsed.isValid()?int(qMax(qint64(0),qint64(m_interval)-m_stageElapsed.elapsed())):0;
        schedule(delay);
    }
    emit changed();
}
void StationAutoYx::finishSending()
{
    if (!m_active || m_stopping || m_finishing) return;
    m_finishing = true; m_pauseRequested = m_paused = false;
    if (!m_request && m_interrogations.isEmpty() && m_current < 0
        && (m_phase==Phase::Initializing || !m_dispatchTimer.isActive())) {
        const int delay=m_phase==Phase::Initializing || !m_stageElapsed.isValid()?0
            :int(qMax(qint64(0),qint64(m_interval)-m_stageElapsed.elapsed()));
        schedule(delay);
    }
    emit changed();
}
void StationAutoYx::stop(const QString &reason)
{
    interrupt(reason.isEmpty() ? QStringLiteral("操作员中断，保留实际模拟值。") : reason);
}
void StationAutoYx::prepareForTeardown()
{
    stop();
    if (m_request) {
        m_request = 0;
        record(m_current, stageName(), "UNKNOWN", QStringLiteral("退出时协议请求未取得终态，发送结果未知。"), m_seen.size(), m_startedAt);
        m_current = -1; complete(false);
    }
}
