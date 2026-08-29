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
    for (const Iec61850ClientReceiverSession &session : sessions) {
        if (!session.connected || !session.reportEnabled || session.iedName != iedName)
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
    if (!config.requireDualClientReport) {
        for (const Iec61850ClientReceiverSession &session : sessions) {
            if (session.connected && session.reportEnabled && session.iedName == iedName)
                return true;
        }
        return false;
    }
    return isRoleReady(Iec61850ClientRole::RemoteDevice, iedName, sessions, config)
        && isRoleReady(Iec61850ClientRole::MonitoringBackend, iedName, sessions, config);
}

QString Iec61850ClientReadinessPolicy::readinessError(
    const QString &iedName, const QVector<Iec61850ClientReceiverSession> &sessions,
    const Iec61850ClientReadinessConfig &config)
{
    if (!config.requireDualClientReport)
        return QStringLiteral("指定 IED 尚无已启用 RptEna 的 Client");
    if (!isConfiguredRole(Iec61850ClientRole::RemoteDevice, config)
        || !isConfiguredRole(Iec61850ClientRole::MonitoringBackend, config)) {
        return QStringLiteral("请在通道建立页的报告接收方区域填写远动机和监控后台 Client 源 IP");
    }
    if (normalizedIp(config.remoteDeviceClientIp)
        == normalizedIp(config.monitoringBackendClientIp)) {
        return QStringLiteral("远动机与监控后台 Client IP 不能相同");
    }
    const bool remoteReady = isRoleReady(Iec61850ClientRole::RemoteDevice, iedName,
                                         sessions, config);
    const bool backendReady = isRoleReady(Iec61850ClientRole::MonitoringBackend, iedName,
                                          sessions, config);
    if (!remoteReady && !backendReady)
        return QStringLiteral("远动机和监控后台均未连接或未启用 RptEna");
    if (!remoteReady)
        return QStringLiteral("远动机未连接或未启用 RptEna");
    return QStringLiteral("监控后台未连接或未启用 RptEna");
}
