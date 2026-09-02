#pragma once
#include <QString>
#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h> // 必须先声明 SOCKADDR_INET，iphlpapi 才会引入 netioapi 的 ROW2 类型。
#include <iphlpapi.h>

// Windows 原生行构造与系统写入分开，可验证全部 SDK 默认值而不触碰网络。
namespace WindowsNetworkRows {
MIB_UNICASTIPADDRESS_ROW address(const QString &ip, NET_LUID interfaceId);
MIB_IPFORWARD_ROW2 route(const QString &ip, NET_LUID interfaceId);
}
#endif
