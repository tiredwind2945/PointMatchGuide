#include "masterstationpointmatchengine.h"
#include "masterstationmappingpolicy.h"

#include <QtMath>
#include <QTimer>
#include <limits>

namespace {
constexpr int maximumPendingPoints = 4096;
constexpr quint64 maximumSequence = static_cast<quint64>(std::numeric_limits<qint64>::max());

QString readinessReason(PointMatchReadiness readiness)
{
    switch (readiness) {
    case PointMatchReadiness::ServerStopped: return QStringLiteral("61850 服务未启动");
    case PointMatchReadiness::ClientDisconnected: return QStringLiteral("尚无接入的 61850 Client，无法转发");
    case PointMatchReadiness::IedDisconnected: return QStringLiteral("目标 IED 未接入");
    case PointMatchReadiness::ReferenceUnavailable: return QStringLiteral("目标 Reference 不可用");
    case PointMatchReadiness::PointStopped: return QStringLiteral("目标点位未运行");
    case PointMatchReadiness::TypeMismatch: return QStringLiteral("目标 Reference 类型不兼容");
    case PointMatchReadiness::Ready: break;
    }
    return {};
}
}

MasterStationPointMatchEngine::MasterStationPointMatchEngine(PointMatchTransport *transport,
                                                           QObject *parent,
                                                           int communicationRecoveryTimeoutMs)
    : QObject(parent), m_transport(transport),
      m_communicationRecoveryTimeoutMs(qMax(1, communicationRecoveryTimeoutMs))
{
    Q_ASSERT(m_transport);
    m_interruptTimer.setSingleShot(true);
    m_interruptTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_interruptTimer, &QTimer::timeout, this, [this] {
        if (!m_running || !m_stopping || !m_pendingRequest) return;
        m_unsettledRequest = m_pendingRequest;
        m_pendingRequest = 0;
        m_currentPoint.result.status = QStringLiteral("UNKNOWN");
        m_currentPoint.result.reason = QStringLiteral("中断后在途更新未取得终态，结果未知，请核对现场状态");
        publish(m_currentPoint.result);
        m_currentPoint.communicationControl = false;
        settleStoppedPoints();
    });
    connect(m_transport, &PointMatchTransport::yxReceived, this,
            [this](quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp) {
        processYX(ioa, value, quality, timestamp, QDateTime::currentDateTime());
    });
    connect(m_transport, &PointMatchTransport::ycReceived, this,
            [this](quint32 ioa, float value, quint8 quality, const QDateTime &timestamp) {
        processYC(ioa, value, quality, timestamp, QDateTime::currentDateTime());
    });
    connect(m_transport, &PointMatchTransport::masterStationYxReceived,
            this, &MasterStationPointMatchEngine::processYX);
    connect(m_transport, &PointMatchTransport::masterStationYcReceived,
            this, &MasterStationPointMatchEngine::processYC);
    connect(m_transport, &PointMatchTransport::channelStateChanged,
            this, &MasterStationPointMatchEngine::checkChannels);
    connect(m_transport, &PointMatchTransport::updateFinished,
            this, &MasterStationPointMatchEngine::onUpdateFinished);
    connect(m_transport, &PointMatchTransport::updateDelayed, this, [this](quint64 id) {
        if (m_running && id == m_pendingRequest)
            stop(FinishReason::UpdateTimedOut);
    });
}

void MasterStationPointMatchEngine::setMappings(const QVector<PointMappingRecord> &mappings)
{
    QVector<MasterStationRoute> routes;
    routes.reserve(mappings.size());
    for (const auto &mapping : mappings)
        routes.append({mapping, 0});
    setRoutes(routes);
}

void MasterStationPointMatchEngine::setIoaOffset(int offset)
{
    if (!m_running && !m_finishing)
        m_ioaOffset = offset;
}

void MasterStationPointMatchEngine::setRoutes(const QVector<MasterStationRoute> &routes,
                                              const QVector<MasterPointRecord> &masterPoints)
{
    if (m_running || m_finishing)
        return;
    m_mappingIndex.clear();
    m_routeCandidates.clear();
    m_masterIndex.clear();
    m_conflictingSources.clear();
    m_validMappingCount = 0;
    QHash<quint64, int> sourceCounts;
    if (!masterPoints.isEmpty()) {
        for (const auto &master : masterPoints) {
            if (master.ioa <= 0)
                continue;
            const auto source = mappingKey(static_cast<quint32>(normalize104Ioa(
                master.pointType, master.ioa)), master.pointType);
            ++sourceCounts[source];
            m_masterIndex[source].append(master);
        }
    } else {
        for (const auto &route : routes) {
            const auto &mapping = route.mapping;
            if (mapping.masterIoa <= 0)
                continue;
            const auto source = mappingKey(static_cast<quint32>(normalize104Ioa(
                mapping.masterPointType, mapping.masterIoa)), mapping.masterPointType);
            ++sourceCounts[source];
            bool known = false;
            for (const auto &master : m_masterIndex.value(source))
                known |= master.id == mapping.masterPointId;
            if (!known) {
                MasterPointRecord master;
                master.id = mapping.masterPointId;
                master.name = mapping.masterPointName;
                m_masterIndex[source].append(master);
            }
        }
    }
    for (auto it = sourceCounts.cbegin(); it != sourceCounts.cend(); ++it)
        if (it.value() > 1)
            m_conflictingSources.insert(it.key());
    for (const auto &route : routes) {
        const auto &mapping = route.mapping;
        if (mapping.masterIoa > 0)
            m_routeCandidates[mappingKey(static_cast<quint32>(normalize104Ioa(
                mapping.masterPointType, mapping.masterIoa)), mapping.masterPointType)].append(route);
        if (!isMasterStationRouteExecutable(route, m_transport->commonAddress()))
            continue;
        const int ioa = normalize104Ioa(mapping.masterPointType, mapping.masterIoa);
        const auto source = mappingKey(static_cast<quint32>(ioa), mapping.masterPointType);
        m_mappingIndex[source].append(route);
    }
    for (auto it = m_mappingIndex.cbegin(); it != m_mappingIndex.cend(); ++it)
        if (m_masterIndex.contains(it.key()) && it.value().size() == 1
            && m_routeCandidates.value(it.key()).size() == 1
            && !m_conflictingSources.contains(it.key()))
            ++m_validMappingCount;
}

void MasterStationPointMatchEngine::setTaskScope(const QSet<int> &masterPointIds)
{
    if (m_running || m_finishing)
        return;
    m_hasTaskScope = true;
    m_taskScope = masterPointIds;
}

void MasterStationPointMatchEngine::clearTaskScope()
{
    if (m_running || m_finishing)
        return;
    m_hasTaskScope = false;
    m_taskScope.clear();
}

bool MasterStationPointMatchEngine::inTaskScope(int masterPointId) const
{
    return !m_hasTaskScope || m_taskScope.contains(masterPointId);
}

bool MasterStationPointMatchEngine::canStartWithoutReceivers() const
{
    return hasConfirmedDisabledCommunication(m_hasTaskScope ? &m_taskScope : nullptr);
}

bool MasterStationPointMatchEngine::canStartWithoutReceivers(const QSet<int> &masterPointIds) const
{
    return hasConfirmedDisabledCommunication(&masterPointIds);
}

bool MasterStationPointMatchEngine::hasConfirmedDisabledCommunication(const QSet<int> *masterPointIds) const
{
    if (!m_transport->is104Connected() || !m_transport->is61850ServerRunning())
        return false;
    for (auto it = m_mappingIndex.cbegin(); it != m_mappingIndex.cend(); ++it) {
        if (it.value().size() != 1 || m_routeCandidates.value(it.key()).size() != 1
            || m_conflictingSources.contains(it.key()) || !m_masterIndex.contains(it.key()))
            continue;
        const auto &route = it.value().first();
        bool disabled = false;
        if (route.communicationControl && (!masterPointIds || masterPointIds->contains(route.mapping.masterPointId))
            && m_transport->readYXValue(route.mapping.scdReference, disabled) && disabled)
            return true;
    }
    return false;
}

bool MasterStationPointMatchEngine::start(QString *error, quint64 lastSequence)
{
    const auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (m_running || m_finishing || m_unsettledRequest)
        return fail(QStringLiteral("当前运行尚未结束"));
    if (m_validMappingCount <= 0)
        return fail(QStringLiteral("当前工程没有可执行的主站点路由"));
    if (lastSequence >= maximumSequence)
        return fail(QStringLiteral("任务记录序号已达到上限"));
    bool scopedExecutable = false;
    for (auto it = m_mappingIndex.cbegin(); it != m_mappingIndex.cend(); ++it)
        if (it.value().size() == 1 && m_routeCandidates.value(it.key()).size() == 1
            && !m_conflictingSources.contains(it.key()) && m_masterIndex.contains(it.key())
            && inTaskScope(it.value().first().mapping.masterPointId))
            scopedExecutable = true;
    if (!scopedExecutable)
        return fail(QStringLiteral("任务范围内没有可执行的主站点路由"));
    if (!m_transport->is104Connected())
        return fail(QStringLiteral("104 接收通道未连接"));
    if (!m_transport->is61850ServerRunning())
        return fail(QStringLiteral("61850 服务未启动"));
    m_disabledCommunication.clear();
    m_recoveringIeds.clear();
    m_observedIedReferences.clear();
    m_observedSessions.clear();
    for (const auto &routes : m_mappingIndex) {
        for (const auto &route : routes) {
            if (!inTaskScope(route.mapping.masterPointId))
                continue;
            const auto &mapping = route.mapping;
            if (route.communicationControl) {
                bool disabled = false;
                if (m_transport->readYXValue(mapping.scdReference, disabled) && disabled)
                    m_disabledCommunication.insert(mapping.scdReference);
            }
            if (m_transport->is61850PointChannelReady(mapping.scdReference, mapping.masterPointType))
                m_observedIedReferences.insert(mapping.iedName,
                    {mapping.scdReference, mapping.masterPointType});
        }
    }
    if (!m_transport->hasRequiredReportReceivers() && !canStartWithoutReceivers())
        return fail(QStringLiteral("远动机/网关机未接入 61850 服务（尚无已连接的 Client）"));
    for (const auto &value : m_transport->mmsSessionSnapshot()) {
        const auto session = value.toMap();
        const auto id = session.value("id").toString(), ied = session.value("ied").toString();
        if (!id.isEmpty() && m_observedIedReferences.contains(ied))
            m_observedSessions.insert(id, {ied, session.value("leg").toString()});
    }

    ++m_runGeneration;
    m_sequence = lastSequence;
    m_latestAcceptedSequence.clear();
    m_pendingPoints.clear();
    m_pendingRequest = 0;
    m_dispatchQueued = false;
    m_running = true;
    m_paused = false;
    m_stopping = false;
    m_finishReason = FinishReason::UserStopped;
    emit stateChanged(QStringLiteral("运行中"));
    return true;
}

bool MasterStationPointMatchEngine::retryResult(const MasterStationPointMatchResult &previous,
                                               QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (!m_running || m_stopping || m_paused)
        return fail(QStringLiteral("请在任务运行且未暂停时显式重发"));
    if (!previous.sequence || previous.sequence > m_sequence
        || (previous.status != QLatin1String("PAUSED") && previous.status != QLatin1String("CANCELLED")
            && previous.status != QLatin1String("SEND_FAILED") && previous.status != QLatin1String("TIMEOUT")))
        return fail(QStringLiteral("该记录不是可重发的未执行或失败样本"));
    if (m_sequence >= maximumSequence)
        return fail(QStringLiteral("任务记录序号已达到上限"));
    if (!inTaskScope(previous.masterPointId))
        return fail(QStringLiteral("该记录不在当前任务范围内"));
    if (m_latestAcceptedSequence.contains(previous.masterPointId)
        && m_latestAcceptedSequence.value(previous.masterPointId) != previous.sequence)
        return fail(QStringLiteral("该点已收到更新的样本，请等待可靠保存后重发最新记录"));
    const auto source = mappingKey(previous.ioa, previous.pointType);
    const auto routes = findRoutes(previous.ioa, previous.pointType);
    if (routes.size() != 1 || m_routeCandidates.value(source).size() != 1
        || m_conflictingSources.contains(source) || !m_masterIndex.contains(source))
        return fail(QStringLiteral("该记录没有唯一可执行路由"));
    const auto &route = routes.first();
    if (previous.masterPointId != route.mapping.masterPointId
        || previous.mappingId != route.mapping.id || previous.childMemberId != route.childMemberId
        || previous.reference != route.mapping.scdReference || previous.iedName != route.mapping.iedName
        || !previous.timestamp.isValid())
        return fail(QStringLiteral("样本身份、引用或时标与当前任务不一致"));
    if (route.communicationControl && (previous.quality & 0xF0) != 0)
        return fail(QStringLiteral("通信控制样本品质异常，不能重发网络操作"));
    QVariant value;
    if (previous.pointType == PointType::YX) {
        if (previous.receivedValue != QLatin1String("0") && previous.receivedValue != QLatin1String("1"))
            return fail(QStringLiteral("遥信重发值必须为 0 或 1"));
        const bool received = previous.receivedValue == QLatin1String("1");
        value = route.isChild() ? received : received != (route.mapping.rcdNegative == 1);
    } else if (previous.pointType == PointType::YC) {
        bool valid = false;
        const float received = previous.receivedValue.toFloat(&valid);
        if (!valid || !qIsFinite(received))
            return fail(QStringLiteral("遥测重发值必须为有限 FLOAT32 数值"));
        value = static_cast<double>(received);
    } else {
        return fail(QStringLiteral("当前任务不支持重发该点类型"));
    }
    auto point = prepare(previous.ioa, previous.pointType, previous.receivedValue,
                         previous.quality, previous.timestamp, previous.timestamp);
    point.result.retryOfSequence = previous.sequence;
    point.value = value;
    point.result.convertedValue = previous.pointType == PointType::YX
        ? value.toBool() ? QStringLiteral("1") : QStringLiteral("0") : previous.receivedValue;
    enqueue(std::move(point));
    return true;
}

void MasterStationPointMatchEngine::pause()
{
    if (!m_running || m_paused || m_stopping)
        return;
    m_paused = true;
    for (auto &point : m_pendingPoints) {
        if (!point.dispatchable)
            continue;
        point.dispatchable = false;
        point.result.convertedValue.clear();
        point.result.status = QStringLiteral("PAUSED");
        point.result.reason = QStringLiteral("暂停时尚未转发，恢复后不补发");
    }
    emit stateChanged(QStringLiteral("已暂停"));
    queueDispatch();
}

void MasterStationPointMatchEngine::resume()
{
    if (!m_running || !m_paused || m_stopping)
        return;
    m_paused = false;
    emit stateChanged(QStringLiteral("运行中"));
    queueDispatch();
}

void MasterStationPointMatchEngine::stop(FinishReason reason)
{
    if (!m_running)
        return;
    if (m_stopping) {
        if (m_finishReason == FinishReason::UserStopped && reason != FinishReason::UserStopped)
            m_finishReason = reason;
        return;
    }
    m_stopping = true;
    m_paused = false;
    m_finishReason = reason;
    for (auto &point : m_pendingPoints) {
        if (!point.dispatchable)
            continue;
        point.dispatchable = false;
        point.result.convertedValue.clear();
        point.result.status = QStringLiteral("CANCELLED");
        point.result.reason = QStringLiteral("运行停止，排队样本未转发");
    }
    emit stateChanged(QStringLiteral("正在停止，等待在途更新与记录收口"));
    // Cancellation may only take effect before an atomic model update starts.
    if (m_pendingRequest) {
        m_interruptTimer.start(2000);
        m_transport->cancelUpdate(m_pendingRequest);
    }
    settleStoppedPoints();
}

MasterStationPointMatchEngine::PendingPoint MasterStationPointMatchEngine::prepare(
    quint32 ioa, int pointType, const QString &value, quint8 quality,
    const QDateTime &timestamp, const QDateTime &receivedAt)
{
    PendingPoint point;
    auto &result = point.result;
    result.sequence = ++m_sequence;
    result.ioa = ioa;
    result.pointType = pointType;
    result.receivedValue = value;
    result.quality = quality;
    result.timestamp = timestamp.isValid() ? timestamp
        : receivedAt.isValid() ? receivedAt : QDateTime::currentDateTime();
    const auto routes = findRoutes(ioa, pointType);
    const auto source = mappingKey(ioa, pointType);
    if (routes.size() == 1 && m_routeCandidates.value(source).size() == 1
        && !m_conflictingSources.contains(source)) {
        const auto &route = routes.first();
        const auto &mapping = route.mapping;
        result.mappingId = mapping.id;
        result.masterPointId = mapping.masterPointId;
        result.childMemberId = route.childMemberId;
        result.pointName = mapping.masterPointName;
        result.iedName = mapping.iedName;
        result.reference = mapping.scdReference;
    } else if (m_masterIndex.value(source).size() == 1) {
        const auto master = m_masterIndex.value(source).first();
        result.masterPointId = master.id;
        result.pointName = master.name;
    }
    if (result.masterPointId > 0 && !inTaskScope(result.masterPointId)) {
        result.status = QStringLiteral("OUT_OF_SCOPE");
        result.reason = QStringLiteral("不在冻结任务范围内，未转发");
    } else if (m_paused) {
        result.status = QStringLiteral("PAUSED");
        result.reason = QStringLiteral("暂停期间收到，未转发");
    } else if (m_conflictingSources.contains(mappingKey(ioa, pointType))) {
        result.status = QStringLiteral("AMBIGUOUS");
        result.reason = QStringLiteral("主站点表中同类型 IOA 重复");
    } else if (m_routeCandidates.value(source).size() > 1) {
        result.status = QStringLiteral("AMBIGUOUS");
        result.reason = QStringLiteral("同一主站点存在多个映射");
    } else if (routes.isEmpty()) {
        result.status = QStringLiteral("UNMAPPED");
        result.reason = QStringLiteral("未找到可执行的主站点路由");
        for (const auto &candidate : m_routeCandidates.value(source)) {
            if (!candidate.isChild() && candidate.mapping.rcdComposite)
                result.reason = QStringLiteral("合成点未找到可用子信号");
            else if (candidate.isChild() && candidate.mapping.scdPointId <= 0)
                result.reason = QStringLiteral("子信号 Reference 未唯一匹配 SCD 点");
        }
    } else if (routes.size() != 1) {
        result.status = QStringLiteral("AMBIGUOUS");
        result.reason = QStringLiteral("同一 IOA 存在多个可执行映射");
    } else {
        point.dispatchable = true;
        point.communicationControl = routes.first().communicationControl;
        const quint8 invalidQuality = pointType == PointType::YC ? 0xF1 : 0xF0;
        point.targetQuality = (quality & invalidQuality) != 0 ? 0x20 : 0;
        if (point.communicationControl && point.targetQuality != 0) {
            point.dispatchable = false;
            result.status = QStringLiteral("INVALID_VALUE");
            result.reason = QStringLiteral("通信控制样本品质异常，未改变 IED 网络状态");
        }
    }
    return point;
}

void MasterStationPointMatchEngine::processYX(quint32 ioa, bool value, quint8 quality,
                                             const QDateTime &timestamp,
                                             const QDateTime &receivedAt)
{
    const qint64 adjusted = qint64(ioa) + m_ioaOffset;
    if (adjusted < 0 || adjusted > 0xFFFFFF)
        return;
    ioa = quint32(adjusted);
    if (!m_running || m_stopping || !m_masterIndex.contains(mappingKey(ioa, PointType::YX)))
        return;
    if (m_sequence >= maximumSequence) {
        stop(FinishReason::QueueOverflow);
        return;
    }
    auto point = prepare(ioa, PointType::YX, value ? QStringLiteral("1") : QStringLiteral("0"),
                         quality, timestamp, receivedAt);
    if (point.dispatchable) {
        const auto route = findRoutes(ioa, PointType::YX).first();
        const bool converted = route.isChild() ? value : value != (route.mapping.rcdNegative == 1);
        point.value = converted;
        point.result.convertedValue = converted ? QStringLiteral("1") : QStringLiteral("0");
    }
    enqueue(std::move(point));
}

void MasterStationPointMatchEngine::processYC(quint32 ioa, float value, quint8 quality,
                                             const QDateTime &timestamp,
                                             const QDateTime &receivedAt)
{
    const qint64 adjusted = qint64(ioa) + m_ioaOffset;
    if (adjusted < 0 || adjusted > 0xFFFFFF)
        return;
    ioa = quint32(adjusted);
    if (!m_running || m_stopping || !m_masterIndex.contains(mappingKey(ioa, PointType::YC)))
        return;
    if (m_sequence >= maximumSequence) {
        stop(FinishReason::QueueOverflow);
        return;
    }
    auto point = prepare(ioa, PointType::YC,
                         QString::number(value, 'g', std::numeric_limits<float>::max_digits10), quality,
                         timestamp, receivedAt);
    if (!m_paused && point.result.status != QLatin1String("OUT_OF_SCOPE") && !qIsFinite(value)) {
        point.dispatchable = false;
        point.result.status = QStringLiteral("INVALID_VALUE");
        point.result.reason = QStringLiteral("遥测值不是有限数");
    } else if (point.dispatchable) {
        point.value = static_cast<double>(value);
        point.result.convertedValue = point.result.receivedValue;
    }
    enqueue(std::move(point));
}

void MasterStationPointMatchEngine::enqueue(PendingPoint point)
{
    const int masterPointId = point.result.masterPointId;
    const quint64 sequence = point.result.sequence;
    const bool overflow = m_pendingPoints.size() >= maximumPendingPoints;
    m_pendingPoints.enqueue(std::move(point));
    if (masterPointId > 0 && inTaskScope(masterPointId)) {
        m_latestAcceptedSequence.insert(masterPointId, sequence);
        emit pointReceived(masterPointId);
    }
    if (overflow)
        stop(FinishReason::QueueOverflow);
    else
        queueDispatch();
}

void MasterStationPointMatchEngine::queueDispatch()
{
    if (!m_running || m_stopping || m_pendingRequest || m_dispatching || m_completing
        || m_dispatchQueued || m_pendingPoints.isEmpty())
        return;
    m_dispatchQueued = true;
    const auto generation = m_runGeneration;
    QMetaObject::invokeMethod(this, [this, generation] {
        if (generation != m_runGeneration)
            return;
        m_dispatchQueued = false;
        dispatchNext();
    }, Qt::QueuedConnection);
}

void MasterStationPointMatchEngine::dispatchNext()
{
    if (!m_running || m_stopping || m_pendingRequest || m_pendingPoints.isEmpty())
        return;
    m_currentPoint = m_pendingPoints.dequeue();
    if (m_currentPoint.dispatchable) {
        auto readiness = m_transport->asyncPointReadiness(m_currentPoint.result.reference,
                                                        m_currentPoint.result.pointType);
        if (readiness == PointMatchReadiness::Ready
            && !m_currentPoint.communicationControl
            && !m_transport->is61850PointChannelReady(m_currentPoint.result.reference,
                                                     m_currentPoint.result.pointType))
            readiness = PointMatchReadiness::IedDisconnected;
        if (readiness != PointMatchReadiness::Ready) {
            m_currentPoint.result.status = QStringLiteral("SEND_FAILED");
            m_currentPoint.result.reason = readinessReason(readiness);
        } else {
            m_dispatching = true;
            // The transport guarantees an asynchronous terminal receipt for every accepted request.
            m_pendingRequest = m_transport->requestUpdate(m_currentPoint.result.reference,
                m_currentPoint.result.pointType, m_currentPoint.value,
                m_currentPoint.result.timestamp, m_currentPoint.targetQuality);
            m_dispatching = false;
            if (m_pendingRequest) {
                if (m_currentPoint.communicationControl && m_currentPoint.value.toBool())
                    m_recoveringIeds.remove(gatewayNetworkTarget(m_currentPoint.result.reference).iedName);
                if (m_stopping) {
                    m_interruptTimer.start(2000);
                    m_transport->cancelUpdate(m_pendingRequest);
                }
                return;
            }
            m_currentPoint.result.status = QStringLiteral("SEND_FAILED");
            m_currentPoint.result.reason = QStringLiteral("61850 模型更新请求未受理");
            m_currentPoint.communicationControl = false;
        }
    }
    publish(m_currentPoint.result);
    m_currentPoint.communicationControl = false;
    checkChannels();
    if (m_stopping)
        settleStoppedPoints();
    else
        queueDispatch();
}

void MasterStationPointMatchEngine::onUpdateFinished(
    quint64 requestId, PointMatchTransport::UpdateResult outcome)
{
    if (requestId && requestId == m_unsettledRequest) {
        m_unsettledRequest = 0;
        emit unsettledUpdateFinished(requestId, outcome);
        return;
    }
    if (!m_running || !requestId || requestId != m_pendingRequest)
        return;
    m_interruptTimer.stop();
    m_completing = true;
    m_pendingRequest = 0;
    auto &result = m_currentPoint.result;
    switch (outcome) {
    case PointMatchTransport::UpdateResult::Updated:
        result.status = QStringLiteral("UPDATED");
        if (m_currentPoint.communicationControl) {
            const auto target = gatewayNetworkTarget(result.reference);
            if (m_currentPoint.value.toBool()) {
                m_disabledCommunication.insert(result.reference);
                m_recoveringIeds.remove(target.iedName);
            } else {
                m_disabledCommunication.remove(result.reference);
                expectCommunicationRecovery(target.iedName);
            }
            result.reason = QStringLiteral("IED %1 网通信已%2").arg(target.networkLeg,
                m_currentPoint.value.toBool() ? QStringLiteral("禁用") : QStringLiteral("恢复"));
        } else {
            result.reason = QStringLiteral("P6 模型已更新并提交 Report 处理（客户端需启用 RptEna）");
        }
        break;
    case PointMatchTransport::UpdateResult::Cancelled:
        result.status = QStringLiteral("CANCELLED");
        result.reason = QStringLiteral("61850 更新请求已取消，未写入模型");
        break;
    case PointMatchTransport::UpdateResult::TimedOut:
        result.status = QStringLiteral("TIMEOUT");
        result.reason = QStringLiteral("61850 更新请求排队超时，未写入模型");
        stop(FinishReason::UpdateTimedOut);
        break;
    case PointMatchTransport::UpdateResult::Rejected:
        result.status = QStringLiteral("SEND_FAILED");
        result.reason = QStringLiteral("61850 模型更新或 Report 提交失败");
        break;
    }
    emit pointProcessed(result);
    m_currentPoint.communicationControl = false;
    m_completing = false;
    checkChannels();
    if (m_stopping)
        settleStoppedPoints();
    else
        queueDispatch();
}

void MasterStationPointMatchEngine::publish(const MasterStationPointMatchResult &result)
{
    m_completing = true;
    emit pointProcessed(result);
    m_completing = false;
}

void MasterStationPointMatchEngine::settleStoppedPoints()
{
    if (!m_stopping || m_pendingRequest || m_dispatching || m_completing)
        return;
    while (!m_pendingPoints.isEmpty()) {
        const auto point = m_pendingPoints.dequeue();
        publish(point.result);
    }
    finishRun();
}

void MasterStationPointMatchEngine::finishRun()
{
    m_finishing = true;
    m_running = false;
    m_stopping = false;
    m_dispatchQueued = false;
    emit stateChanged(m_finishReason == FinishReason::UserStopped ? QStringLiteral("已停止")
        : m_finishReason == FinishReason::ChannelInterrupted ? QStringLiteral("已停止（通道断开）")
        : m_finishReason == FinishReason::UpdateTimedOut ? QStringLiteral("已停止（模型更新超时）")
        : QStringLiteral("已停止（接收记录积压）"));
    emit finished(m_finishReason);
    m_finishing = false;
}

bool MasterStationPointMatchEngine::communicationInterruptionExpected(const QString &iedName) const
{
    for (const auto &reference : m_disabledCommunication)
        if (gatewayNetworkTarget(reference).iedName == iedName)
            return true;
    if (m_recoveringIeds.contains(iedName))
        return true;
    return m_currentPoint.communicationControl && m_currentPoint.value.toBool()
        && (m_pendingRequest || m_dispatching || m_completing)
        && gatewayNetworkTarget(m_currentPoint.result.reference).iedName == iedName;
}

bool MasterStationPointMatchEngine::sessionInterruptionExpected(const QString &iedName, const QString &leg) const
{
    if (m_recoveringIeds.contains(iedName)) return true;
    for (const auto &reference : m_disabledCommunication) {
        const auto target = gatewayNetworkTarget(reference);
        if (target.iedName == iedName && (leg.isEmpty() || target.networkLeg == leg)) return true;
    }
    const auto target = gatewayNetworkTarget(m_currentPoint.result.reference);
    return m_currentPoint.communicationControl && m_currentPoint.value.toBool()
        && (m_pendingRequest || m_dispatching || m_completing) && target.iedName == iedName
        && (leg.isEmpty() || target.networkLeg == leg);
}

void MasterStationPointMatchEngine::checkChannels()
{
    if (!m_running || m_stopping)
        return;
    if (!m_transport->is104Connected() || !m_transport->is61850ServerRunning()) {
        stop(FinishReason::ChannelInterrupted);
        return;
    }
    // Only the IED being intentionally disconnected is exempt. Observe successful
    // associations so that an unrelated IED disappearing still interrupts the task.
    for (const auto &routes : m_mappingIndex) {
        for (const auto &route : routes) {
            const auto &mapping = route.mapping;
            if (inTaskScope(mapping.masterPointId)
                && m_transport->is61850PointChannelReady(mapping.scdReference, mapping.masterPointType)) {
                m_observedIedReferences.insert(mapping.iedName,
                    {mapping.scdReference, mapping.masterPointType});
                m_recoveringIeds.remove(mapping.iedName);
            }
        }
    }
    QHash<QString, QPair<QString, QString>> onlineSessions;
    for (const auto &value : m_transport->mmsSessionSnapshot()) {
        const auto session = value.toMap();
        const auto id = session.value("id").toString(), ied = session.value("ied").toString();
        if (!id.isEmpty() && m_observedIedReferences.contains(ied))
            onlineSessions.insert(id, {ied, session.value("leg").toString()});
    }
    for (auto it = m_observedSessions.begin(); it != m_observedSessions.end();) {
        if (onlineSessions.value(it.key()) == it.value()) { ++it; continue; }
        if (sessionInterruptionExpected(it.value().first, it.value().second)) {
            it = m_observedSessions.erase(it); continue;
        }
        stop(FinishReason::ChannelInterrupted);
        return;
    }
    for (auto it = onlineSessions.cbegin(); it != onlineSessions.cend(); ++it)
        m_observedSessions.insert(it.key(), it.value());
    for (auto it = m_observedIedReferences.cbegin(); it != m_observedIedReferences.cend(); ++it) {
        if (!m_transport->is61850PointChannelReady(it.value().first, it.value().second)
            && !communicationInterruptionExpected(it.key())) {
            stop(FinishReason::ChannelInterrupted);
            return;
        }
    }
    const bool disabling = m_currentPoint.communicationControl && m_currentPoint.value.toBool()
        && (m_pendingRequest || m_dispatching || m_completing);
    if (!m_transport->hasRequiredReportReceivers() && m_disabledCommunication.isEmpty()
        && m_recoveringIeds.isEmpty() && !disabling)
        stop(FinishReason::ChannelInterrupted);
}

void MasterStationPointMatchEngine::expectCommunicationRecovery(const QString &iedName)
{
    for (const auto &reference : m_disabledCommunication)
        if (gatewayNetworkTarget(reference).iedName == iedName)
            return;
    QString reference;
    for (const auto &routes : m_mappingIndex)
        for (const auto &route : routes)
            if (route.communicationControl && route.mapping.iedName == iedName
                && inTaskScope(route.mapping.masterPointId))
                reference = route.mapping.scdReference;
    if (reference.isEmpty())
        return;
    m_observedIedReferences.insert(iedName, {reference, PointType::YX});
    if (m_transport->is61850PointChannelReady(reference, PointType::YX)) {
        m_recoveringIeds.remove(iedName);
        return;
    }
    const auto recovery = ++m_recoverySequence;
    const auto generation = m_runGeneration;
    m_recoveringIeds.insert(iedName, recovery);
    // A successful network-enable receipt precedes MMS reassociation. Give that
    // connection a bounded grace period without permanently ignoring disconnects.
    QTimer::singleShot(m_communicationRecoveryTimeoutMs, this,
        [this, generation, iedName, recovery, reference] {
        if (!m_running || m_stopping || generation != m_runGeneration
            || m_recoveringIeds.value(iedName) != recovery)
            return;
        m_recoveringIeds.remove(iedName);
        if (!m_transport->is61850PointChannelReady(reference, PointType::YX))
            stop(FinishReason::ChannelInterrupted);
        else
            checkChannels();
    });
}

QVector<MasterStationRoute> MasterStationPointMatchEngine::findRoutes(quint32 ioa,
                                                                      int pointType) const
{
    return m_mappingIndex.value(mappingKey(ioa, pointType));
}

quint64 MasterStationPointMatchEngine::mappingKey(quint32 ioa, int pointType)
{
    return (static_cast<quint64>(static_cast<quint32>(pointType)) << 32) | ioa;
}
