#include "formalpointmatchengine.h"

#include "pointmatchtransport.h"

#include <QtMath>

FormalPointMatchEngine::FormalPointMatchEngine(PointMatchTransport *transport,
                                               QObject *parent)
    : QObject(parent), m_transport(transport)
{
    Q_ASSERT(m_transport);
    connect(m_transport, &PointMatchTransport::yxReceived,
            this, &FormalPointMatchEngine::processYX);
    connect(m_transport, &PointMatchTransport::ycReceived,
            this, &FormalPointMatchEngine::processYC);
    connect(m_transport, &PointMatchTransport::channelStateChanged, this, [this]() {
        if (m_running && (!m_transport->is104Connected()
                          || !m_transport->is61850ServerRunning()
                          || m_transport->clientCount() <= 0)) {
            stop();
            emit stateChanged(QStringLiteral("已停止（通道断开）"));
        }
    });
}

void FormalPointMatchEngine::setMappings(const QVector<PointMappingRecord> &mappings)
{
    m_mappingIndex.clear();
    m_validMappingCount = 0;
    for (const PointMappingRecord &mapping : mappings) {
        if (!isExecutable(mapping))
            continue;
        if (mapping.masterAsdu > 0 && mapping.masterAsdu != m_transport->commonAddress())
            continue;
        m_mappingIndex[mappingKey(static_cast<quint32>(mapping.masterIoa),
                                  mapping.masterPointType)].append(mapping);
    }
    // 只有键唯一的映射才是真正可执行点；若全部都是重复 IOA，禁止启动，
    // 避免进入运行态后每个点才逐一报“映射歧义”。
    for (auto it = m_mappingIndex.cbegin(); it != m_mappingIndex.cend(); ++it)
        if (it.value().size() == 1)
            ++m_validMappingCount;
}

bool FormalPointMatchEngine::start(QString *error)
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
    if (m_transport->clientCount() <= 0)
        return fail(QStringLiteral("通信网关机/远动机尚未接入 61850 服务"));

    m_running = true;
    m_paused = false;
    emit stateChanged(QStringLiteral("运行中"));
    return true;
}

void FormalPointMatchEngine::pause()
{
    if (!m_running || m_paused)
        return;
    m_paused = true;
    emit stateChanged(QStringLiteral("已暂停"));
}

void FormalPointMatchEngine::resume()
{
    if (!m_running || !m_paused)
        return;
    m_paused = false;
    emit stateChanged(QStringLiteral("运行中"));
}

void FormalPointMatchEngine::stop()
{
    if (!m_running && !m_paused)
        return;
    m_running = false;
    m_paused = false;
    emit stateChanged(QStringLiteral("已停止"));
}

void FormalPointMatchEngine::processYX(quint32 ioa, bool value, quint8 quality,
                                       const QDateTime &timestamp)
{
    if (!m_running)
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
    if (m_transport->clientCount() <= 0) {
        emitMappedRejected(mapping, ioa, PointType::YX,
                           value ? QStringLiteral("1") : QStringLiteral("0"),
                           quality, timestamp, QStringLiteral("SEND_FAILED"),
                           QStringLiteral("通信网关机/远动机未接入 61850 服务"));
        return;
    }
    if (!m_transport->is61850PointReady(mapping.scdReference, PointType::YX)) {
        emitMappedRejected(mapping, ioa, PointType::YX,
                           value ? QStringLiteral("1") : QStringLiteral("0"),
                           quality, timestamp, QStringLiteral("SEND_FAILED"),
                           QStringLiteral("目标 IED 未接入或 Reference/类型不可用"));
        return;
    }
    FormalPointMatchResult result;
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
    result.reason = sent ? QStringLiteral("61850 模型已更新")
                         : QStringLiteral("61850 模型更新失败");
    emit pointProcessed(result);
}

void FormalPointMatchEngine::processYC(quint32 ioa, float value, quint8 quality,
                                       const QDateTime &timestamp)
{
    if (!m_running)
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
    if (m_transport->clientCount() <= 0) {
        emitMappedRejected(mapping, ioa, PointType::YC, QString::number(value, 'g', 8),
                           quality, timestamp, QStringLiteral("SEND_FAILED"),
                           QStringLiteral("通信网关机/远动机未接入 61850 服务"));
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
    FormalPointMatchResult result;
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
    result.reason = sent ? QStringLiteral("61850 模型已更新")
                         : QStringLiteral("61850 模型更新失败");
    emit pointProcessed(result);
}

QVector<PointMappingRecord> FormalPointMatchEngine::findMappings(quint32 ioa,
                                                                 int pointType) const
{
    return m_mappingIndex.value(mappingKey(ioa, pointType));
}

void FormalPointMatchEngine::emitRejected(quint32 ioa, int pointType,
                                          const QString &value, quint8 quality,
                                          const QDateTime &timestamp,
                                          const QString &status, const QString &reason)
{
    FormalPointMatchResult result;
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

void FormalPointMatchEngine::emitMappedRejected(const PointMappingRecord &mapping,
                                                 quint32 ioa, int pointType,
                                                 const QString &value, quint8 quality,
                                                 const QDateTime &timestamp,
                                                 const QString &status,
                                                 const QString &reason)
{
    FormalPointMatchResult result;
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

quint64 FormalPointMatchEngine::mappingKey(quint32 ioa, int pointType)
{
    return (static_cast<quint64>(static_cast<quint32>(pointType)) << 32) | ioa;
}

bool FormalPointMatchEngine::isExecutable(const PointMappingRecord &mapping)
{
    return mapping.id > 0 && mapping.masterPointId > 0 && mapping.rcdPointId > 0
        && mapping.scdPointId > 0 && mapping.masterIoa > 0
        && !mapping.scdReference.trimmed().isEmpty()
        && (mapping.masterPointType == PointType::YX
            || mapping.masterPointType == PointType::YC)
        && mapping.scdPointType == mapping.masterPointType
        && (mapping.masterPointType != PointType::YC
            || (qIsFinite(mapping.masterRatio) && mapping.masterRatio > 0.0))
        && (mapping.mappingStatus.compare(QStringLiteral("AUTO"), Qt::CaseInsensitive) == 0
            || mapping.mappingStatus.compare(QStringLiteral("MANUAL"), Qt::CaseInsensitive) == 0
            || mapping.mappingStatus.compare(QStringLiteral("VALID"), Qt::CaseInsensitive) == 0
            || mapping.mappingStatus.compare(QStringLiteral("PASS"), Qt::CaseInsensitive) == 0);
}
