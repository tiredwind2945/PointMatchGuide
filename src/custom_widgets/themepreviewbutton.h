#pragma once

#include "custom_widgets/apptheme.h"
#include <QToolButton>
#include <QMenu>
#include <memory>

class QActionGroup;

/// 原生 QMenu 带图标时会省略右侧勾选，单独绘制标记以保持跨平台一致。
class ThemePreviewMenu : public QMenu
{
public:
    explicit ThemePreviewMenu(QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *event) override;
};

/// 三种主题的选择入口；只发送选择请求，由 UI 层负责应用和保存设置。
class ThemePreviewButton : public QToolButton
{
    Q_OBJECT
public:
    explicit ThemePreviewButton(QWidget *parent = nullptr);
    ~ThemePreviewButton() override;
    AppTheme currentTheme() const { return m_current; }

public slots:
    void setCurrentTheme(AppTheme theme);

signals:
    void themeRequested(AppTheme theme);

protected:
    void changeEvent(QEvent *event) override;

private:
    void refreshIcons();
    bool m_iconsPending = false;
    AppTheme m_current = AppTheme::Standard;
    std::unique_ptr<ThemePreviewMenu> m_menu;
    std::unique_ptr<QActionGroup> m_actionGroup;
};
