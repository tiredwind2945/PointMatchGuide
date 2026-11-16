#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QByteArray>

struct NetworkIpv4Address
{
    QString ip;
    QString netmask;
};

enum class NetworkLinkState { Unknown, Connected, Disconnected };

/// 一张网卡的只读 IPv4 与链路状态快照。
struct NetworkInterfaceInfo
{
    QString name;
    QString ip;
    QStringList ipv4Addresses;
    QString netmask;
    QString gateway;
    bool up = false;
    bool valid = false;
    NetworkLinkState linkState = NetworkLinkState::Unknown;
    // 可选的地址与掩码配对快照；未提供时仍可使用 ip/netmask。
    QVector<NetworkIpv4Address> ipv4Entries;
};

namespace NetworkInterfaceQuery {

/// 解析 Linux sysfs 的 carrier 与 operstate 快照；读取失败传空值。
NetworkLinkState linkStateFromSysfs(const QByteArray &carrier, const QByteArray &operstate);

/// 返回当前系统除回环接口外的网卡快照。
QVector<NetworkInterfaceInfo> all();

/// 按系统网卡名查找快照；未找到时 valid 和 up 均为 false。
NetworkInterfaceInfo find(const QString &interfaceName);

/// 仅按名称识别常见虚拟网卡，保持原网络配置页的过滤规则。
bool isVirtualInterfaceName(const QString &name);

/// 从快照中过滤虚拟/空名称并按系统名称去重，保留首条记录和未配置 IPv4 的接口。
QVector<NetworkInterfaceInfo> physicalInterfaces(const QVector<NetworkInterfaceInfo> &interfaces);

/// 返回供网络配置界面选择的物理网卡名。
QStringList physicalInterfaceNames(bool requireIpv4 = false);

} // namespace NetworkInterfaceQuery
