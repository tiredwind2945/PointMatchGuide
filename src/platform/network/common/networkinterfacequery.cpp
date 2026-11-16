#include "platform/network/common/networkinterfacequery.h"
#include <QSet>

namespace NetworkInterfaceQuery {

NetworkLinkState linkStateFromSysfs(const QByteArray &carrier, const QByteArray &operstate)
{
    const auto link = carrier.trimmed();
    if (link == "1") return NetworkLinkState::Connected;
    if (link == "0") return NetworkLinkState::Disconnected;
    const auto state = operstate.trimmed();
    if (state == "up") return NetworkLinkState::Connected;
    if (state == "down" || state == "lowerlayerdown" || state == "notpresent")
        return NetworkLinkState::Disconnected;
    return NetworkLinkState::Unknown;
}

bool isVirtualInterfaceName(const QString &name)
{
    const QString normalized = name.toLower();
    if (normalized.contains(QLatin1Char('*')))
        return true;

    static const QStringList markers = {
        QStringLiteral("vmware"), QStringLiteral("virtualbox"),
        QStringLiteral("virtual"), QStringLiteral("hyper-v"),
        QStringLiteral("loopback"), QStringLiteral("wintun"),
        QStringLiteral("tap-"), QStringLiteral("hamachi"),
        QStringLiteral("zerotier"), QStringLiteral("tailscale"),
        QStringLiteral("nordvpn"), QStringLiteral("docker"),
        QStringLiteral("veth"), QStringLiteral("virbr"),
        QStringLiteral("vboxnet"), QStringLiteral("vmnet"),
        QStringLiteral("br-"), QStringLiteral("vethernet"),
        QStringLiteral("vgate")};
    for (const QString &marker : markers) {
        if (normalized.contains(marker))
            return true;
    }
    return false;
}

QVector<NetworkInterfaceInfo> physicalInterfaces(const QVector<NetworkInterfaceInfo> &interfaces)
{
    QVector<NetworkInterfaceInfo> result;
    QSet<QString> names;
    for (const auto &info : interfaces) {
        if (info.name.trimmed().isEmpty() || isVirtualInterfaceName(info.name) || names.contains(info.name))
            continue;
        names.insert(info.name);
        result.append(info);
    }
    return result;
}

QStringList physicalInterfaceNames(bool requireIpv4)
{
    QStringList result;
    for (const NetworkInterfaceInfo &info : all()) {
        if (!isVirtualInterfaceName(info.name)
            && (!requireIpv4 || info.valid)) {
            result.append(info.name);
        }
    }
    return result;
}

} // namespace NetworkInterfaceQuery
