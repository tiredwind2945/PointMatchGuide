#include "ui/widgets/themepreviewbutton.h"

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QPixmap>
#include <QPainter>
#include <QEvent>
#include <QTimer>

namespace {
// 保留现有 SVG 轮廓，只以控件当前前景色着色，确保浅/深背景都可辨认。
QIcon themedIcon(const QString &name, const QColor &color)
{
    QPixmap pixmap(":/theme/" + name + ".svg");
    if (pixmap.isNull()) return {};
    QPainter painter(&pixmap);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pixmap.rect(), color);
    painter.end();
    return QIcon(pixmap);
}
}

ThemePreviewMenu::ThemePreviewMenu(QWidget *parent)
    : QMenu(parent)
{
}

void ThemePreviewMenu::paintEvent(QPaintEvent *event)
{
    QMenu::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(palette().color(QPalette::Link), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    for (auto *action : actions()) {
        if (action->isVisible() && action->isChecked()) {
            const QRect row = actionGeometry(action);
            // 菜单可能由 min-width 扩宽，不能以文字项的自然宽度计算右边距。
            const QPoint origin(width() - 30, row.center().y() - 7);
            painter.drawPolyline(QPolygon({origin + QPoint(2, 8), origin + QPoint(6, 12),
                                           origin + QPoint(14, 3)}));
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
    setAccessibleName(tr("切换主题"));
    setProperty("role", "toolbar");
    setCursor(Qt::PointingHandCursor);
    // 局部样式仅保留图标按钮的几何约束，颜色完全继承全局主题。
    setStyleSheet(QStringLiteral(
        "QToolButton { padding: 0; }"
        "QToolButton::menu-indicator { image: none; width: 0; height: 0; }"));

    m_menu->setObjectName(QStringLiteral("menu_theme"));
    m_menu->setStyleSheet(QStringLiteral(
        "QMenu { border-radius: 7px; padding: 5px 0; min-width: 208px; font-size: 16px; }"
        "QMenu::item { padding: 9px 38px 9px 36px; }"
        "QMenu::icon { left: 14px; }"
        "QMenu::icon:checked { background: transparent; border: none; }"
        "QMenu::indicator { width: 0; image: none; }"));

    qRegisterMetaType<AppTheme>();
    // QAction 的互斥组只负责交互，实际选中态由 ThemeManager 回写。
    m_actionGroup->setExclusive(true);
    auto *standard = m_menu->addAction(QIcon(QPixmap(QStringLiteral(":/theme/palettemenu.svg"))),
                                       tr("标准"));
    auto *light = m_menu->addAction(QIcon(QPixmap(QStringLiteral(":/theme/sun.svg"))),
                                    tr("浅色模式"));
    auto *dark = m_menu->addAction(QIcon(QPixmap(QStringLiteral(":/theme/moon.svg"))),
                                   tr("深色模式"));
    light->setObjectName(QStringLiteral("act_theme_light"));
    dark->setObjectName(QStringLiteral("act_theme_dark"));
    standard->setObjectName(QStringLiteral("act_theme_standard"));
    standard->setData(QVariant::fromValue(AppTheme::Standard));
    light->setData(QVariant::fromValue(AppTheme::Light));
    dark->setData(QVariant::fromValue(AppTheme::Dark));
    standard->setProperty("themeIcon", "palettemenu");
    light->setProperty("themeIcon", "sun");
    dark->setProperty("themeIcon", "moon");
    for (auto *action : {standard, light, dark}) {
        action->setCheckable(true);
        m_actionGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, action]() {
            emit themeRequested(action->data().value<AppTheme>());
        });
    }
    setMenu(m_menu.get());
    setCurrentTheme(AppTheme::Standard);
    refreshIcons();
}

ThemePreviewButton::~ThemePreviewButton() = default;

void ThemePreviewButton::changeEvent(QEvent *event)
{
    QToolButton::changeEvent(event);
    if (m_iconsPending || (event->type() != QEvent::PaletteChange && event->type() != QEvent::StyleChange))
        return;
    m_iconsPending = true;
    QTimer::singleShot(0, this, [this]() {
        refreshIcons();
        m_iconsPending = false;
    });
}

void ThemePreviewButton::refreshIcons()
{
    ensurePolished();
    m_menu->ensurePolished();
    setIcon(themedIcon("palette", palette().color(QPalette::ButtonText)));
    for (auto *action : m_menu->actions())
        action->setIcon(themedIcon(action->property("themeIcon").toString(),
                                  m_menu->palette().color(QPalette::Text)));
}

void ThemePreviewButton::setCurrentTheme(AppTheme theme)
{
    for (auto *action : m_actionGroup->actions()) {
        if (action->data().value<AppTheme>() != theme) continue;
        m_current = theme;
        action->setChecked(true);
        setToolTip(tr("切换主题（当前：%1）").arg(action->text()));
        m_menu->update();
        return;
    }
}
