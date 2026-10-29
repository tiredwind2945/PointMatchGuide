#pragma once

#include "logging/communication/communicationlogrecords.h"

#include <QByteArray>
#include <QChar>
#include <QLatin1Char>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QVector>

// 通信日志内部使用的纯文本格式化助手：模型搜索、剪贴板复制与详情共用，
// 不含用户可翻译文案，不进入 QML 类型注册。
namespace CommunicationLogText {

inline QString metadataValueText(const QVariant &value)
{
    const QJsonValue json = QJsonValue::fromVariant(value);
    if (json.isObject())
        return QString::fromUtf8(QJsonDocument(json.toObject()).toJson(QJsonDocument::Indented)).trimmed();
    if (json.isArray())
        return QString::fromUtf8(QJsonDocument(json.toArray()).toJson(QJsonDocument::Indented)).trimmed();
    return value.toString();
}

inline QString frameHexText(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toHex(' ').toUpper());
}

inline QString frameAsciiText(const QByteArray &bytes)
{
    QString ascii;
    ascii.reserve(bytes.size());
    for (char byte : bytes) {
        const uchar value = uchar(byte);
        ascii += value >= 0x20 && value <= 0x7e ? QChar(value) : QLatin1Char('.');
    }
    return ascii;
}

inline QString combinedEventCopyText(const QVector<CommunicationEventRecord> &records)
{
    QStringList lines;
    for (const auto &record : records) {
        lines.append(QStringLiteral("[%1] [%2] [%3/%4] %5")
                         .arg(record.observedAtUtc.toLocalTime().toString(Qt::ISODateWithMs),
                              record.severity, record.channelId, record.sessionId,
                              record.summary));
    }
    return lines.join(QLatin1Char('\n'));
}

inline QString combinedFrameCopyText(const QVector<ProtocolFrameRecord> &records)
{
    QStringList lines;
    for (const auto &record : records) {
        lines.append(QStringLiteral("[%1] [%2] [%3/%4] %5  %6")
                         .arg(record.observedAtUtc.toLocalTime().toString(Qt::ISODateWithMs),
                              record.direction, record.channelId, record.sessionId,
                              record.functionLabel, frameHexText(record.rawBytes)));
    }
    return lines.join(QLatin1Char('\n'));
}

inline QString completeEventCopyText(const CommunicationEventRecord &record)
{
    QJsonArray related;
    for (quint64 sequence : record.relatedFrameIds)
        related.append(QString::number(sequence));
    const QJsonObject details{
        {QStringLiteral("sequence"), QString::number(record.sequence)},
        {QStringLiteral("observedAtUtc"), record.observedAtUtc.toUTC().toString(Qt::ISODateWithMs)},
        {QStringLiteral("monotonicOffsetUs"), QString::number(record.monotonicOffsetUs)},
        {QStringLiteral("timestampSource"), record.timestampSource},
        {QStringLiteral("monotonicSource"), record.monotonicSource},
        {QStringLiteral("monotonicClock"), record.monotonicClock},
        {QStringLiteral("protocol"), record.protocol}, {QStringLiteral("channelId"), record.channelId},
        {QStringLiteral("sessionId"), record.sessionId}, {QStringLiteral("localEndpoint"), record.localEndpoint},
        {QStringLiteral("remoteEndpoint"), record.remoteEndpoint}, {QStringLiteral("severity"), record.severity},
        {QStringLiteral("categoryKey"), record.categoryKey}, {QStringLiteral("categoryLabel"), record.categoryLabel},
        {QStringLiteral("summary"), record.summary}, {QStringLiteral("detail"), record.detail},
        {QStringLiteral("sourceText"), record.sourceText}, {QStringLiteral("correlationId"), record.correlationId},
        {QStringLiteral("relatedFrameIds"), related},
        {QStringLiteral("metadata"), QJsonObject::fromVariantMap(record.metadata)}};
    return QString::fromUtf8(QJsonDocument(details).toJson(QJsonDocument::Indented));
}
}
