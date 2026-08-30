#include "linuxdirectlinkroutepolicy.h"

#include <QHostAddress>
#include <QRegularExpression>

namespace {

QString normalizedIpv4(const QString &text)
{
    QHostAddress address;
    if (!address.setAddress(text.trimmed())
        || address.protocol() != QAbstractSocket::IPv4Protocol)
        return {};
    const quint32 value = address.toIPv4Address();
    // 未指定、广播、组播和回环地址都不能作为两根物理直连链路的对端。
    if (value == 0 || value == 0xffffffffU
        || (value & 0xf0000000U) == 0xe0000000U
        || (value & 0xff000000U) == 0x7f000000U) {
        return {};
    }
    return address.toString();
}

bool isSafeInterfaceName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_.:-]+$"));
    return pattern.match(name.trimmed()).hasMatch();
}

} // namespace

QString LinuxDirectLinkRoutePolicy::validate(const LinuxDirectLinkRouteConfig &config)
{
    const QString remoteIp = normalizedIpv4(config.remoteDeviceIp);
    const QString backendIp = normalizedIpv4(config.monitoringBackendIp);
    if (remoteIp.isEmpty())
        return QStringLiteral("请填写合法的远动机 Client 源 IP");
    if (backendIp.isEmpty())
        return QStringLiteral("请填写合法的监控后台 Client 源 IP");
    if (remoteIp == backendIp)
        return QStringLiteral("远动机与监控后台 Client 源 IP 不能相同");
    if (!isSafeInterfaceName(config.remoteDeviceInterface))
        return QStringLiteral("远动机对应网卡名称为空或包含不安全字符");
    if (!isSafeInterfaceName(config.monitoringBackendInterface))
        return QStringLiteral("监控后台对应网卡名称为空或包含不安全字符");
    if (config.remoteDeviceInterface.trimmed() == config.monitoringBackendInterface.trimmed())
        return QStringLiteral("双直连需要两张不同的物理网卡");
    return {};
}
