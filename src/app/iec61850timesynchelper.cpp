#include "iec61850timesynchelper.h"

#include "core/managednetworktransaction.h"

#include <powercomm/timesync/sntpclient.h>

#include <QEventLoop>

QString Iec61850TimeSyncHelper::synchronizeSystemClock(
    const Iec61850TimeSyncConfig &config, ManagedNetworkFeedback *feedback)
{
    if (!config.enabled)
        return {};

    QJsonObject outcome{{QStringLiteral("attempted"), true},
                        {QStringLiteral("server"), config.serverIp.trimmed()}};
    PowerComm::TimeSync::SntpClient client;
    PowerComm::TimeSync::SntpOptions options;
    options.port = 123;
    options.timeoutMs = 3000;
    options.maximumAbsoluteOffsetMs = 5 * 60 * 1000;

    QEventLoop loop;
    bool completed = false;
    PowerComm::TimeSync::SntpResult result;
    PowerComm::Error finalError;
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
    if (finalError) {
        outcome.insert(QStringLiteral("error"), finalError.message);
    } else if (!result.systemClockAdjusted) {
        outcome.insert(QStringLiteral("error"),
                       QStringLiteral("SNTP 对时未调整系统时钟。"));
    }
    if (feedback)
        feedback->timeSync = outcome;

    if (finalError)
        return QStringLiteral("SNTP 对时失败：") + finalError.message;
    if (!result.systemClockAdjusted)
        return outcome.value(QStringLiteral("error")).toString();
    return {};
}
