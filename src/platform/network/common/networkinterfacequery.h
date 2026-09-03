#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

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
};

namespace NetworkInterfaceQuery {

/// 返回当前系统除回环接口外的网卡快照。
QVector<NetworkInterfaceInfo> all();

/// 按系统网卡名查找快照；未找到时 valid 和 up 均为 false。
NetworkInterfaceInfo find(const QString &interfaceName);

/// 仅按名称识别常见虚拟网卡，保持原网络配置页的过滤规则。
bool isVirtualInterfaceName(const QString &name);

/// 返回供网络配置界面选择的物理网卡名。
QStringList physicalInterfaceNames(bool requireIpv4 = false);

} // namespace NetworkInterfaceQuery
