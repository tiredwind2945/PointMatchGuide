#include "iec104logrecords.h"


#include <powercomm/iec104/iec104monitor.h>
#include <powercomm/common/error.h>

#include <QCoreApplication>
#include <QStringList>

#include <utility>

namespace Iec104Shared {

LogEndpoint::LogEndpoint(QString channelId, QString sessionId,
                         QString remoteEndpoint, QString localEndpoint)
    : channelId(std::move(channelId))
    , sessionId(std::move(sessionId))
    , localEndpoint(std::move(localEndpoint))
    , remoteEndpoint(std::move(remoteEndpoint))
{
}

LogEndpoint LogEndpoint::client(const QString &channelId, const QString &sessionId,
                                const QString &remoteEndpoint,
                                const QString &localEndpoint)
{
    return LogEndpoint(channelId, sessionId,
                       remoteEndpoint, localEndpoint);
}

LogEndpoint LogEndpoint::server(const QString &sessionId,
                                const QString &remoteEndpoint,
                                const QString &localEndpoint)
{
    return LogEndpoint(QString::fromLatin1(ServerChannelId), sessionId,
                       remoteEndpoint, localEndpoint);
}

CommunicationEventRecord makeEventRecord(const LogEndpoint &endpoint,
                                        const QString &severity,
                                        const QString &categoryKey,
                                        const QString &categoryLabel,
                                        const QString &summary,
                                        const QString &correlationId)
{
    CommunicationEventRecord record;
    record.protocol = QStringLiteral("IEC104");
    record.channelId = endpoint.channelId;
    record.sessionId = endpoint.sessionId;
    record.localEndpoint = endpoint.localEndpoint;
    record.remoteEndpoint = endpoint.remoteEndpoint;
    record.severity = severity;
    record.categoryKey = categoryKey;
    record.categoryLabel = categoryLabel;
    record.summary = summary;
    record.correlationId = correlationId;
    return record;
}

ProtocolFrameRecord makeRawFrameRecord(const LogEndpoint &endpoint,
                                       const QByteArray &frame, bool sent,
                                       const QString &functionLabel,
                                       const QString &summary,
                                       const QString &correlationId)
{
    ProtocolFrameRecord record;
    record.protocol = QStringLiteral("IEC104");
    record.channelId = endpoint.channelId;
    record.sessionId = endpoint.sessionId;
    record.localEndpoint = endpoint.localEndpoint;
    record.remoteEndpoint = endpoint.remoteEndpoint;
    record.direction = sent ? QStringLiteral("TX") : QStringLiteral("RX");
    record.layerKey = record.layerLabel = QStringLiteral("APDU");
    record.functionKey = QStringLiteral("raw");
    record.functionLabel = functionLabel;
    record.summary = summary;
    record.rawBytes = frame;
    record.originalByteCount = frame.size();
    record.correlationId = correlationId;
    return record;
}

ProtocolFrameRecord makeObservedFrameRecord(const LogEndpoint &endpoint,
                                            const PowerComm::Iec104::FrameObservation &observation)
{
    using namespace PowerComm::Iec104;
    const auto &description = observation.description;
    QString format;
    switch (description.format) {
    case ApduFormat::I: format = QStringLiteral("I"); break;
    case ApduFormat::S: format = QStringLiteral("S"); break;
    case ApduFormat::U: format = QStringLiteral("U"); break;
    default: format = QStringLiteral("unknown"); break;
    }
    QStringList summary{format};
    if (description.typeId >= 0) summary.append(QStringLiteral("TI=%1").arg(description.typeId));
    if (description.cause >= 0) summary.append(QStringLiteral("COT=%1").arg(description.cause));
    if (description.commonAddress >= 0) summary.append(QStringLiteral("CA=%1").arg(description.commonAddress));
    if (description.sendSequence >= 0) summary.append(QStringLiteral("N(S)=%1").arg(description.sendSequence));
    if (description.receiveSequence >= 0) summary.append(QStringLiteral("N(R)=%1").arg(description.receiveSequence));
    for (int i = 0; i < description.ioas.size() && i < 3; ++i)
        summary.append(QStringLiteral("IOA=%1 (%2)").arg(QStringLiteral("0x%1").arg(description.ioas.at(i), 6, 16, QLatin1Char('0'))).arg(description.ioas.at(i)));
    if (description.ioas.size() > 3)
        summary.append(QStringLiteral("… (%1 IOA)").arg(description.ioas.size()));
    if (description.test) summary.append(QStringLiteral("TEST=1"));
    if (description.negative) summary.append(QStringLiteral("PN=1"));
    if (!description.parseError.isEmpty()) summary.append(description.parseError);
    auto record = makeRawFrameRecord(endpoint, observation.rawBytes, observation.sent,
                                    format, summary.join(QStringLiteral(" · ")));
    record.correlationId = exchangeCorrelationId(endpoint, observation.exchangeKind, observation.exchangeId);
    if (observation.requestId) {
        record.correlationId = clientRequestCorrelationId(endpoint, observation.requestId);
        record.metadata.insert(QStringLiteral("requestId"), QString::number(observation.requestId));
    }
    if (observation.exchangeId) {
        record.metadata.insert(QStringLiteral("exchangeKind"), int(observation.exchangeKind));
        record.metadata.insert(QStringLiteral("exchangeId"), QString::number(observation.exchangeId));
    }
    record.functionKey = description.typeId >= 0
        ? QStringLiteral("%1/TI%2").arg(format).arg(description.typeId) : format;
    record.functionLabel = description.typeId >= 0
        ? QStringLiteral("%1 · TI=%2").arg(format).arg(description.typeId) : format;
    record.observedAtUtc = observation.observedAtUtc;
    record.monotonicOffsetUs = observation.monotonicTimestampUs;
    if (record.observedAtUtc.isValid()) record.timestampSource = QStringLiteral("protocol-callback");
    if (record.monotonicOffsetUs >= 0) {
        record.monotonicClock = QStringLiteral("process-steady-clock");
        record.monotonicSource = QStringLiteral("protocol-callback");
    }
    record.parseState = description.parseState == FrameParseState::Parsed ? QStringLiteral("parsed")
        : description.parseState == FrameParseState::Error ? QStringLiteral("error") : QStringLiteral("notParsed");
    if (description.parseState == FrameParseState::Error)
        record.parseError = description.parseError;
    else if (description.parseState == FrameParseState::Unsupported)
        record.metadata.insert(QStringLiteral("parseNote"), description.parseError);
    for (const auto &field : description.fields) {
        record.fields.append({field.name, field.value, {}, 0, field.byteOffset, field.byteLength, true});
        if (field.name == QStringLiteral("APCI.Function")) {
            record.functionKey = format + QStringLiteral("/") + field.value;
            record.functionLabel = field.value;
            record.summary.prepend(field.value + QStringLiteral(" · "));
        }
    }
    record.metadata.insert(QStringLiteral("apduFormat"), format);
    if (description.typeId >= 0) record.metadata.insert(QStringLiteral("typeId"), description.typeId);
    if (description.cause >= 0) record.metadata.insert(QStringLiteral("cause"), description.cause);
    if (description.commonAddress >= 0) record.metadata.insert(QStringLiteral("commonAddress"), description.commonAddress);
    return record;
}

CommunicationEventRecord makeDiagnosticRecord(const LogEndpoint &endpoint,
                                               const PowerComm::Iec104::ProtocolDiagnostic &diagnostic)
{
    using namespace PowerComm::Iec104;
    const QString severity = diagnostic.severity == DiagnosticSeverity::Error ? QStringLiteral("error")
        : diagnostic.severity == DiagnosticSeverity::Warning ? QStringLiteral("warning") : QStringLiteral("info");
    auto record = makeEventRecord(endpoint, severity, QStringLiteral("protocol"),
        QCoreApplication::translate("Iec104Shared", "协议事件"), diagnostic.message);
    record.sourceText = QStringLiteral("IEC104 Core");
    record.metadata = diagnostic.context;
    record.correlationId = exchangeCorrelationId(endpoint,
        static_cast<ExchangeKind>(diagnostic.context.value(QStringLiteral("exchangeKind")).toInt()),
        diagnostic.context.value(QStringLiteral("exchangeId")).toULongLong());
    const quint64 requestId = diagnostic.context.value(QStringLiteral("requestId")).toULongLong();
    if (requestId)
        record.correlationId = clientRequestCorrelationId(endpoint, requestId);
    record.metadata.insert(QStringLiteral("diagnosticReason"), int(diagnostic.reason));
    if (diagnostic.severity != DiagnosticSeverity::Info && !record.metadata.contains(QStringLiteral("errorSource")))
        record.metadata.insert(QStringLiteral("errorSource"), diagnostic.message);
    record.observedAtUtc = diagnostic.observedAtUtc;
    record.monotonicOffsetUs = diagnostic.monotonicTimestampUs;
    if (record.observedAtUtc.isValid()) record.timestampSource = QStringLiteral("core-diagnostic");
    if (record.monotonicOffsetUs >= 0) {
        record.monotonicClock = QStringLiteral("process-steady-clock");
        record.monotonicSource = QStringLiteral("core-diagnostic");
    }
    return record;
}

void appendErrorMetadata(CommunicationEventRecord &record, const PowerComm::Error &error)
{
    if (!error.isError())
        return;
    record.metadata.insert(QStringLiteral("errorDomain"), int(error.domain));
    record.metadata.insert(QStringLiteral("errorCode"), int(error.code));
    record.metadata.insert(QStringLiteral("errorSource"), error.message);
    record.metadata.insert(QStringLiteral("errorContext"), error.context);
}

QString clientRequestCorrelationId(const LogEndpoint &endpoint, quint64 requestId)
{
    if (!requestId || endpoint.sessionId.isEmpty()) return {};
    return QStringLiteral("IEC104-%1-%2-REQ-%3").arg(endpoint.channelId, endpoint.sessionId).arg(requestId);
}

QString exchangeCorrelationId(const LogEndpoint &endpoint,
                              PowerComm::Iec104::ExchangeKind kind, quint64 exchangeId)
{
    using PowerComm::Iec104::ExchangeKind;
    if (!exchangeId || endpoint.sessionId.isEmpty()) return {};
    QString name;
    switch (kind) {
    case ExchangeKind::GeneralInterrogation: name = QStringLiteral("GI"); break;
    case ExchangeKind::Command: name = QStringLiteral("CMD"); break;
    case ExchangeKind::ClockSynchronization: name = QStringLiteral("CLOCK"); break;
    default: return {};
    }
    return QStringLiteral("IEC104-%1-%2-%3-%4")
        .arg(endpoint.channelId, endpoint.sessionId, name).arg(exchangeId);
}

}
