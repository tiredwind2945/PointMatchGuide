#include "logging/communication/communicationlogexporter.h"

#include "logging/communication/communicationlogjson.h"

#include <QDataStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

namespace {
void setError(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
}

// 只负责写盘：错误一律使用系统返回文本（可能为空），由调用方决定如何呈现，
// 因此可以在后台线程调用而不依赖 GUI 线程的翻译器状态。
bool writeBytesToFile(const QString &path, const QByteArray &bytes, QString *errorMessage)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(errorMessage, file.errorString());
        return false;
    }
    if (file.write(bytes) != bytes.size()) {
        setError(errorMessage, file.errorString());
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        setError(errorMessage, file.errorString());
        return false;
    }
    if (errorMessage)
        errorMessage->clear();
    return true;
}

// 记录到 JSON 的字段映射由 communicationlogjson.h 统一维护，导出与连续录制共用。
using CommunicationLogJson::eventJson;
using CommunicationLogJson::fieldJson;
using CommunicationLogJson::frameJson;
using CommunicationLogJson::timestamp;

bool validateCaptureRecords(const QVector<ProtocolFrameRecord> &records,
                            bool requireSingleLinkType, QString *errorMessage)
{
    if (records.isEmpty()) {
        setError(errorMessage, CommunicationLogExporter::tr("当前筛选结果没有可导出的报文"));
        return false;
    }
    int linkType = -1;
    for (const ProtocolFrameRecord &record : records) {
        if (!record.fullDataAvailable || record.rawBytes.isEmpty()) {
            setError(errorMessage,
                     CommunicationLogExporter::tr("序号 %1 没有完整原始帧，不能导出抓包文件")
                         .arg(record.sequence));
            return false;
        }
        if (record.captureLinkType < 0 || record.captureLinkType > 0xffff) {
            setError(errorMessage,
                     CommunicationLogExporter::tr("序号 %1 未提供有效的抓包链路类型")
                         .arg(record.sequence));
            return false;
        }
        if (linkType < 0)
            linkType = record.captureLinkType;
        if (requireSingleLinkType && record.captureLinkType != linkType) {
            setError(errorMessage,
                     CommunicationLogExporter::tr("PCAP 不支持混合链路类型，请改用 PCAPNG"));
            return false;
        }
    }
    return true;
}

QByteArray pcapBytes(const QVector<ProtocolFrameRecord> &records)
{
    QByteArray output;
    QDataStream stream(&output, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint32(0xa1b2c3d4) << quint16(2) << quint16(4)
           << qint32(0) << quint32(0) << quint32(1024 * 1024)
           << quint32(records.first().captureLinkType);
    for (const ProtocolFrameRecord &record : records) {
        const qint64 milliseconds = record.observedAtUtc.isValid()
            ? record.observedAtUtc.toMSecsSinceEpoch() : 0;
        const quint32 seconds = quint32(qMax<qint64>(0, milliseconds / 1000));
        const quint32 microseconds = quint32(qMax<qint64>(0, milliseconds % 1000) * 1000);
        const quint32 captured = quint32(record.rawBytes.size());
        const quint32 original = quint32(qMax(record.originalByteCount,
                                              record.rawBytes.size()));
        stream << seconds << microseconds << captured << original;
        stream.writeRawData(record.rawBytes.constData(), record.rawBytes.size());
    }
    return output;
}

void appendPcapNgBlock(QByteArray &output, quint32 type, const QByteArray &body)
{
    QByteArray padded = body;
    while ((padded.size() % 4) != 0)
        padded.append('\0');
    QDataStream stream(&output, QIODevice::Append);
    stream.setByteOrder(QDataStream::LittleEndian);
    const quint32 totalLength = quint32(12 + padded.size());
    stream << type << totalLength;
    stream.writeRawData(padded.constData(), padded.size());
    stream << totalLength;
}

QByteArray pcapNgBytes(const QVector<ProtocolFrameRecord> &records)
{
    QByteArray output;
    QByteArray sectionBody;
    QDataStream section(&sectionBody, QIODevice::WriteOnly);
    section.setByteOrder(QDataStream::LittleEndian);
    section << quint32(0x1a2b3c4d) << quint16(1) << quint16(0) << qint64(-1);
    appendPcapNgBlock(output, 0x0a0d0d0a, sectionBody);

    QHash<int, quint32> interfaces;
    for (const ProtocolFrameRecord &record : records) {
        if (interfaces.contains(record.captureLinkType))
            continue;
        const quint32 interfaceId = quint32(interfaces.size());
        interfaces.insert(record.captureLinkType, interfaceId);
        QByteArray interfaceBody;
        QDataStream descriptor(&interfaceBody, QIODevice::WriteOnly);
        descriptor.setByteOrder(QDataStream::LittleEndian);
        descriptor << quint16(record.captureLinkType) << quint16(0)
                   << quint32(1024 * 1024);
        appendPcapNgBlock(output, 1, interfaceBody);
    }

    for (const ProtocolFrameRecord &record : records) {
        const quint64 timestampUs = record.observedAtUtc.isValid()
            ? quint64(qMax<qint64>(0, record.observedAtUtc.toMSecsSinceEpoch())) * 1000
            : 0;
        QByteArray packetBody;
        QDataStream packet(&packetBody, QIODevice::WriteOnly);
        packet.setByteOrder(QDataStream::LittleEndian);
        packet << interfaces.value(record.captureLinkType)
               << quint32(timestampUs >> 32) << quint32(timestampUs & 0xffffffffu)
               << quint32(record.rawBytes.size())
               << quint32(qMax(record.originalByteCount, record.rawBytes.size()));
        packet.writeRawData(record.rawBytes.constData(), record.rawBytes.size());
        appendPcapNgBlock(output, 6, packetBody);
    }
    return output;
}
}

bool CommunicationLogExporter::validateEvents(
    const QVector<CommunicationEventRecord> &records, const QString &path,
    Format format, QString *errorMessage)
{
    if (path.trimmed().isEmpty()) {
        setError(errorMessage, tr("导出路径为空"));
        return false;
    }
    if (format == Format::Pcap || format == Format::PcapNg) {
        setError(errorMessage, tr("通信事件不支持导出为抓包格式"));
        return false;
    }
    if (records.isEmpty()) {
        setError(errorMessage, tr("当前筛选结果没有可导出的通信事件"));
        return false;
    }
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool CommunicationLogExporter::validateFrames(
    const QVector<ProtocolFrameRecord> &records, const QString &path,
    Format format, QString *errorMessage)
{
    if (path.trimmed().isEmpty()) {
        setError(errorMessage, tr("导出路径为空"));
        return false;
    }
    if (format == Format::Pcap)
        return validateCaptureRecords(records, true, errorMessage);
    if (format == Format::PcapNg)
        return validateCaptureRecords(records, false, errorMessage);
    if (records.isEmpty()) {
        setError(errorMessage, tr("当前筛选结果没有可导出的报文"));
        return false;
    }
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool CommunicationLogExporter::writeEvents(
    const QVector<CommunicationEventRecord> &records, const QString &path,
    Format format, QString *errorMessage)
{
    if (format == Format::Json) {
        QJsonArray array;
        for (const CommunicationEventRecord &record : records)
            array.append(eventJson(record));
        return writeBytesToFile(path, QJsonDocument(array).toJson(QJsonDocument::Indented),
                                errorMessage);
    }
    QByteArray output;
    for (const CommunicationEventRecord &record : records) {
        output += QStringLiteral("[%1] [%2] [%3/%4] %5")
                      .arg(timestamp(record.observedAtUtc), record.severity,
                           record.channelId, record.sessionId, record.summary)
                      .toUtf8();
        if (!record.detail.isEmpty())
            output += QStringLiteral(" — %1").arg(record.detail).toUtf8();
        output += '\n';
    }
    return writeBytesToFile(path, output, errorMessage);
}

bool CommunicationLogExporter::writeSnapshot(const CommunicationLogSnapshot &snapshot,
                                             const QString &path, Format format,
                                             QString *errorMessage)
{
    if (format == Format::Pcap || format == Format::PcapNg)
        return writeFrames(snapshot.frames, path, format, errorMessage);

    QJsonArray events, frames;
    for (const auto &event : snapshot.events)
        events.append(eventJson(event));
    for (const auto &frame : snapshot.frames)
        frames.append(frameJson(frame));
    QJsonObject context = QJsonObject::fromVariantMap(snapshot.context);
    const auto range = [](const auto &records) {
        quint64 first = 0, last = 0;
        for (const auto &record : records) {
            if (!first || record.sequence < first)
                first = record.sequence;
            last = qMax(last, record.sequence);
        }
        return QJsonObject{{QStringLiteral("count"), records.size()},
                           {QStringLiteral("firstSequence"), QString::number(first)},
                           {QStringLiteral("lastSequence"), QString::number(last)}};
    };
    context.insert(QStringLiteral("exportedEvents"), range(snapshot.events));
    context.insert(QStringLiteral("exportedFrames"), range(snapshot.frames));
    const QJsonObject document{
        {QStringLiteral("schema"), QStringLiteral("powercomm.communication-log")},
        {QStringLiteral("version"), 2}, {QStringLiteral("kind"), snapshot.kind},
        {QStringLiteral("context"), context},
        {QStringLiteral("events"), events}, {QStringLiteral("frames"), frames}};
    if (format == Format::Json)
        return writeBytesToFile(path, QJsonDocument(document).toJson(QJsonDocument::Indented), errorMessage);

    // TXT 保留可读摘要，同时附完整结构化记录，交接时不丢失端点、关联和时间来源。
    QByteArray output = "# PowerComm communication log v2\n# kind: " + snapshot.kind.toUtf8()
        + "\n# context: " + QJsonDocument(context).toJson(QJsonDocument::Compact) + '\n';
    for (const auto &event : snapshot.events) {
        output += QStringLiteral("[%1] [%2] [%3/%4] %5\n")
            .arg(timestamp(event.observedAtUtc), event.severity, event.channelId, event.sessionId, event.summary).toUtf8();
        output += QJsonDocument(eventJson(event)).toJson(QJsonDocument::Indented);
    }
    for (const auto &frame : snapshot.frames) {
        output += QStringLiteral("[%1] [%2] [%3/%4] %5\n")
            .arg(timestamp(frame.observedAtUtc), frame.direction, frame.channelId, frame.sessionId, frame.functionLabel).toUtf8();
        output += QJsonDocument(frameJson(frame)).toJson(QJsonDocument::Indented);
    }
    return writeBytesToFile(path, output, errorMessage);
}

bool CommunicationLogExporter::writeFrames(
    const QVector<ProtocolFrameRecord> &records, const QString &path,
    Format format, QString *errorMessage)
{
    if (format == Format::Pcap)
        return writeBytesToFile(path, pcapBytes(records), errorMessage);
    if (format == Format::PcapNg)
        return writeBytesToFile(path, pcapNgBytes(records), errorMessage);
    if (format == Format::Json) {
        QJsonArray array;
        for (const ProtocolFrameRecord &record : records)
            array.append(frameJson(record));
        return writeBytesToFile(path, QJsonDocument(array).toJson(QJsonDocument::Indented),
                                errorMessage);
    }
    QByteArray output;
    for (const ProtocolFrameRecord &record : records) {
        output += QStringLiteral("[%1] [%2] [%3/%4] %5  %6")
                      .arg(timestamp(record.observedAtUtc), record.direction,
                           record.channelId, record.sessionId, record.functionLabel,
                           QString::fromLatin1(record.rawBytes.toHex(' ').toUpper()))
                      .toUtf8();
        output += '\n';
    }
    return writeBytesToFile(path, output, errorMessage);
}

bool CommunicationLogExporter::exportEvents(
    const QVector<CommunicationEventRecord> &records, const QString &path,
    Format format, QString *errorMessage)
{
    if (!validateEvents(records, path, format, errorMessage))
        return false;
    QString systemError;
    if (writeEvents(records, path, format, &systemError)) {
        setError(errorMessage, {});
        return true;
    }
    setError(errorMessage, systemError.isEmpty() ? tr("写入导出文件失败") : systemError);
    return false;
}

bool CommunicationLogExporter::exportFrames(
    const QVector<ProtocolFrameRecord> &records, const QString &path,
    Format format, QString *errorMessage)
{
    if (!validateFrames(records, path, format, errorMessage))
        return false;
    QString systemError;
    if (writeFrames(records, path, format, &systemError)) {
        setError(errorMessage, {});
        return true;
    }
    setError(errorMessage, systemError.isEmpty() ? tr("写入导出文件失败") : systemError);
    return false;
}

bool CommunicationLogExporter::formatFromName(const QString &name, Format *format)
{
    if (!format)
        return false;
    const QString normalized = name.trimmed().toLower();
    if (normalized == QStringLiteral("txt") || normalized == QStringLiteral("text"))
        *format = Format::Text;
    else if (normalized == QStringLiteral("json"))
        *format = Format::Json;
    else if (normalized == QStringLiteral("pcap"))
        *format = Format::Pcap;
    else if (normalized == QStringLiteral("pcapng"))
        *format = Format::PcapNg;
    else
        return false;
    return true;
}
