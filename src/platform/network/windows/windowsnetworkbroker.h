#pragma once
#include <QStringList>
#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/common/iec61850timesyncconfig.h"
#include <functional>
#include "platform/network/common/managednetworktransaction.h"

namespace WindowsNetworkBroker {
// 返回 -1 表示不是本模块入口；普通 broker 等待 UAC 子进程及结构化结果，UI 用 QProcess 异步运行它。
int dispatch(const QStringList &arguments);
// 传输与实际网络应用分离；测试可注入无副作用 handler 验证真实子进程管道。
using Application = std::function<QString(const ReceiverNetworkPlan &,
    const Iec61850TimeSyncConfig &, bool, const QString &, ManagedNetworkFeedback *)>;
int serve(const QString &pipeName, const QString &serverPid, const Application &application);
int run(const QString &requestPath, const QString &helperFlag, bool requestElevation);
}
