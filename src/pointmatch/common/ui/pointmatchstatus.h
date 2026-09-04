#pragma once

#include <QString>

class QFrame;
class QLabel;

/// 主界面内嵌对点模式共享的操作反馈级别。
enum class PointMatchStatusLevel
{
    Ready,
    Running,
    Success,
    Warning,
    Error
};

/// 固定在“数据模拟”页底部的共享操作反馈控件集合。
struct PointMatchStatusView
{
    QFrame *container = nullptr;
    QLabel *level = nullptr;
    QLabel *source = nullptr;
    QLabel *summary = nullptr;
    QLabel *detail = nullptr;
    QLabel *time = nullptr;
};

/// 三种内嵌对点模式共用的状态栏投影。
///
/// 当前模式由 App 层激活；非当前模式的后台刷新不会覆盖用户正在查看的消息。
namespace PointMatchStatus {

void activate(const PointMatchStatusView &view,
              const QString &sourceKey,
              const QString &sourceLabel,
              const QString &summary,
              const QString &detail);

bool show(const PointMatchStatusView &view,
          const QString &sourceKey,
          const QString &sourceLabel,
          PointMatchStatusLevel level,
          const QString &summary,
          const QString &detail = {});

QString fullText(const PointMatchStatusView &view);

} // namespace PointMatchStatus
