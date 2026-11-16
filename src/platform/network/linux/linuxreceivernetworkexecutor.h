#pragma once
#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/common/managednetworktransaction.h"
#include "platform/network/common/networkstaticconfiguration.h"

namespace LinuxReceiverNetworkExecutor {
// 独立 root 子进程入口；空方案用于显式恢复，普通 UI 线程不得直接调用。
QString apply(const ReceiverNetworkPlan &plan, bool restoreOnly, ManagedNetworkFeedback *feedback = nullptr,
              const std::function<QString()> &beforeCommit = {});
QString applyStatic104(const QVector<NetworkStaticConfiguration::Settings> &settings);
} // namespace LinuxReceiverNetworkExecutor
