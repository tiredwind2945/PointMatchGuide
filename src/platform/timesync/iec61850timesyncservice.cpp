#include "iec61850timesyncservice.h"

#include "platform/network/common/managednetworktransaction.h"
#include "platform/network/common/receivernetworkplan.h"

#include <powercomm/timesync/sntpclient.h>

#include <QEventLoop>
#include <QJsonArray>

QString Iec61850TimeSyncService::noResponseDiagnosis(const QJsonObject &outcome)
{
    if (outcome.value(QStringLiteral("success")).toBool()
        || !outcome.value(QStringLiteral("error")).toString()
                .contains(QStringLiteral("超时"))) {
        return {};
    }

    int transmitted = 0;
    int received = 0;
    for (const auto &value : outcome.value(QStringLiteral("trace")).toArray()) {
        const QString direction = value.toObject()
            .value(QStringLiteral("direction")).toString();
        if (direction == QStringLiteral("TX"))
            ++transmitted;
        else if (direction == QStringLiteral("RX"))
            ++received;
    }
    if (transmitted == 0 || received != 0)
        return {};

    return QStringLiteral(
        "请求已从 %1 发往 %2:123，但未收到任何 SNTP 响应。优先检查时钟源的"
        "客户端绑定 IP/访问白名单是否已放行 %1；UDP 123 防火墙、VLAN、ARP 和"
        "返回路由异常也会产生相同现象，客户端无法仅凭静默丢包唯一判定原因。")
        .arg(outcome.value(QStringLiteral("localAddress")).toString(),
             outcome.value(QStringLiteral("server")).toString());
}

QString Iec61850TimeSyncService::synchronizeSystemClock(
    const Iec61850TimeSyncConfig &config, const ReceiverNetworkPlan &plan,
    ManagedNetworkFeedback *feedback)
{
    if (!config.enabled)
        return {};

    // SNTP 固定跟随 A 网。现场通常有多张网卡，且 Windows 辅助地址使用
    // SkipAsSource，必须显式绑定 A 网主地址，不能依赖系统自动选源。
    const ReceiverNetworkLeg *aLeg = ReceiverNetworkPlanPolicy::leg(
        plan, QStringLiteral("A"));
    const QString localAddress = aLeg ? aLeg->addresses.value(0).trimmed() : QString();
    if (localAddress.isEmpty())
        return QStringLiteral("SNTP 对时失败：A 网本机 61850 服务 IP 为空");

    QJsonObject outcome{{QStringLiteral("attempted"), true},
                        {QStringLiteral("networkLeg"), QStringLiteral("A")},
                        {QStringLiteral("server"), config.serverIp.trimmed()},
                        {QStringLiteral("localAddress"), localAddress}};
    PowerComm::TimeSync::SntpClient client;
    PowerComm::TimeSync::SntpOptions options;
    options.port = 123;
    options.timeoutMs = 3000;
    options.localAddress = localAddress;
    options.maximumAbsoluteOffsetMs = 5 * 60 * 1000;

    constexpr int kMaximumTraceEvents = 128;
    QJsonArray traceEvents;
    int omittedTraceEvents = 0;
    QEventLoop loop;
    bool completed = false;
    PowerComm::TimeSync::SntpResult result;
    PowerComm::Error finalError;
    QObject::connect(&client, &PowerComm::TimeSync::SntpClient::traceEvent,
                     &loop, [&](const PowerComm::TimeSync::SntpTraceEvent &event) {
        if (traceEvents.size() >= kMaximumTraceEvents) {
            ++omittedTraceEvents;
            return;
        }
        traceEvents.append(QJsonObject{
            {QStringLiteral("sequence"), traceEvents.size() + 1},
            {QStringLiteral("timestampUtc"),
             event.timestampUtc.toString(Qt::ISODateWithMs)},
            {QStringLiteral("direction"),
             event.outgoing ? QStringLiteral("TX") : QStringLiteral("RX")},
            {QStringLiteral("localAddress"), event.localAddress},
            {QStringLiteral("localPort"), int(event.localPort)},
            {QStringLiteral("remoteAddress"), event.remoteAddress},
            {QStringLiteral("remotePort"), int(event.remotePort)},
            {QStringLiteral("datagramSize"), event.datagramSize},
            {QStringLiteral("capturedHex"),
             QString::fromLatin1(event.capturedBytes.toHex(' '))},
            {QStringLiteral("truncated"),
             event.capturedBytes.size() < event.datagramSize},
            {QStringLiteral("version"), int(event.version)},
            {QStringLiteral("mode"), int(event.mode)},
            {QStringLiteral("stratum"), int(event.stratum)},
            {QStringLiteral("disposition"), event.disposition},
            {QStringLiteral("detail"), event.detail}});
    });
    QObject::connect(&client, &PowerComm::TimeSync::SntpClient::finished,
                     &loop, [&](const auto &value, const PowerComm::Error &error) {
        result = value;
        finalError = error;
        completed = true;
        loop.quit();
    });

    const PowerComm::Status started = client.synchronizeSystemClock(
        config.serverIp.trimmed(), options);
    if (!started) {
        finalError = started.error();
        completed = true;
    }
    if (!completed)
        loop.exec();

    outcome.insert(QStringLiteral("success"), !finalError && result.systemClockAdjusted);
    outcome.insert(QStringLiteral("resolvedAddress"), result.resolvedAddress);
    outcome.insert(QStringLiteral("offsetMs"), double(result.clockOffsetMs));
    outcome.insert(QStringLiteral("delayMs"), double(result.roundTripDelayMs));
    outcome.insert(QStringLiteral("adjusted"), result.systemClockAdjusted);
    outcome.insert(QStringLiteral("trace"), traceEvents);
    if (omittedTraceEvents > 0)
        outcome.insert(QStringLiteral("omittedTraceEvents"), omittedTraceEvents);
    if (finalError) {
        outcome.insert(QStringLiteral("error"), finalError.message);
    } else if (!result.systemClockAdjusted) {
        outcome.insert(QStringLiteral("error"),
                       QStringLiteral("SNTP 对时未调整系统时钟。"));
    }
    if (feedback)
        feedback->timeSync = outcome;

    if (finalError) {
        return QStringLiteral("SNTP 对时失败（本地 %1 → %2:123）：%3")
            .arg(localAddress, config.serverIp.trimmed(), finalError.message);
    }
    if (!result.systemClockAdjusted)
        return outcome.value(QStringLiteral("error")).toString();
    return {};
}
