#pragma once
#include "core/receivernetworkplan.h"
#include "core/managednetworktransaction.h"
#include <QMap>

namespace WindowsReceiverNetworkExecutor {
// 仅在独立管理员助手内调用；所有系统操作采用 IP Helper API，不运行脚本。
QString apply(const ReceiverNetworkPlan &plan, bool restoreOnly, ManagedNetworkFeedback *feedback = nullptr);
// 只读探测，用于无提权冒烟测试，不增删任何系统网络资源。
QString inspect(QMap<QString, QString> *interfaces);
} // namespace WindowsReceiverNetworkExecutor

namespace WindowsReceiverNetworkHelper = WindowsReceiverNetworkExecutor;
