#pragma once

#include <QString>

/// 两根网线分别直连、两端仍处于同一网段时的 Linux 路由参数。
struct LinuxDirectLinkRouteConfig
{
    QString remoteDeviceIp;
    QString remoteDeviceInterface;
    QString monitoringBackendIp;
    QString monitoringBackendInterface;
};

namespace LinuxDirectLinkRoutePolicy {

/// 校验 /32 主机路由所需的两端地址及网卡名。
QString validate(const LinuxDirectLinkRouteConfig &config);

} // namespace LinuxDirectLinkRoutePolicy
