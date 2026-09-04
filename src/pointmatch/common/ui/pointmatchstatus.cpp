#include "pointmatchstatus.h"

#include <QDateTime>
#include <QFrame>
#include <QLabel>
#include <QSizePolicy>
#include <QStyle>
#include <QVariant>

namespace {

constexpr const char *kActiveSourceProperty = "pointMatchActiveStatusSource";

QString levelText(PointMatchStatusLevel level)
{
    switch (level) {
    case PointMatchStatusLevel::Ready: return QStringLiteral("● 就绪");
    case PointMatchStatusLevel::Running: return QStringLiteral("● 进行中");
    case PointMatchStatusLevel::Success: return QStringLiteral("● 完成");
    case PointMatchStatusLevel::Warning: return QStringLiteral("● 注意");
    case PointMatchStatusLevel::Error: return QStringLiteral("● 错误");
    }
    return QStringLiteral("● 就绪");
}

QString levelState(PointMatchStatusLevel level)
{
    switch (level) {
    case PointMatchStatusLevel::Ready: return QStringLiteral("inactive");
    case PointMatchStatusLevel::Running: return QStringLiteral("loading");
    case PointMatchStatusLevel::Success: return QStringLiteral("success");
    case PointMatchStatusLevel::Warning: return QStringLiteral("pending");
    case PointMatchStatusLevel::Error: return QStringLiteral("error");
    }
    return QStringLiteral("inactive");
}

void refreshDynamicStyle(QWidget *widget)
{
    if (!widget)
        return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

bool isComplete(const PointMatchStatusView &view)
{
    return view.container && view.level && view.source && view.summary
        && view.detail && view.time;
}

void makeMessageLabelShrinkable(QLabel *label)
{
    QSizePolicy policy = label->sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Ignored);
    label->setSizePolicy(policy);
    label->setMinimumWidth(0);
}

} // namespace

void PointMatchStatus::activate(const PointMatchStatusView &view,
                                const QString &sourceKey,
                                const QString &sourceLabel,
                                const QString &summary,
                                const QString &detail)
{
    if (!isComplete(view))
        return;
    // 详情可能包含点名、Reference 和处理建议。忽略其横向 sizeHint，避免长消息
    // 撑宽整个主页面并把同页操作按钮挤出窗口；完整文本仍保留在悬浮提示中。
    makeMessageLabelShrinkable(view.summary);
    makeMessageLabelShrinkable(view.detail);
    const QString previous = view.container->property(kActiveSourceProperty).toString();
    view.container->setProperty(kActiveSourceProperty, sourceKey);
    view.container->show();
    if (previous != sourceKey || view.summary->text().isEmpty()) {
        show(view, sourceKey, sourceLabel, PointMatchStatusLevel::Ready, summary, detail);
    }
}

bool PointMatchStatus::show(const PointMatchStatusView &view,
                            const QString &sourceKey,
                            const QString &sourceLabel,
                            PointMatchStatusLevel level,
                            const QString &summary,
                            const QString &detail)
{
    if (!isComplete(view)
        || view.container->property(kActiveSourceProperty).toString() != sourceKey) {
        return false;
    }

    view.level->setText(levelText(level));
    view.level->setProperty("state", levelState(level));
    // 离屏测试和尚未展示的页面不需要立即重绘；可见时才刷新动态属性样式，
    // 避免隐藏控件反复触发字体与主题资源加载。
    if (view.container->window()->isVisible())
        refreshDynamicStyle(view.level);
    view.source->setText(sourceLabel);
    view.summary->setText(summary.trimmed());
    view.detail->setText(detail.trimmed().isEmpty() ? QStringLiteral("—") : detail.trimmed());
    view.time->setText(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")));

    const QString tooltip = fullText(view);
    view.container->setToolTip(tooltip);
    view.level->setToolTip(tooltip);
    view.source->setToolTip(tooltip);
    view.summary->setToolTip(tooltip);
    view.detail->setToolTip(tooltip);
    view.time->setToolTip(tooltip);
    return true;
}

QString PointMatchStatus::fullText(const PointMatchStatusView &view)
{
    if (!isComplete(view))
        return {};
    return QStringLiteral("%1  %2  %3\n%4\n更新时间：%5")
        .arg(view.level->text(), view.source->text(), view.summary->text(),
             view.detail->text(), view.time->text());
}
