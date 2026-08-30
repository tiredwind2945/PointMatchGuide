#include "sequenceforwardingengine.h"

#include <algorithm>
#include "pointmatchtransport.h"
#include "sequenceforwardingpolicy.h"

SequenceForwardingEngine::SequenceForwardingEngine(PointMatchTransport *transport,
                                                   QObject *parent)
    : QObject(parent)
    , m_transport(transport)
{
    m_intervalTimer.setSingleShot(true);
    connect(&m_intervalTimer, &QTimer::timeout, this, &SequenceForwardingEngine::startNext);
    m_attemptTimer.setSingleShot(true);
    connect(&m_attemptTimer, &QTimer::timeout, this,
            &SequenceForwardingEngine::executeCurrentAttempt);
    if (m_transport) {
        connect(m_transport, &PointMatchTransport::channelStateChanged,
                this, &SequenceForwardingEngine::onChannelStateChanged);
    }
}

bool SequenceForwardingEngine::isLinkReady() const
{
    return m_transport && m_transport->is61850ServerRunning()
        && m_transport->hasRequiredReportReceivers();
}

bool SequenceForwardingEngine::start(QVector<SequenceForwardingItem> items,
                                     const SequenceForwardingConfig &config)
{
    if (!canStart(items, config)) {
        if (!m_running && !m_stopping && !m_finishing)
            emit stateChanged(QStringLiteral("未就绪"));
        return false;
    }

    std::sort(items.begin(), items.end(), [](const SequenceForwardingItem &left,
                                             const SequenceForwardingItem &right) {
        if (left.orderIndex != right.orderIndex)
            return left.orderIndex < right.orderIndex;
        return left.rcdPointId < right.rcdPointId;
    });

    m_items = std::move(items);
    m_config = config;
    m_index = 0;
    m_succeeded = 0;
    m_failed = 0;
    m_writePhase = WritePhase::None;
    m_phaseAttemptCount = 0;
    m_attemptNo = 0;
    m_yxManualValue = false;
    m_running = true;
    m_paused = false;
    m_stopping = false;
    ++m_runGeneration;
    const quint64 generation = m_runGeneration;
    emit stateChanged(QStringLiteral("运行中"));
    if (m_running && generation == m_runGeneration)
        queueStartNext();
    return true;
}

bool SequenceForwardingEngine::canStart(const QVector<SequenceForwardingItem> &items,
                                        const SequenceForwardingConfig &config) const
{
    if (m_running || m_stopping || m_finishing || config.sendIntervalMs < 0 || config.retryCount < 0
        || !isValidSingleTypeTask(items) || !isLinkReady()) {
        return false;
    }
    // Engine 也校验手动快照，防止非 UI 调用者绕过页面后把空值写入模型。
    for (const auto &item : items) {
        if (sequenceForwardingTransferModeForType(config, item.pointType)
            != SequenceForwardingTransferMode::Manual) {
            continue;
        }
        bool yxValue = false;
        double ycValue = 0.0;
        const bool valid = item.pointType == PointType::YX
            ? SequenceForwardingPolicy::manualYxValue(item.testValue, yxValue)
            : SequenceForwardingPolicy::manualYcValue(item.testValue, ycValue);
        if (!valid)
            return false;
    }
    return true;
}

bool SequenceForwardingEngine::start(QVector<SequenceForwardingItem> items, int intervalMs,
                                     double ycValueOffset)
{
    SequenceForwardingConfig config;
    config.sendIntervalMs = intervalMs;
    config.ycValueOffset = ycValueOffset;
    // 兼容旧便捷接口：它语义上一直是自动规则，不应受 UI 默认手动模式影响。
    config.yxTransferMode = SequenceForwardingTransferMode::Automatic;
    config.ycTransferMode = SequenceForwardingTransferMode::Automatic;
    return start(std::move(items), config);
}

void SequenceForwardingEngine::pause()
{
    if (!m_running || m_paused)
        return;
    m_intervalTimer.stop();
    m_attemptTimer.stop();
    m_paused = true;
    emit stateChanged(QStringLiteral("已暂停"));
}

void SequenceForwardingEngine::resume()
{
    if (!m_running || !m_paused || m_stopping || !isLinkReady())
        return;
    m_paused = false;
    const quint64 generation = m_runGeneration;
    emit stateChanged(QStringLiteral("运行中"));
    if (!m_running || m_paused || m_stopping || generation != m_runGeneration)
        return;
    if (m_writePhase != WritePhase::None)
        scheduleCurrentAttempt();
    else
        queueStartNext();
}

void SequenceForwardingEngine::stop()
{
    if (!m_running || m_stopping)
        return;
    // 进入停止状态：取消后续计时，安全结束在途操作，避免残留排队调用调度下一点。
    m_stopping = true;
    m_intervalTimer.stop();
    m_attemptTimer.stop();
    emit stateChanged(QStringLiteral("正在停止"));
    finishRun(SequenceForwardingFinishReason::UserStopped);
}

void SequenceForwardingEngine::startNext()
{
    // 停止状态可能仍有排队中的调用到达；此时直接忽略，绝不调度下一点。
    if (!m_running || m_paused || m_stopping)
        return;
    if (m_index >= m_items.size()) {
        finishRun(SequenceForwardingFinishReason::Completed);
        return;
    }

    const quint64 generation = m_runGeneration;
    const SequenceForwardingItem item = m_items.at(m_index);
    emit pointStarted(m_index + 1, m_items.size(), item);
    if (!m_running || m_paused || m_stopping || generation != m_runGeneration)
        return;
    processCurrent();
}

void SequenceForwardingEngine::queueStartNext()
{
    const quint64 generation = m_runGeneration;
    QMetaObject::invokeMethod(this, [this, generation]() {
        if (generation == m_runGeneration)
            startNext();
    }, Qt::QueuedConnection);
}

bool SequenceForwardingEngine::isValidSingleTypeTask(
    const QVector<SequenceForwardingItem> &items) const
{
    if (!SequenceForwardingPolicy::isHomogeneous(items))
        return false;
    if (!SequenceForwardingPolicy::isOrderValid(items))
        return false;
    for (const auto &item : items) {
        if (item.rcdPointId <= 0 || item.scdPointId <= 0
            || item.scdReference.isEmpty()) {
            return false;
        }
    }
    return true;
}

void SequenceForwardingEngine::processCurrent()
{
    const SequenceForwardingItem &item = m_items.at(m_index);
    if (!m_transport->is61850PointReady(item.scdReference, item.pointType)) {
        // 目标点位当时不可用视为该点失败（不阻塞后续点）。
        finishCurrent(QStringLiteral("FAILED"), {}, QStringLiteral("IEC 61850 点位当前不可用"));
        return;
    }

    m_phaseAttemptCount = 0;
    m_attemptNo = 0;
    const SequenceForwardingTransferMode transferMode =
        sequenceForwardingTransferModeForType(m_config, item.pointType);
    if (transferMode == SequenceForwardingTransferMode::Manual) {
        if (item.pointType == PointType::YX) {
            if (!SequenceForwardingPolicy::manualYxValue(item.testValue, m_yxManualValue)) {
                finishCurrent(QStringLiteral("FAILED"), {},
                              QStringLiteral("遥信手动设置值缺失或非法"));
                return;
            }
            m_currentSentValue = m_yxManualValue ? QStringLiteral("合") : QStringLiteral("分");
            m_writePhase = WritePhase::YxManual;
        } else if (!SequenceForwardingPolicy::manualYcValue(item.testValue, m_ycTargetValue)) {
            finishCurrent(QStringLiteral("FAILED"), {},
                          QStringLiteral("遥测手动设置值缺失或非法"));
            return;
        } else {
            m_currentSentValue = SequenceForwardingPolicy::formatYcValue(m_ycTargetValue);
            m_writePhase = WritePhase::YcTarget;
        }
    } else if (item.pointType == PointType::YX) {
        // 每个遥信点固定完整转发一次分、合状态，不依赖该点当前模型值。
        m_currentSentValue = QStringLiteral("分→合");
        m_writePhase = WritePhase::YxOff;
    } else if (!SequenceForwardingPolicy::ycTestValue(m_config, item.pointNo, m_ycTargetValue)) {
        finishCurrent(QStringLiteral("FAILED"), {},
                      QStringLiteral("遥测测试值非法（NaN/Inf）"));
        return;
    } else {
        m_currentSentValue = SequenceForwardingPolicy::formatYcValue(m_ycTargetValue);
        m_writePhase = WritePhase::YcTarget;
    }
    scheduleCurrentAttempt();
}

void SequenceForwardingEngine::scheduleCurrentAttempt()
{
    if (m_running && !m_paused && !m_stopping && m_writePhase != WritePhase::None)
        m_attemptTimer.start(0);
}

void SequenceForwardingEngine::executeCurrentAttempt()
{
    if (!m_running || m_paused || m_stopping || m_writePhase == WritePhase::None)
        return;
    const quint64 generation = m_runGeneration;
    const SequenceForwardingItem item = m_items.at(m_index);
    const QDateTime startedAt = QDateTime::currentDateTime();
    bool success = false;
    QString action;
    QString value;
    switch (m_writePhase) {
    case WritePhase::YxOff:
        action = QStringLiteral("YX_OFF");
        value = QStringLiteral("分");
        success = m_transport->simulateYX(item.scdReference, false, 0, startedAt);
        break;
    case WritePhase::YxOn:
        action = QStringLiteral("YX_ON");
        value = QStringLiteral("合");
        success = m_transport->simulateYX(item.scdReference, true, 0, startedAt);
        break;
    case WritePhase::YxManual:
        action = QStringLiteral("YX_WRITE");
        value = m_currentSentValue;
        success = m_transport->simulateYX(item.scdReference, m_yxManualValue, 0, startedAt);
        break;
    case WritePhase::YcTarget:
        action = QStringLiteral("YC_WRITE");
        value = m_currentSentValue;
        success = m_transport->simulateYC(item.scdReference, m_ycTargetValue, 0, startedAt);
        break;
    case WritePhase::None:
        return;
    }
    if (!m_running || m_stopping || generation != m_runGeneration)
        return;
    const QString reason = success ? QString() : QStringLiteral("IEC 61850 模型更新失败");
    emitAttempt(++m_attemptNo, action, value, success, reason, startedAt);
    // 持久化槽位可能同步调用 stop()，终态之后不得再回报点完成或调度重试。
    if (!m_running || m_stopping || generation != m_runGeneration)
        return;
    if (!success) {
        ++m_phaseAttemptCount;
        if (m_phaseAttemptCount < m_config.retryCount + 1) {
            scheduleCurrentAttempt();
            return;
        }
        const QString failure = m_writePhase == WritePhase::YxOff
            ? QStringLiteral("遥信分状态写入失败，未发送合状态")
            : m_writePhase == WritePhase::YxOn ? QStringLiteral("遥信合状态写入失败")
            : m_writePhase == WritePhase::YxManual ? QStringLiteral("遥信设置值写入失败")
                                                : QStringLiteral("遥测目标值写入失败");
        finishCurrent(QStringLiteral("FAILED"), m_currentSentValue, failure);
        return;
    }
    if (m_writePhase == WritePhase::YxOff) {
        m_writePhase = WritePhase::YxOn;
        m_phaseAttemptCount = 0;
        scheduleCurrentAttempt();
        return;
    }
    finishCurrent(QStringLiteral("COMPLETED"), m_currentSentValue, {});
}

void SequenceForwardingEngine::emitAttempt(int attemptNo, const QString &action,
                                           const QString &value, bool success,
                                           const QString &reason,
                                           const QDateTime &startedAt)
{
    SequenceForwardingAttemptRecord attempt;
    attempt.runId = 0;   // 由 Controller 回填当前运行 id
    attempt.queueIndex = m_index + 1;
    attempt.rcdPointId = m_items.at(m_index).rcdPointId;
    attempt.attemptNo = attemptNo;
    attempt.action = action;
    attempt.value = value;
    attempt.success = success;
    attempt.reason = reason;
    attempt.startedAt = startedAt;
    attempt.finishedAt = QDateTime::currentDateTime();
    emit attemptRecorded(attempt);
}

void SequenceForwardingEngine::finishCurrent(const QString &status, const QString &sentValue,
                                             const QString &reason)
{
    if (!m_running || m_stopping)
        return;
    const quint64 generation = m_runGeneration;
    m_attemptTimer.stop();
    m_writePhase = WritePhase::None;
    SequenceForwardingResult result;
    result.item = m_items.at(m_index);
    result.queueIndex = m_index + 1;
    result.status = status;
    result.sentValue = sentValue;
    result.reason = reason;
    result.finishedAt = QDateTime::currentDateTime();
    if (status == QLatin1String("COMPLETED"))
        ++m_succeeded;
    else
        ++m_failed;
    // 先提交全部计数再通知持久化；槽位中停止时摘要也必须满足 processed=success+failed。
    ++m_index;
    emit pointFinished(result);
    // 停止流程中不再调度下一点，避免残留计时器/排队调用。
    if (m_running && !m_paused && !m_stopping && generation == m_runGeneration)
        m_intervalTimer.start(m_config.sendIntervalMs);
}

void SequenceForwardingEngine::finishRun(SequenceForwardingFinishReason reason)
{
    if (!m_running || m_finishing)
        return;
    m_finishing = true;
    m_intervalTimer.stop();
    m_attemptTimer.stop();
    m_running = false;
    m_paused = false;
    m_stopping = false;
    m_writePhase = WritePhase::None;
    emit stateChanged(reason == SequenceForwardingFinishReason::Completed
        ? QStringLiteral("已完成") : QStringLiteral("已停止"));
    emit finished(m_items.size(), m_index, m_succeeded, m_failed, reason);
    m_finishing = false;
}

void SequenceForwardingEngine::onChannelStateChanged()
{
    const bool ready = isLinkReady();
    emit readinessChanged(ready);
    // 运行时断开不丢失快照；暂停后由用户在链路恢复后明确继续。
    if (m_running && !m_paused && !m_stopping && !ready)
        pause();
}
