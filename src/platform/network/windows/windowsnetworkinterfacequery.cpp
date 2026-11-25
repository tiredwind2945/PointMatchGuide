#include "platform/network/common/networkinterfacequery.h"

#include <QNetworkInterface>

namespace NetworkInterfaceQuery {
NetworkInterfaceInfo find(const QString &interfaceName)
{
    NetworkInterfaceInfo info;
    info.name = interfaceName;
    const auto card = QNetworkInterface::interfaceFromName(interfaceName);
    if (!card.isValid() || card.flags().testFlag(QNetworkInterface::IsLoopBack)) return info;
    info.up = card.flags().testFlag(QNetworkInterface::IsUp);
    info.linkState = card.flags().testFlag(QNetworkInterface::IsRunning)
        ? NetworkLinkState::Connected : NetworkLinkState::Unknown;
    for (const auto &address : card.addressEntries()) {
        if (address.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;
        const NetworkIpv4Address entry{address.ip().toString(), address.netmask().toString()};
        info.ipv4Entries.append(entry);
        info.ipv4Addresses.append(entry.ip);
        if (info.ip.isEmpty()) { info.ip = entry.ip; info.netmask = entry.netmask; }
    }
    info.valid = !info.ip.isEmpty();
    return info;
}

QVector<NetworkInterfaceInfo> all()
{
    QVector<NetworkInterfaceInfo> result;
    for (const auto &card : QNetworkInterface::allInterfaces()) {
        if (!card.flags().testFlag(QNetworkInterface::IsLoopBack)) result.append(find(card.name()));
    }
    return result;
}
}
