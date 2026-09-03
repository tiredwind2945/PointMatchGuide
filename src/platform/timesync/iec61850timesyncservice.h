#pragma once

#include "platform/network/common/iec61850timesyncconfig.h"

#include <QJsonObject>
#include <QString>

struct ManagedNetworkFeedback;
struct ReceiverNetworkPlan;

namespace Iec61850TimeSyncService {

/// 对“请求已发出但零响应”的静默丢包生成现场排查提示；无法把 ACL 与链路故障
/// 判定为唯一原因时返回带边界说明的推断，其他结果返回空字符串。
QString noResponseDiagnosis(const QJsonObject &outcome);

/// 在已提权的辅助进程内执行一次系统时钟校准，并把测量结果写入反馈。
QString synchronizeSystemClock(const Iec61850TimeSyncConfig &config,
                               const ReceiverNetworkPlan &plan,
                               ManagedNetworkFeedback *feedback);

} // namespace Iec61850TimeSyncService

// 迁移期兼容旧调用名；新代码统一使用 Iec61850TimeSyncService。
namespace Iec61850TimeSyncHelper = Iec61850TimeSyncService;
