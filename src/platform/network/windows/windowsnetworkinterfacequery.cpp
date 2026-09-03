#include "platform/network/common/networkinterfacequery.h"

#include <QHostAddress>
#include <qglobal.h>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

namespace NetworkInterfaceQuery {

QVector<NetworkInterfaceInfo> all()
{
    QVector<NetworkInterfaceInfo> result;
    constexpr ULONG kMaxAdapterBuffer = 4u * 1024u * 1024u;

    ULONG bufferLength = 0;
    ULONG status = GetAdaptersAddresses(
        AF_INET, 0, nullptr, nullptr, &bufferLength);
    if (status != ERROR_BUFFER_OVERFLOW || bufferLength == 0
        || bufferLength > kMaxAdapterBuffer) {
        return result;
    }

    for (int attempt = 0; attempt < 3; ++attempt) {
        std::vector<char> buffer(static_cast<size_t>(bufferLength));
        auto *adapters = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
        ULONG size = bufferLength;
        status = GetAdaptersAddresses(AF_INET, 0, nullptr, adapters, &size);
        if (status == ERROR_BUFFER_OVERFLOW) {
            bufferLength = size;
            if (bufferLength == 0 || bufferLength > kMaxAdapterBuffer)
                return {};
            continue;
        }
        if (status != NO_ERROR)
            return {};

        const char *bufferBegin = buffer.data();
        const char *bufferEnd = bufferBegin + bufferLength;
        const auto inRange = [bufferBegin, bufferEnd](const void *pointer) {
            const char *address = static_cast<const char *>(pointer);
            return address >= bufferBegin && address < bufferEnd;
        };

        for (PIP_ADAPTER_ADDRESSES adapter = adapters;
             adapter != nullptr; adapter = adapter->Next) {
            if (!inRange(adapter))
                break;
            if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
                continue;

            bool hasIpv4 = false;
            for (PIP_ADAPTER_UNICAST_ADDRESS unicast = adapter->FirstUnicastAddress;
                 unicast != nullptr; unicast = unicast->Next) {
                if (!inRange(unicast) || unicast->Address.lpSockaddr == nullptr)
                    break;
                if (unicast->Address.lpSockaddr->sa_family == AF_INET) {
                    hasIpv4 = true;
                    break;
                }
            }
            if (!hasIpv4 && adapter->IfType != IF_TYPE_ETHERNET_CSMACD)
                continue;

            NetworkInterfaceInfo info;
            info.name = QString::fromWCharArray(adapter->FriendlyName);
            info.up = adapter->OperStatus == IfOperStatusUp;

            PIP_ADAPTER_UNICAST_ADDRESS selected = nullptr;
            int selectedScore = -1;
            for (PIP_ADAPTER_UNICAST_ADDRESS unicast = adapter->FirstUnicastAddress;
                 unicast != nullptr; unicast = unicast->Next) {
                if (!inRange(unicast) || unicast->Address.lpSockaddr == nullptr)
                    break;
                if (unicast->Address.lpSockaddr->sa_family != AF_INET)
                    continue;
                const auto *candidate = reinterpret_cast<const sockaddr_in *>(
                    unicast->Address.lpSockaddr);
                const quint32 hostIp = ntohl(candidate->sin_addr.s_addr);
                const QString candidateIp = QHostAddress(hostIp).toString();
                if (!candidateIp.isEmpty()
                    && !info.ipv4Addresses.contains(candidateIp)) {
                    info.ipv4Addresses.append(candidateIp);
                }
                const bool linkLocal = (hostIp & 0xFFFF0000u) == 0xA9FE0000u;
                int score = unicast->DadState == IpDadStatePreferred ? 4 : 0;
                if (!linkLocal)
                    ++score;
                if (score > selectedScore) {
                    selected = unicast;
                    selectedScore = score;
                }
            }

            if (selected != nullptr) {
                const auto *socketAddress = reinterpret_cast<const sockaddr_in *>(
                    selected->Address.lpSockaddr);
                info.ip = QHostAddress(
                    ntohl(socketAddress->sin_addr.s_addr)).toString();
                const int cidr = static_cast<int>(selected->OnLinkPrefixLength);
                const quint32 mask = cidr <= 0 ? 0 : (~0u << (32 - cidr));
                info.netmask = QStringLiteral("%1.%2.%3.%4")
                    .arg((mask >> 24) & 0xFF)
                    .arg((mask >> 16) & 0xFF)
                    .arg((mask >> 8) & 0xFF)
                    .arg(mask & 0xFF);
            }

            if (adapter->FirstGatewayAddress != nullptr
                && inRange(adapter->FirstGatewayAddress)
                && adapter->FirstGatewayAddress->Address.lpSockaddr != nullptr
                && adapter->FirstGatewayAddress->Address.lpSockaddr->sa_family
                    == AF_INET) {
                const auto *gateway = reinterpret_cast<const sockaddr_in *>(
                    adapter->FirstGatewayAddress->Address.lpSockaddr);
                info.gateway = QHostAddress(
                    ntohl(gateway->sin_addr.s_addr)).toString();
            }
            info.valid = !info.ip.isEmpty();
            result.append(info);
        }
        break;
    }
    return result;
}

NetworkInterfaceInfo find(const QString &interfaceName)
{
    for (const NetworkInterfaceInfo &info : all()) {
        if (info.name == interfaceName)
            return info;
    }
    NetworkInterfaceInfo missing;
    missing.name = interfaceName;
    return missing;
}

} // namespace NetworkInterfaceQuery
