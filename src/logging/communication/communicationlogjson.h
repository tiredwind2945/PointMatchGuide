#pragma once

#include "logging/communication/communicationlogrecords.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

// 通信日志记录的 JSON 映射只在这里维护一份：按需导出、现场快照和连续录制
// 使用同一组字段与 64 位序号字符串化规则，避免两处格式漂移。
namespace CommunicationLogJson {

inline QString timestamp(const QDateTime &utc)
{
    return utc.isValid() ? utc.toUTC().toString(Qt::ISODateWithMs) : QString();
}

inline QJsonObject fieldJson(const ProtocolFieldRecord &field)
{
    return {{QStringLiteral("name"), field.name},
            {QStringLiteral("value"), field.value},
            {QStringLiteral("description"), field.description},
            {QStringLiteral("depth"), field.depth},
            {QStringLiteral("byteOffset"), field.byteOffset},
            {QStringLiteral("byteLength"), field.byteLength},
            {QStringLiteral("valid"), field.valid}};
}

inline QJsonObject eventJson(const CommunicationEventRecord &record)
{
    QJsonArray relatedFrames;
    for (quint64 sequence : record.relatedFrameIds)
        relatedFrames.append(QString::number(sequence));
    return {{QStringLiteral("sequence"), QString::number(record.sequence)},
            {QStringLiteral("observedAtUtc"), timestamp(record.observedAtUtc)},
            {QStringLiteral("monotonicOffsetUs"), QString::number(record.monotonicOffsetUs)},
            {QStringLiteral("timestampSource"), record.timestampSource},
            {QStringLiteral("monotonicSource"), record.monotonicSource},
            {QStringLiteral("monotonicClock"), record.monotonicClock},
            {QStringLiteral("protocol"), record.protocol},
            {QStringLiteral("channelId"), record.channelId},
            {QStringLiteral("sessionId"), record.sessionId},
            {QStringLiteral("localEndpoint"), record.localEndpoint},
            {QStringLiteral("remoteEndpoint"), record.remoteEndpoint},
            {QStringLiteral("severity"), record.severity},
            {QStringLiteral("categoryKey"), record.categoryKey},
            {QStringLiteral("categoryLabel"), record.categoryLabel},
            {QStringLiteral("summary"), record.summary},
            {QStringLiteral("detail"), record.detail},
            {QStringLiteral("sourceText"), record.sourceText},
            {QStringLiteral("correlationId"), record.correlationId},
            {QStringLiteral("relatedFrameIds"), relatedFrames},
            {QStringLiteral("metadata"), QJsonObject::fromVariantMap(record.metadata)}};
}

inline QJsonObject frameJson(const ProtocolFrameRecord &record)
{
    QJsonArray fields;
    for (const ProtocolFieldRecord &field : record.fields)
        fields.append(fieldJson(field));
    return {{QStringLiteral("sequence"), QString::number(record.sequence)},
            {QStringLiteral("observedAtUtc"), timestamp(record.observedAtUtc)},
            {QStringLiteral("monotonicOffsetUs"), QString::number(record.monotonicOffsetUs)},
            {QStringLiteral("timestampSource"), record.timestampSource},
            {QStringLiteral("monotonicSource"), record.monotonicSource},
            {QStringLiteral("monotonicClock"), record.monotonicClock},
            {QStringLiteral("protocol"), record.protocol},
            {QStringLiteral("channelId"), record.channelId},
            {QStringLiteral("sessionId"), record.sessionId},
            {QStringLiteral("localEndpoint"), record.localEndpoint},
            {QStringLiteral("remoteEndpoint"), record.remoteEndpoint},
            {QStringLiteral("direction"), record.direction},
            {QStringLiteral("layerKey"), record.layerKey},
            {QStringLiteral("layerLabel"), record.layerLabel},
            {QStringLiteral("functionKey"), record.functionKey},
            {QStringLiteral("functionLabel"), record.functionLabel},
            {QStringLiteral("summary"), record.summary},
            {QStringLiteral("originalByteCount"), record.originalByteCount},
            {QStringLiteral("rawHex"), QString::fromLatin1(record.rawBytes.toHex(' ').toUpper())},
            {QStringLiteral("fullDataAvailable"), record.fullDataAvailable},
            {QStringLiteral("captureLinkType"), record.captureLinkType},
            {QStringLiteral("correlationId"), record.correlationId},
            {QStringLiteral("parseState"), record.parseState},
            {QStringLiteral("parseError"), record.parseError},
            {QStringLiteral("fields"), fields},
            {QStringLiteral("metadata"), QJsonObject::fromVariantMap(record.metadata)}};
}

/// 录制文件的一行：用 kind 区分事件与报文，记录体与导出 JSON 完全一致。
inline QByteArray line(const CommunicationEventRecord &record)
{
    const QJsonObject object{{QStringLiteral("kind"), QStringLiteral("event")},
                             {QStringLiteral("record"), eventJson(record)}};
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}

inline QByteArray line(const ProtocolFrameRecord &record)
{
    const QJsonObject object{{QStringLiteral("kind"), QStringLiteral("frame")},
                             {QStringLiteral("record"), frameJson(record)}};
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}

}
