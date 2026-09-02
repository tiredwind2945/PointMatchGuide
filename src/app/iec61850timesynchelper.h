#pragma once

#include "core/iec61850timesyncconfig.h"

#include <QString>

struct ManagedNetworkFeedback;
struct ReceiverNetworkPlan;

namespace Iec61850TimeSyncHelper {

/// 在已提权的辅助进程内执行一次系统时钟校准，并把测量结果写入反馈。
QString synchronizeSystemClock(const Iec61850TimeSyncConfig &config,
                               const ReceiverNetworkPlan &plan,
                               ManagedNetworkFeedback *feedback);

} // namespace Iec61850TimeSyncHelper
