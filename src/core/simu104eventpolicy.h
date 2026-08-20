#pragma once

#include <QString>

/// 主站模拟页只显示统一的总召开始/结束，协议层总召过程事件由控制器过滤。
inline bool shouldSuppressSimu104ProtocolEvent(const QString &event)
{
    return event.contains(QStringLiteral("总召"));
}

/// 总召期间不逐点显示接收事件，避免事件列表和选中行持续跳动。
inline bool shouldDisplaySimu104ReceivedData(bool giInProgress)
{
    return !giInProgress;
}
