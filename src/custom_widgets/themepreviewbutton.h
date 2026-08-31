#pragma once

#include <QToolButton>
#include <QMenu>
#include <memory>

class QActionGroup;

/// 原生 QMenu 带图标时会省略右侧勾选，单独绘制预览标记以保持跨平台一致。
class ThemePreviewMenu : public QMenu
{
public:
    explicit ThemePreviewMenu(QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *event) override;
};

/// 主题入口外观预览：仅展示菜单选中态，不读取/保存设置或修改应用主题。
class ThemePreviewButton : public QToolButton
{
    Q_OBJECT
public:
    explicit ThemePreviewButton(QWidget *parent = nullptr);
    ~ThemePreviewButton() override;

private:
    std::unique_ptr<ThemePreviewMenu> m_menu;
    std::unique_ptr<QActionGroup> m_actionGroup;
};
