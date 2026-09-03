#include "iec61850clientreadinesspolicy.h"

#include <QHostAddress>

namespace {

QString normalizedIp(const QString &ip)
{
    QHostAddress address;
    if (!address.setAddress(ip.trimmed()))
        return {};
    return address.toString();
}

bool isConfiguredRole(Iec61850ClientRole role,
                      const Iec61850ClientReadinessConfig &config)
{
    if (!config.receiverRoles.isEmpty())
        return config.receiverRoles.values().contains(role);
    switch (role) {
    case Iec61850ClientRole::RemoteDevice:
        return !normalizedIp(config.remoteDeviceClientIp).isEmpty();
    case Iec61850ClientRole::MonitoringBackend:
        return !normalizedIp(config.monitoringBackendClientIp).isEmpty();
    case Iec61850ClientRole::Unknown:
    default:
        return false;
    }
}

} // namespace

Iec61850ClientRole Iec61850ClientReadinessPolicy::roleForRemoteIp(
    const QString &remoteIp, const Iec61850ClientReadinessConfig &config)
{
    const QString normalizedRemoteIp = normalizedIp(remoteIp);
    if (normalizedRemoteIp.isEmpty())
        return Iec61850ClientRole::Unknown;
    if (!config.receiverRoles.isEmpty())
        return config.receiverRoles.value(normalizedRemoteIp, Iec61850ClientRole::Unknown);
    if (normalizedRemoteIp == normalizedIp(config.remoteDeviceClientIp))
        return Iec61850ClientRole::RemoteDevice;
    if (normalizedRemoteIp == normalizedIp(config.monitoringBackendClientIp))
        return Iec61850ClientRole::MonitoringBackend;
    return Iec61850ClientRole::Unknown;
}

QString Iec61850ClientReadinessPolicy::roleName(Iec61850ClientRole role)
{
    switch (role) {
    case Iec61850ClientRole::RemoteDevice:
        return QStringLiteral("远动机");
    case Iec61850ClientRole::MonitoringBackend:
        return QStringLiteral("监控后台");
    case Iec61850ClientRole::Unknown:
    default:
        return QStringLiteral("未识别");
    }
}

bool Iec61850ClientReadinessPolicy::isRoleReady(
    Iec61850ClientRole role, const QString &iedName,
    const QVector<Iec61850ClientReceiverSession> &sessions,
    const Iec61850ClientReadinessConfig &config)
{
    if (!isConfiguredRole(role, config))
        return false;
    // 就绪只要求 Client 已连接；RptEna 仅作会话展示信息，不再作为转发的准入条件。
    for (const Iec61850ClientReceiverSession &session : sessions) {
        if (!session.connected || session.iedName != iedName)
            continue;
        if (roleForRemoteIp(session.remoteIp, config) == role)
            return true;
    }
    return false;
}

bool Iec61850ClientReadinessPolicy::isForwardingReady(
    const QString &iedName, const QVector<Iec61850ClientReceiverSession> &sessions,
    const Iec61850ClientReadinessConfig &config)
{
    Q_UNUSED(config);
    // 任一已连接的 association 即视为可转发；不再要求 RptEna。
    for (const Iec61850ClientReceiverSession &session : sessions) {
        if (session.connected && session.iedName == iedName)
            return true;
    }
    return false;
}

QString Iec61850ClientReadinessPolicy::readinessError(
    const QString &iedName, const QVector<Iec61850ClientReceiverSession> &sessions,
    const Iec61850ClientReadinessConfig &config)
{
    Q_UNUSED(iedName);
    Q_UNUSED(sessions);
    Q_UNUSED(config);
    return QStringLiteral("指定 IED 尚无已连接的 Client");
}
