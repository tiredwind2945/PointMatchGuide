#pragma once

#include "iec61850networkvalidation.h"
#include "networkdhcpconfiguration.h"
#include "networkinterfacequery.h"
#include <QJsonObject>

// 静态设置替换所选网卡原有 IPv4 配置；不修改 DNS。
namespace NetworkStaticConfiguration {
using Settings = Iec61850NetworkSettings;
using Result = NetworkDhcpConfiguration::Result;
using Runner = NetworkDhcpConfiguration::Runner;
QString validate(const Settings &settings);
QString verify(const Settings &settings, const NetworkInterfaceInfo &actual);
QJsonObject encode(const Settings &settings);
bool decode(const QJsonObject &object, Settings *settings);
Result apply(const Settings &settings, const Runner &runner);
Result apply(const Settings &settings);
}
