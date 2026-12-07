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
// Under the network transaction lock, reserve an unused table for IED-source routes.
QString assignDirectRoutingTable(QVector<NetworkInterfaceRebuild::Target> *targets, const Runner &runner);
QString partitionLegacyState(const QJsonObject &state, const QStringList &selectedCards, QJsonObject *remaining);
QString preserveLegacyStateFor104(const QJsonObject &state, const QStringList &selectedCards, QJsonObject *remaining);
}
