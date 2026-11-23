#include "projectdata/pointtypes.h"
#include "sequenceforwardingengine.h"

#include <algorithm>
#include "pointmatch/common/core/pointmatchtransport.h"
#include "sequenceforwarding.h"

namespace {

QString skippedReadinessReason(PointMatchReadiness readiness)
{
    switch (readiness) {
    case PointMatchReadiness::ClientDisconnected:
        return QStringLiteral("IEC 61850 Client 未连接");
    case PointMatchReadiness::IedDisconnected:
        return QStringLiteral("目标 IED 未连接");
    case PointMatchReadiness::ReferenceUnavailable:
        return QStringLiteral("IEC 61850 点位不存在或 Reference 不可用");
    case PointMatchReadiness::PointStopped:
        return QStringLiteral("目标点位未运行");
    case PointMatchReadiness::TypeMismatch:
        return QStringLiteral("目标点位类型不匹配");
    case PointMatchReadiness::ServerStopped:
        return QStringLiteral("IEC 61850 Server 未启动");
    case PointMatchReadiness::Ready:
        return QStringLiteral("状态已恢复");
    }
    return QStringLiteral("通信状态未知");
}

} // namespace

SequenceForwardingEngine::SequenceForwardingEngine(PointMatchTransport *transport,
                                                   QObject *parent)
    : QObject(parent)
    , m_transport(transport)
{
    // Engine 可能在服务已连接后创建；缓存真实初态，首次断开也必须通知页面。
    m_lastNotifiedReady = isLinkReady();
    m_lastNotifiedServerRunning = isServerRunning();
    m_intervalTimer.setSingleShot(true);
    connect(&m_intervalTimer, &QTimer::timeout, this, &SequenceForwardingEngine::startNext);
    m_attemptTimer.setSingleShot(true);
    m_interruptTimer.setSingleShot(true);
    m_interruptTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_interruptTimer, &QTimer::timeout, this, [this] {
        if (!m_running || !m_stopping || !m_pendingRequest) return;
        m_unsettledRequest = m_pendingRequest;
        m_pendingRequest = 0;
        finishCurrent(QStringLiteral("UNKNOWN"), m_successfulValues.join(QStringLiteral("→")),
                      QStringLiteral("中断后在途更新未取得终态，结果未知，请核对现场状态"));
        finishRun(SequenceForwardingFinishReason::UserStopped);
    });
    connect(&m_attemptTimer, &QTimer::timeout, this,
            &SequenceForwardingEngine::executeCurrentAttempt);
    if (m_transport) {
        connect(m_transport, &PointMatchTransport::updateFinished,
                this, &SequenceForwardingEngine::onUpdateFinished);
        connect(m_transport, &PointMatchTransport::updateDelayed, this, [this](quint64 id) {
            if (m_running && id == m_pendingRequest)
                stop(); // 超时但已执行的写入必须等实际结果，停止后不再派发/重试。
        });
        connect(m_transport, &PointMatchTransport::channelStateChanged,
                this, &SequenceForwardingEngine::onChannelStateChanged);
    }
}

bool SequenceForwardingEngine::isLinkReady() const
{
    return isServerRunning()
        && m_transport->hasRequiredReportReceivers();
}

bool SequenceForwardingEngine::isServerRunning() const
{
    return m_transport && m_transport->is61850ServerRunning();
}

PointMatchReadiness SequenceForwardingEngine::pointReadiness(const QString &reference,
                                                             int pointType) const
{
    return m_transport ? m_transport->asyncPointReadiness(reference, pointType)
                       : PointMatchReadiness::ServerStopped;
}

PointMatchReadiness SequenceForwardingEngine::itemChannelReadiness(
    const SequenceForwardingItem &item) const
{
    if (!isServerRunning())
        return PointMatchReadiness::ServerStopped;
    if (item.isGatewayNetworkAction())
        return PointMatchReadiness::Ready;

    const PointMatchReadiness readiness = pointReadiness(item.scdReference, item.pointType);
    if (readiness != PointMatchReadiness::Ready)
        return readiness;
    // 兼容只实现布尔通道接口、尚未提供结构化目标 IED 状态的 Transport。
    return m_transport
            && m_transport->is61850PointChannelReady(item.scdReference, item.pointType)
        ? PointMatchReadiness::Ready : PointMatchReadiness::IedDisconnected;
}

bool SequenceForwardingEngine::readCurrentYxValue(const QString &reference, bool &value) const
{
    return m_transport && m_transport->readYXValue(reference, value);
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
    m_pendingRequest = 0;
    m_pointDispatched = false;
    m_successfulValues.clear();
    m_hadActualAttempt = false;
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
    if (m_running || m_stopping || m_finishing || m_unsettledRequest || config.sendIntervalMs < 0
        || config.retryCount < 0 || !isValidSingleTypeTask(items)) {
        return false;
    }
    // Server 是整轮共享前置条件。自动任务的 Client/目标 IED 状态按点检查，
    // 不可用点记失败并跳过；手动单点仍要求当前至少有接收方在线。
    if (!isServerRunning())
        return false;
    const bool manual = config.transferMode == SequenceForwardingTransferMode::Manual;
    const bool hasOrdinaryPoint = std::any_of(items.cbegin(), items.cend(),
        [](const SequenceForwardingItem &item) { return !item.isGatewayNetworkAction(); });
    if (manual && hasOrdinaryPoint && !isLinkReady())
        return false;
    // Engine 也校验手动快照，防止非 UI 调用者绕过页面后把空值写入模型。
    for (const auto &item : items) {
        if (config.transferMode != SequenceForwardingTransferMode::Manual) {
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
    config.transferMode = SequenceForwardingTransferMode::Automatic;
    return start(std::move(items), config);
}

void SequenceForwardingEngine::pause()
{
    if (!m_running || m_paused || m_stopping)
        return;
    m_intervalTimer.stop();
    m_attemptTimer.stop();
    m_paused = true;
    emit stateChanged(QStringLiteral("已暂停"));
}

void SequenceForwardingEngine::resume()
{
    if (!m_running || !m_paused || m_stopping || m_index >= m_items.size()
        || !isServerRunning())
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
    if (m_pendingRequest) {
        m_interruptTimer.start(2000);
        m_transport->cancelUpdate(m_pendingRequest);
    }
    if (!m_pendingRequest && !m_completing && !m_dispatching)
        settleStoppedPoint();
}

void SequenceForwardingEngine::startNext()
{
    // 停止状态可能仍有排队中的调用到达；此时直接忽略，绝不调度下一点。
    if (!m_running || m_paused || m_stopping || m_pendingRequest)
        return;
    if (m_index >= m_items.size()) {
        finishRun(SequenceForwardingFinishReason::Completed);
        return;
    }

    const quint64 generation = m_runGeneration;
    const SequenceForwardingItem item = m_items.at(m_index);
    m_pointDispatched = false;
    m_hadActualAttempt = false;
    m_successfulValues.clear();
    const PointMatchReadiness readiness = itemChannelReadiness(item);
    if (readiness != PointMatchReadiness::Ready) {
        if (readiness == PointMatchReadiness::ServerStopped
            || m_config.transferMode == SequenceForwardingTransferMode::Manual) {
            emit pointBlocked(m_index + 1, m_items.size(), item, readiness);
            pause();
        } else {
            emit pointSkipped(m_index + 1, m_items.size(), item, readiness);
            finishCurrent(QStringLiteral("FAILED"), {},
                          QStringLiteral("已自动跳过：%1")
                              .arg(skippedReadinessReason(readiness)));
        }
        return;
    }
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
        const bool validTarget = item.isGatewayNetworkAction()
            ? item.scdPointId == 0 && !item.scdReference.isEmpty()
            : item.scdPointId > 0 && !item.scdReference.isEmpty();
        if (item.rcdPointId <= 0 || !validTarget) {
            return false;
        }
    }
    return true;
}

void SequenceForwardingEngine::processCurrent()
{
    const SequenceForwardingItem &item = m_items.at(m_index);
    m_pointDispatched = false;
    m_hadActualAttempt = false;
    m_successfulValues.clear();
    if (!m_transport->isAsyncPointReady(item.scdReference, item.pointType)) {
        // 目标点位当时不可用视为该点失败（不阻塞后续点）。
        finishCurrent(QStringLiteral("FAILED"), {}, QStringLiteral("IEC 61850 点位当前不可用"));
        return;
    }

    m_phaseAttemptCount = 0;
    m_attemptNo = 0;
    const SequenceForwardingTransferMode transferMode = m_config.transferMode;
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
    if (m_running && !m_paused && !m_stopping && !m_pendingRequest
        && m_writePhase != WritePhase::None)
        m_attemptTimer.start(0);
}

void SequenceForwardingEngine::executeCurrentAttempt()
{
    if (!m_running || m_paused || m_stopping || m_pendingRequest
        || m_writePhase == WritePhase::None)
        return;
    const auto item = m_items.at(m_index);
    const PointMatchReadiness readiness = itemChannelReadiness(item);
    if (readiness != PointMatchReadiness::Ready) {
        if (readiness == PointMatchReadiness::ServerStopped
            || m_config.transferMode == SequenceForwardingTransferMode::Manual) {
            emit pointBlocked(m_index + 1, m_items.size(), item, readiness);
            pause();
        } else {
            emit pointSkipped(m_index + 1, m_items.size(), item, readiness);
            const bool partial = !m_successfulValues.isEmpty();
            finishCurrent(partial ? QStringLiteral("PARTIAL") : QStringLiteral("FAILED"),
                          m_successfulValues.join(QStringLiteral("→")),
                          QStringLiteral("已自动跳过：%1")
                              .arg(skippedReadinessReason(readiness)));
        }
        return;
    }
    if (!m_pointDispatched) {
        m_dispatching = true;
        m_pointDispatched = true;
        emit pointDispatching(m_index + 1, item);
        m_dispatching = false;
        if (m_stopping) {
            settleStoppedPoint();
            return;
        }
    }
    if (m_paused)
        return;
    m_attemptStartedAt = QDateTime::currentDateTime();
    QVariant value;
    switch (m_writePhase) {
    case WritePhase::YxOff:
        m_attemptAction = QStringLiteral("YX_OFF");
        m_attemptValue = QStringLiteral("分");
        value = false;
        break;
    case WritePhase::YxOn:
        m_attemptAction = QStringLiteral("YX_ON");
        m_attemptValue = QStringLiteral("合");
        value = true;
        break;
    case WritePhase::YxManual:
        m_attemptAction = QStringLiteral("YX_WRITE");
        m_attemptValue = m_currentSentValue;
        value = m_yxManualValue;
        break;
    case WritePhase::YcTarget:
        m_attemptAction = QStringLiteral("YC_WRITE");
        m_attemptValue = m_currentSentValue;
        value = m_ycTargetValue;
        break;
    case WritePhase::None:
        return;
    }
    m_dispatching = true;
    m_pendingRequest = m_transport->requestUpdate(item.scdReference, item.pointType,
                                                  value, m_attemptStartedAt);
    m_dispatching = false;
    if (!m_pendingRequest)
        completeAttempt(PointMatchTransport::UpdateResult::Rejected);
    else if (m_stopping) {
        m_interruptTimer.start(2000);
        m_transport->cancelUpdate(m_pendingRequest);
    }
}

void SequenceForwardingEngine::onUpdateFinished(quint64 requestId,
                                                PointMatchTransport::UpdateResult result)
{
    if (requestId && requestId == m_unsettledRequest) {
        m_unsettledRequest = 0;
        emit unsettledUpdateFinished(requestId, result);
        return;
    }
    // 编号匹配同时隔离旧任务、已取消请求和其他通信使用者的回执。
    if (!m_running || !m_pendingRequest || requestId != m_pendingRequest)
        return;
    m_interruptTimer.stop();
    m_pendingRequest = 0;
    completeAttempt(result);
}

void SequenceForwardingEngine::completeAttempt(PointMatchTransport::UpdateResult outcome)
{
    using Outcome = PointMatchTransport::UpdateResult;
    m_completing = true;
    const bool success = outcome == Outcome::Updated;
    const bool cancelled = outcome == Outcome::Cancelled;
    const bool timedOut = outcome == Outcome::TimedOut;
    const bool offPhase = m_writePhase == WritePhase::YxOff;
    if (success)
        m_successfulValues.append(m_attemptValue);
    if (!cancelled && !timedOut)
        m_hadActualAttempt = true;
    const QString detail = success ? QString()
        : cancelled ? QStringLiteral("请求在执行前取消，未写入模型")
        : timedOut ? QStringLiteral("请求排队超时，已取消且未写入模型")
                   : QStringLiteral("IEC 61850 模型更新失败");
    emitAttempt(++m_attemptNo, m_attemptAction, m_attemptValue, success,
                detail, m_attemptStartedAt);
    // 持久化槽可能调用 stop()；先结算已经确认的本次写入，再发布运行终态。
    if (success && !offPhase) {
        finishCurrent(QStringLiteral("COMPLETED"), m_successfulValues.join(QStringLiteral("→")), {});
    } else if (timedOut) {
        stop();
        finishCurrent(m_successfulValues.isEmpty() ? QStringLiteral("FAILED")
                                                  : QStringLiteral("PARTIAL"),
                      m_successfulValues.join(QStringLiteral("→")), detail);
    } else if (m_stopping || cancelled) {
        if (!m_stopping)
            stop();
    } else if (success) {
        m_writePhase = WritePhase::YxOn;
        m_phaseAttemptCount = 0;
    } else if (++m_phaseAttemptCount > m_config.retryCount) {
        finishCurrent(m_successfulValues.isEmpty() ? QStringLiteral("FAILED")
                                                  : QStringLiteral("PARTIAL"),
                      m_successfulValues.join(QStringLiteral("→")),
                      offPhase ? QStringLiteral("遥信分状态写入失败，未发送合状态") : detail);
    }
    m_completing = false;
    if (m_stopping)
        settleStoppedPoint();
    else if (m_writePhase != WritePhase::None)
        scheduleCurrentAttempt();
}

void SequenceForwardingEngine::settleStoppedPoint()
{
    if (m_pendingRequest || m_completing || m_dispatching)
        return;
    if (m_pointDispatched && m_writePhase != WritePhase::None) {
        const QString status = !m_successfulValues.isEmpty() ? QStringLiteral("PARTIAL")
            : m_hadActualAttempt ? QStringLiteral("FAILED") : QStringLiteral("PENDING");
        finishCurrent(status, m_successfulValues.join(QStringLiteral("→")),
                      status == QLatin1String("PENDING") ? QStringLiteral("停止时尚未写入")
                      : QStringLiteral("任务停止，当前点未完成全部写入"));
    }
    finishRun(SequenceForwardingFinishReason::UserStopped);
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
    if (!m_running)
        return;
    const quint64 generation = m_runGeneration;
    m_attemptTimer.stop();
    m_writePhase = WritePhase::None;
    m_pointDispatched = false;
    SequenceForwardingResult result;
    result.item = m_items.at(m_index);
    result.queueIndex = m_index + 1;
    result.status = status;
    result.sentValue = sentValue;
    result.reason = reason;
    // 执行前取消时保留手动计划值，但不能伪造完成时刻或已确认发送值。
    if (status == QLatin1String("PENDING")) {
        if (m_config.transferMode == SequenceForwardingTransferMode::Manual)
            result.sentValue = m_currentSentValue;
    } else {
        result.finishedAt = QDateTime::currentDateTime();
    }
    if (status == QLatin1String("COMPLETED"))
        ++m_succeeded;
    else if (status != QLatin1String("PENDING"))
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
    emit finished(m_items.size(), m_succeeded + m_failed, m_succeeded, m_failed, reason);
    m_finishing = false;
}

void SequenceForwardingEngine::onChannelStateChanged()
{
    emit pointReadinessChanged();
    const bool ready = isLinkReady();
    const bool serverRunning = isServerRunning();
    if (ready != m_lastNotifiedReady
        || serverRunning != m_lastNotifiedServerRunning) {
        m_lastNotifiedReady = ready;
        m_lastNotifiedServerRunning = serverRunning;
        emit readinessChanged(ready);
    }
    // 自动任务的点级断链由下一次派发检查记失败并跳过；只有 Server 停止是
    // 整轮阻塞条件。手动单点保持原有收口语义，由 Controller 在暂停后停止子操作。
    if (m_running && !m_paused && !m_stopping && m_index < m_items.size()) {
        const SequenceForwardingItem item = m_items.at(m_index);
        const PointMatchReadiness readiness = itemChannelReadiness(item);
        if (readiness != PointMatchReadiness::Ready
            && (readiness == PointMatchReadiness::ServerStopped
                || m_config.transferMode == SequenceForwardingTransferMode::Manual)) {
            emit pointBlocked(m_index + 1, m_items.size(), item, readiness);
            pause();
        }
    }
}
