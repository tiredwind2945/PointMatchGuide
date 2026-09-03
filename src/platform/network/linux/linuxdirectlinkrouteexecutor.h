#pragma once

#include "platform/network/linux/linuxdirectlinkroutepolicy.h"

namespace LinuxDirectLinkRouteExecutor {

/// 仅由提权子进程调用，串行执行并在任一修改失败时回滚。
QString apply(const LinuxDirectLinkRouteConfig &config);

} // namespace LinuxDirectLinkRouteExecutor

namespace LinuxDirectLinkRouteHelper = LinuxDirectLinkRouteExecutor;
