#include "themepreviewbutton.h"

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QPixmap>
#include <QPainter>

ThemePreviewMenu::ThemePreviewMenu(QWidget *parent)
    : QMenu(parent)
{
}

void ThemePreviewMenu::paintEvent(QPaintEvent *event)
{
    QMenu::paintEvent(event);
    QPainter painter(this);
    const QPixmap check(QStringLiteral(":/theme/check.svg"));
    for (auto *action : actions()) {
        if (action->isVisible() && action->isChecked()) {
            const QRect row = actionGeometry(action);
            // 菜单可能由 min-width 扩宽，不能以文字项的自然宽度计算右边距。
            painter.drawPixmap(QRect(width() - 30, row.center().y() - 7, 16, 16), check);
        }
    }
}

ThemePreviewButton::ThemePreviewButton(QWidget *parent)
    : QToolButton(parent)
    , m_menu(std::make_unique<ThemePreviewMenu>(this))
    , m_actionGroup(std::make_unique<QActionGroup>(this))
{
    setFixedSize(44, 34);
    setIcon(QIcon(QPixmap(QStringLiteral(":/theme/palette.svg"))));
    setIconSize(QSize(30, 20));
    setPopupMode(QToolButton::InstantPopup);
    setToolButtonStyle(Qt::ToolButtonIconOnly);
    setAccessibleName(tr("切换主题（外观预览）"));
    setToolTip(tr("主题外观预览：暂未实现主题切换"));
    setCursor(Qt::PointingHandCursor);
    // 局部样式保持示意图中的白底蓝边，不改动任何全局样式。
    setStyleSheet(QStringLiteral(
        "QToolButton { background: #FFFFFF; border: 1px solid #6C94FF;"
        " border-radius: 6px; padding: 0; }"
        "QToolButton:hover, QToolButton:pressed { background: #F0F5FF;"
        " border-color: #3977FF; }"
        "QToolButton:focus { border: 2px solid #3977FF; }"
        "QToolButton::menu-indicator { image: none; width: 0; height: 0; }"));

    m_menu->setObjectName(QStringLiteral("menu_theme_preview"));
    m_menu->setStyleSheet(QStringLiteral(
        "QMenu { background: #FFFFFF; color: #273449; border: 1px solid #DFE5EF;"
        " border-radius: 7px; padding: 5px 0; min-width: 208px; font-size: 13px; }"
        "QMenu::item { padding: 9px 38px 9px 36px; background: transparent; }"
        "QMenu::item:selected { background: #F1F5FF; color: #273449; }"
        "QMenu::icon { left: 14px; }"
        "QMenu::icon:checked { background: transparent; border: none; }"
        "QMenu::indicator { width: 0; image: none; }"));

    // 使用菜单自带的互斥勾选作视觉反馈；不连接任何主题切换业务。
    m_actionGroup->setExclusive(true);
    auto *light = m_menu->addAction(QIcon(QPixmap(QStringLiteral(":/theme/sun.svg"))),
                                    tr("浅色模式"));
    auto *dark = m_menu->addAction(QIcon(QPixmap(QStringLiteral(":/theme/moon.svg"))),
                                   tr("深色模式"));
    light->setObjectName(QStringLiteral("act_theme_light"));
    dark->setObjectName(QStringLiteral("act_theme_dark"));
    for (auto *action : {light, dark}) {
        action->setCheckable(true);
        m_actionGroup->addAction(action);
    }
    light->setChecked(true);
    setMenu(m_menu.get());
}

ThemePreviewButton::~ThemePreviewButton() = default;
