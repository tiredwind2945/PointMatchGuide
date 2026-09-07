#pragma once

#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QVector>

class QLabel;
class QToolButton;
class QWidget;

/// 顶层应用窗口自定义标题栏的跨平台行为适配。
///
/// 标题栏视觉由 MainWindow 的 .ui 定义。Linux 和 Windows 均通过 Qt 系统接口
/// 发起窗口移动与缩放；Windows 原生消息只补齐最大化尺寸等平台行为。
class WindowChrome final : public QObject
{
public:
    WindowChrome(QWidget *window, QWidget *titleBar, QLabel *titleLabel,
                 QToolButton *minimizeButton, QToolButton *maximizeButton,
                 QToolButton *closeButton, QObject *parent = nullptr);

#ifdef Q_OS_WIN
    bool nativeEvent(const QByteArray &eventType, void *message, long *result);
#endif

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applyPlatformStyle();
    void createResizeHandles();
    void layoutResizeHandles();
    void refreshControlIcons();
    void showSystemMenu(const QPoint &globalPosition);
    void updateWindowState();
    void toggleMaximized();

    QPointer<QWidget> m_window;
    QPointer<QWidget> m_titleBar;
    QPointer<QLabel> m_titleLabel;
    QPointer<QToolButton> m_minimizeButton;
    QPointer<QToolButton> m_maximizeButton;
    QPointer<QToolButton> m_closeButton;
    QVector<QPointer<QWidget>> m_resizeHandles;
    QPoint m_titlePressPosition;
    quintptr m_nativeWindowId = 0;
    bool m_titlePressed = false;
};
