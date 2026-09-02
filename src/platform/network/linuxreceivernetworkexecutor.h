#pragma once
#include "core/receivernetworkplan.h"
#include "core/managednetworktransaction.h"

namespace LinuxReceiverNetworkExecutor {
// 独立 root 子进程入口；空方案用于显式恢复，普通 UI 线程不得直接调用。
QString apply(const ReceiverNetworkPlan &plan, bool restoreOnly, ManagedNetworkFeedback *feedback = nullptr);
} // namespace LinuxReceiverNetworkExecutor

namespace LinuxReceiverNetworkHelper = LinuxReceiverNetworkExecutor;
