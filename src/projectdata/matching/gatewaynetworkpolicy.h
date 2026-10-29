#pragma once

#include <QString>

/// RCD 网关监视引用对应的 IED 网络控制目标。
struct GatewayNetworkTarget
{
    QString iedName;
    QString networkLeg;

    bool isValid() const;
};

/// 解析 Gate.LD0.<IED>.netAErr/netBErr/netErr；netErr 按 A 网处理。
GatewayNetworkTarget gatewayNetworkTarget(const QString &reference);
