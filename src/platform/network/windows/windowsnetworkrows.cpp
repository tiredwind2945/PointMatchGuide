#include "platform/network/windows/windowsnetworkrows.h"
#include <QHostAddress>
#ifdef Q_OS_WIN
namespace {
SOCKADDR_INET ipAddress(const QString &ip)
{
    SOCKADDR_INET result{};
    result.Ipv4.sin_family = AF_INET;
    result.Ipv4.sin_addr.s_addr = htonl(QHostAddress(ip).toIPv4Address());
    return result;
}
}

MIB_UNICASTIPADDRESS_ROW WindowsNetworkRows::address(const QString &ip, NET_LUID interfaceId)
{
    MIB_UNICASTIPADDRESS_ROW row{};
    InitializeUnicastIpAddressEntry(&row);
    row.InterfaceLuid = interfaceId;
    row.Address = ipAddress(ip);
    row.OnLinkPrefixLength = 32;
    row.SkipAsSource = TRUE;
    row.PrefixOrigin = IpPrefixOriginManual;
    row.SuffixOrigin = IpSuffixOriginManual;
    row.ValidLifetime = row.PreferredLifetime = INFINITE;
    return row;
}

MIB_IPFORWARD_ROW2 WindowsNetworkRows::route(const QString &ip, NET_LUID interfaceId)
{
    MIB_IPFORWARD_ROW2 row{};
    InitializeIpForwardEntry(&row);
    row.InterfaceLuid = interfaceId;
    row.DestinationPrefix.Prefix = ipAddress(ip);
    row.DestinationPrefix.PrefixLength = 32;
    row.NextHop = ipAddress("0.0.0.0");
    // SDK 初始值包含非法 SitePrefixLength，且默认 Loopback/AutoconfigureAddress 为真。
    row.SitePrefixLength = 32;
    row.Loopback = FALSE;
    row.AutoconfigureAddress = FALSE;
    row.Metric = 5;
    row.Protocol = MIB_IPPROTO_NETMGMT;
    row.Immortal = TRUE;
    row.Publish = FALSE;
    row.ValidLifetime = row.PreferredLifetime = INFINITE;
    return row;
}
#endif
