#include "projectdata/pointtypes.h"
#include "masterstationpointmatchengine.h"

#include "pointmatch/common/core/pointmatchtransport.h"
#include "masterstationmappingpolicy.h"

#include <QtMath>

MasterStationPointMatchEngine::MasterStationPointMatchEngine(PointMatchTransport *transport,
                                               QObject *parent)
    : QObject(parent), m_transport(transport)
{
    Q_ASSERT(m_transport);
    connect(m_transport, &PointMatchTransport::yxReceived,
            this, &MasterStationPointMatchEngine::processYX);
    connect(m_transport, &PointMatchTransport::ycReceived,
            this, &MasterStationPointMatchEngine::processYC);
    connect(m_transport, &PointMatchTransport::initializationComplete, this, [this]() {
        // 标志帧只对当前等待中的运行生效；启动前、停止后及重复标志均忽略。
        if (!m_running || !m_waitingInitialization)
            return;
        m_waitingInitialization = false;
        emit stateChanged(QStringLiteral("运行中"));
    });
    connect(m_transport, &PointMatchTransport::channelStateChanged, this, [this]() {
        if (m_running && (!m_transport->is104Connected()
                          || !m_transport->is61850ServerRunning()
                          || !m_transport->hasRequiredReportReceivers())) {
            stop();
            emit stateChanged(QStringLiteral("已停止（通道断开）"));
        }
    });
}

void MasterStationPointMatchEngine::setMappings(const QVector<PointMappingRecord> &mappings)
{
    m_mappingIndex.clear();
    m_validMappingCount = 0;
    for (const PointMappingRecord &mapping : mappings) {
        if (!isExecutable(mapping))
            continue;
        // 104 报文 IOA 以 RCD 点号为准；遥测按统一规则补 0x4000 段偏移。
        const int rcdIoa = normalize104Ioa(mapping.rcdPointType, mapping.rcdPointNo);
        m_mappingIndex[mappingKey(static_cast<quint32>(rcdIoa),
                                  mapping.rcdPointType)].append(mapping);
    }
    // 只有 RCD 类型+IOA 键唯一的映射才是真正可执行点；若全部重复，禁止启动，
    // 避免进入运行态后每个点才逐一报“映射歧义”。
    for (auto it = m_mappingIndex.cbegin(); it != m_mappingIndex.cend(); ++it)
        if (it.value().size() == 1)
            ++m_validMappingCount;
}

bool MasterStationPointMatchEngine::start(QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (m_validMappingCount <= 0)
        return fail(QStringLiteral("当前工程没有可执行的三表映射"));
    if (!m_transport->is104Connected())
        return fail(QStringLiteral("104 接收通道未连接"));
    if (!m_transport->is61850ServerRunning())
        return fail(QStringLiteral("61850 服务未启动"));
    if (!m_transport->hasRequiredReportReceivers())
        return fail(QStringLiteral("远动机/网关机未接入 61850 服务（尚无已连接的 Client）"));

    m_running = true;
    m_paused = false;
    m_waitingInitialization = true;
    emit stateChanged(QStringLiteral("等待104初始化完成"));
    return true;
}

void MasterStationPointMatchEngine::pause()
{
    if (!m_running || m_paused || m_waitingInitialization)
        return;
    m_paused = true;
    emit stateChanged(QStringLiteral("已暂停"));
}

void MasterStationPointMatchEngine::resume()
{
    if (!m_running || !m_paused)
        return;
    m_paused = false;
    emit stateChanged(QStringLiteral("运行中"));
}

void MasterStationPointMatchEngine::stop()
{
    if (!m_running && !m_paused)
        return;
    m_running = false;
    m_paused = false;
    m_waitingInitialization = false;
    emit stateChanged(QStringLiteral("已停止"));
}

void MasterStationPointMatchEngine::processYX(quint32 ioa, bool value, quint8 quality,
                                       const QDateTime &timestamp)
{
    if (!m_running)
        return;
    // 初始化数据仍由 104 模型正常接收和展示，但不得进入自动对点结果或 61850 转发。
    if (m_waitingInitialization)
        return;
    if (m_paused) {
        const auto pausedMappings = findMappings(ioa, PointType::YX);
        if (pausedMappings.size() == 1)
            emitMappedRejected(pausedMappings.first(), ioa, PointType::YX,
                               value ? QStringLiteral("1") : QStringLiteral("0"),
                               quality, timestamp, QStringLiteral("PAUSED"),
                               QStringLiteral("暂停期间收到，未转发"));
        else
            emitRejected(ioa, PointType::YX, value ? QStringLiteral("1") : QStringLiteral("0"),
                         quality, timestamp, QStringLiteral("PAUSED"),
                         QStringLiteral("暂停期间收到，未转发"));
        return;
    }

    const QVector<PointMappingRecord> mappings = findMappings(ioa, PointType::YX);
    if (mappings.isEmpty()) {
        emitRejected(ioa, PointType::YX, value ? QStringLiteral("1") : QStringLiteral("0"),
                     quality, timestamp, QStringLiteral("UNMAPPED"),
                     QStringLiteral("未找到唯一三表映射"));
        return;
    }
    if (mappings.size() != 1) {
        emitRejected(ioa, PointType::YX, value ? QStringLiteral("1") : QStringLiteral("0"),
                     quality, timestamp, QStringLiteral("AMBIGUOUS"),
                     QStringLiteral("同一 IOA 存在多个可执行映射"));
        return;
    }

    const PointMappingRecord &mapping = mappings.first();
    // 远动机/网关机全部断开时不得谎报“模型已更新”：模型写入无人订阅，
    // 单独给出原因，便于与 Reference/类型问题区分。
    if (!m_transport->hasRequiredReportReceivers()) {
        emitMappedRejected(mapping, ioa, PointType::YX,
                           value ? QStringLiteral("1") : QStringLiteral("0"),
                           quality, timestamp, QStringLiteral("SEND_FAILED"),
                           QStringLiteral("尚无接入的 61850 Client，无法转发"));
        return;
    }
    if (!m_transport->is61850PointReady(mapping.scdReference, PointType::YX)) {
        emitMappedRejected(mapping, ioa, PointType::YX,
                           value ? QStringLiteral("1") : QStringLiteral("0"),
                           quality, timestamp, QStringLiteral("SEND_FAILED"),
                           QStringLiteral("目标 IED 未接入或 Reference/类型不可用"));
        return;
    }
    MasterStationPointMatchResult result;
    result.sequence = ++m_sequence;
    result.mappingId = mapping.id;
    result.ioa = ioa;
    result.pointType = PointType::YX;
    result.pointName = mapping.masterPointName;
    result.iedName = mapping.iedName;
    result.reference = mapping.scdReference;
    result.receivedValue = value ? QStringLiteral("1") : QStringLiteral("0");
    result.convertedValue = result.receivedValue;
    result.quality = quality;
    result.timestamp = timestamp.isValid() ? timestamp : QDateTime::currentDateTime();
    // IEC 104 QDS 的 IV/NT/SB/BL 任一置位均不能伪装为 GOOD；
    // 当前 61850 适配层以 bit5 表示 BAD。
    const quint8 targetQuality = (quality & 0xF0) != 0 ? 0x20 : 0;
    const bool sent = m_transport->simulateYX(mapping.scdReference, value,
                                               targetQuality, result.timestamp);
    result.status = sent ? QStringLiteral("UPDATED") : QStringLiteral("SEND_FAILED");
    result.reason = sent ? QStringLiteral("P6 模型已更新并触发 Report（客户端需启用 RptEna）")
                         : QStringLiteral("P6 模型更新或 Report 触发失败");
    emit pointProcessed(result);
}

void MasterStationPointMatchEngine::processYC(quint32 ioa, float value, quint8 quality,
                                       const QDateTime &timestamp)
{
    if (!m_running)
        return;
    if (m_waitingInitialization)
        return;
    if (m_paused) {
        const auto pausedMappings = findMappings(ioa, PointType::YC);
        if (pausedMappings.size() == 1)
            emitMappedRejected(pausedMappings.first(), ioa, PointType::YC,
                               QString::number(value, 'g', 8), quality, timestamp,
                               QStringLiteral("PAUSED"),
                               QStringLiteral("暂停期间收到，未转发"));
        else
            emitRejected(ioa, PointType::YC, QString::number(value, 'g', 8), quality,
                         timestamp, QStringLiteral("PAUSED"),
                         QStringLiteral("暂停期间收到，未转发"));
        return;
    }
    if (!qIsFinite(value)) {
        emitRejected(ioa, PointType::YC, QString::number(value), quality, timestamp,
                     QStringLiteral("INVALID_VALUE"), QStringLiteral("遥测值不是有限数"));
        return;
    }

    const QVector<PointMappingRecord> mappings = findMappings(ioa, PointType::YC);
    if (mappings.isEmpty()) {
        emitRejected(ioa, PointType::YC, QString::number(value, 'g', 8), quality,
                     timestamp, QStringLiteral("UNMAPPED"),
                     QStringLiteral("未找到唯一三表映射"));
        return;
    }
    if (mappings.size() != 1) {
        emitRejected(ioa, PointType::YC, QString::number(value, 'g', 8), quality,
                     timestamp, QStringLiteral("AMBIGUOUS"),
                     QStringLiteral("同一 IOA 存在多个可执行映射"));
        return;
    }

    const PointMappingRecord &mapping = mappings.first();
    // 与遥信一致：远动机未接入时不得更新模型并谎报成功。
    if (!m_transport->hasRequiredReportReceivers()) {
        emitMappedRejected(mapping, ioa, PointType::YC, QString::number(value, 'g', 8),
                           quality, timestamp, QStringLiteral("SEND_FAILED"),
                           QStringLiteral("尚无接入的 61850 Client，无法转发"));
        return;
    }
    if (!m_transport->is61850PointReady(mapping.scdReference, PointType::YC)) {
        emitMappedRejected(mapping, ioa, PointType::YC, QString::number(value, 'g', 8),
                           quality, timestamp, QStringLiteral("SEND_FAILED"),
                           QStringLiteral("目标 IED 未接入或 Reference/类型不可用"));
        return;
    }
    // masterRatio 的统一语义为“一次值/二次值”；104 接收的是一次值，
    // 模拟 IED 模型需要写入二次值。
    const double converted = static_cast<double>(value) / mapping.masterRatio;
    if (!qIsFinite(converted)) {
        emitMappedRejected(mapping, ioa, PointType::YC, QString::number(value, 'g', 8),
                           quality, timestamp, QStringLiteral("INVALID_VALUE"),
                           QStringLiteral("遥测换算结果不是有限数"));
        return;
    }
    MasterStationPointMatchResult result;
    result.sequence = ++m_sequence;
    result.mappingId = mapping.id;
    result.ioa = ioa;
    result.pointType = PointType::YC;
    result.pointName = mapping.masterPointName;
    result.iedName = mapping.iedName;
    result.reference = mapping.scdReference;
    result.receivedValue = QString::number(value, 'g', 8);
    result.convertedValue = QString::number(converted, 'g', 12);
    result.quality = quality;
    result.timestamp = timestamp.isValid() ? timestamp : QDateTime::currentDateTime();
    const quint8 targetQuality = (quality & 0xF0) != 0 ? 0x20 : 0;
    const bool sent = m_transport->simulateYC(mapping.scdReference, converted,
                                               targetQuality, result.timestamp);
    result.status = sent ? QStringLiteral("UPDATED") : QStringLiteral("SEND_FAILED");
    result.reason = sent ? QStringLiteral("P6 模型已更新并触发 Report（客户端需启用 RptEna）")
                         : QStringLiteral("P6 模型更新或 Report 触发失败");
    emit pointProcessed(result);
}

QVector<PointMappingRecord> MasterStationPointMatchEngine::findMappings(quint32 ioa,
                                                                 int pointType) const
{
    return m_mappingIndex.value(mappingKey(ioa, pointType));
}

void MasterStationPointMatchEngine::emitRejected(quint32 ioa, int pointType,
                                          const QString &value, quint8 quality,
                                          const QDateTime &timestamp,
                                          const QString &status, const QString &reason)
{
    MasterStationPointMatchResult result;
    result.sequence = ++m_sequence;
    result.ioa = ioa;
    result.pointType = pointType;
    result.receivedValue = value;
    result.quality = quality;
    result.timestamp = timestamp.isValid() ? timestamp : QDateTime::currentDateTime();
    result.status = status;
    result.reason = reason;
    emit pointProcessed(result);
}

void MasterStationPointMatchEngine::emitMappedRejected(const PointMappingRecord &mapping,
                                                 quint32 ioa, int pointType,
                                                 const QString &value, quint8 quality,
                                                 const QDateTime &timestamp,
                                                 const QString &status,
                                                 const QString &reason)
{
    MasterStationPointMatchResult result;
    result.sequence = ++m_sequence;
    result.mappingId = mapping.id;
    result.ioa = ioa;
    result.pointType = pointType;
    result.pointName = mapping.masterPointName;
    result.iedName = mapping.iedName;
    result.reference = mapping.scdReference;
    result.receivedValue = value;
    result.quality = quality;
    result.timestamp = timestamp.isValid() ? timestamp : QDateTime::currentDateTime();
    result.status = status;
    result.reason = reason;
    emit pointProcessed(result);
}

quint64 MasterStationPointMatchEngine::mappingKey(quint32 ioa, int pointType)
{
    return (static_cast<quint64>(static_cast<quint32>(pointType)) << 32) | ioa;
}

bool MasterStationPointMatchEngine::isExecutable(const PointMappingRecord &mapping) const
{
    return isMasterStationMappingExecutable(mapping, m_transport->commonAddress());
}
