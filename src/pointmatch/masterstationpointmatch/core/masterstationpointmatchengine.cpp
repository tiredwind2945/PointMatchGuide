#include "masterstationpointmatchengine.h"
#include "masterstationmappingpolicy.h"

#include <QtMath>
#include <limits>

namespace {
constexpr int maximumPendingPoints = 4096;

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
                                                           QObject *parent)
    : QObject(parent), m_transport(transport)
{
    Q_ASSERT(m_transport);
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
    connect(m_transport, &PointMatchTransport::channelStateChanged, this, [this]() {
        if (m_running && (!m_transport->is104Connected()
                          || !m_transport->is61850ServerRunning()
                          || !m_transport->hasRequiredReportReceivers()))
            stop(FinishReason::ChannelInterrupted);
    });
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

bool MasterStationPointMatchEngine::start(QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (m_running || m_finishing)
        return fail(QStringLiteral("当前运行尚未结束"));
    if (m_validMappingCount <= 0)
        return fail(QStringLiteral("当前工程没有可执行的主站点路由"));
    if (!m_transport->is104Connected())
        return fail(QStringLiteral("104 接收通道未连接"));
    if (!m_transport->is61850ServerRunning())
        return fail(QStringLiteral("61850 服务未启动"));
    if (!m_transport->hasRequiredReportReceivers())
        return fail(QStringLiteral("远动机/网关机未接入 61850 服务（尚无已连接的 Client）"));

    ++m_runGeneration;
    m_sequence = 0;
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
    if (m_pendingRequest)
        m_transport->cancelUpdate(m_pendingRequest);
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
    if (m_paused) {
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
        const quint8 invalidQuality = pointType == PointType::YC ? 0xF1 : 0xF0;
        point.targetQuality = (quality & invalidQuality) != 0 ? 0x20 : 0;
    }
    return point;
}

void MasterStationPointMatchEngine::processYX(quint32 ioa, bool value, quint8 quality,
                                             const QDateTime &timestamp,
                                             const QDateTime &receivedAt)
{
    if (!m_running || m_stopping || !m_masterIndex.contains(mappingKey(ioa, PointType::YX)))
        return;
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
    if (!m_running || m_stopping || !m_masterIndex.contains(mappingKey(ioa, PointType::YC)))
        return;
    auto point = prepare(ioa, PointType::YC, QString::number(value, 'g', 8), quality,
                         timestamp, receivedAt);
    if (!m_paused && !qIsFinite(value)) {
        point.dispatchable = false;
        point.result.status = QStringLiteral("INVALID_VALUE");
        point.result.reason = QStringLiteral("遥测值不是有限数");
    } else if (point.dispatchable) {
        const double converted = static_cast<double>(value) / findRoutes(ioa, PointType::YC).first().mapping.masterRatio;
        if (!qIsFinite(converted) || qAbs(converted) > std::numeric_limits<float>::max()) {
            point.dispatchable = false;
            point.result.status = QStringLiteral("INVALID_VALUE");
            point.result.reason = QStringLiteral("遥测换算结果超出有限 FLOAT32 范围");
        } else {
            point.value = converted;
            point.result.convertedValue = QString::number(converted, 'g', 12);
        }
    }
    enqueue(std::move(point));
}

void MasterStationPointMatchEngine::enqueue(PendingPoint point)
{
    const bool overflow = m_pendingPoints.size() >= maximumPendingPoints;
    m_pendingPoints.enqueue(std::move(point));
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
                if (m_stopping)
                    m_transport->cancelUpdate(m_pendingRequest);
                return;
            }
            m_currentPoint.result.status = QStringLiteral("SEND_FAILED");
            m_currentPoint.result.reason = QStringLiteral("61850 模型更新请求未受理");
        }
    }
    publish(m_currentPoint.result);
    if (m_stopping)
        settleStoppedPoints();
    else
        queueDispatch();
}

void MasterStationPointMatchEngine::onUpdateFinished(
    quint64 requestId, PointMatchTransport::UpdateResult outcome)
{
    if (!m_running || !requestId || requestId != m_pendingRequest)
        return;
    m_completing = true;
    m_pendingRequest = 0;
    auto &result = m_currentPoint.result;
    switch (outcome) {
    case PointMatchTransport::UpdateResult::Updated:
        result.status = QStringLiteral("UPDATED");
        result.reason = QStringLiteral("P6 模型已更新并提交 Report 处理（客户端需启用 RptEna）");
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
    m_completing = false;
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

QVector<MasterStationRoute> MasterStationPointMatchEngine::findRoutes(quint32 ioa,
                                                                      int pointType) const
{
    return m_mappingIndex.value(mappingKey(ioa, pointType));
}

quint64 MasterStationPointMatchEngine::mappingKey(quint32 ioa, int pointType)
{
    return (static_cast<quint64>(static_cast<quint32>(pointType)) << 32) | ioa;
}
