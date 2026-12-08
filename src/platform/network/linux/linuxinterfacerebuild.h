#pragma once

#include "platform/network/common/networkinterfacerebuild.h"
#include <QByteArray>

namespace LinuxInterfaceRebuild {
struct Result { bool ok = false; QByteArray output; QString error; };
using Runner = std::function<Result(const QString &, const QStringList &, const QByteArray &)>;
// 所有命令通过受信任的程序名和参数数组执行，不经 shell。
NetworkInterfaceRebuild::Backend backend(const Runner &runner);
Runner systemRunner();
QString validateAddressOwnership(const QVector<NetworkInterfaceRebuild::Target> &targets, const Runner &runner);
// 一次性替换所选网卡的 IPv4；失败立即停止，不恢复或回滚。
QString replaceIpv4(const QVector<NetworkInterfaceRebuild::Target> &targets, const Runner &runner,
                    const std::function<QString()> &beforeClear = {});
// Under the network transaction lock, reserve an unused table for IED-source routes.
QString assignDirectRoutingTable(QVector<NetworkInterfaceRebuild::Target> *targets, const Runner &runner);
QString partitionLegacyState(const QJsonObject &state, const QStringList &selectedCards, QJsonObject *remaining,
                             bool keepGlobalParameters = false);
}
