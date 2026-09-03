#pragma once
#include "platform/network/common/managednetworktransaction.h"

namespace WindowsNetworkState {
// 管理员专用、机器级、易失注册表记录；锁覆盖读取、应用、回滚和提交。
QString transact(const QVector<ManagedNetworkResource> &desired,
                 ManagedNetworkTransaction::Backend backend, ManagedNetworkFeedback *feedback = nullptr);
}
