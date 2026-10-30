#pragma once

#include <QAbstractNativeEventFilter>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>

// Platform window chrome for Qt Quick; no project dependencies.
class QuickWindowChrome : public QQuickItem, public QAbstractNativeEventFilter
{
    Q_OBJECT
    Q_PROPERTY(QQuickItem *titleBar READ titleBar WRITE setTitleBar NOTIFY controlsChanged)
    Q_PROPERTY(QQuickItem *minimizeButton READ minimizeButton WRITE setMinimizeButton NOTIFY controlsChanged)
    Q_PROPERTY(QQuickItem *maximizeButton READ maximizeButton WRITE setMaximizeButton NOTIFY controlsChanged)
    Q_PROPERTY(QQuickItem *closeButton READ closeButton WRITE setCloseButton NOTIFY controlsChanged)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged)
    Q_PROPERTY(int cornerRadius READ cornerRadius WRITE setCornerRadius NOTIFY cornerRadiusChanged)
    Q_PROPERTY(int resizeInset READ resizeInset WRITE setResizeInset NOTIFY resizeInsetChanged)
    Q_PROPERTY(bool nativeEnabled READ nativeEnabled CONSTANT)
    Q_PROPERTY(bool captionHovered READ captionHovered NOTIFY captionHoveredChanged)
    Q_PROPERTY(bool maximizeHovered READ maximizeHovered NOTIFY maximizeInteractionChanged)
    Q_PROPERTY(bool maximizePressed READ maximizePressed NOTIFY maximizeInteractionChanged)
public:
    enum class HitRegion { Client, Caption, Maximize, Left, Right, Top, Bottom,
                           TopLeft, TopRight, BottomLeft, BottomRight };
    explicit QuickWindowChrome(QQuickItem *parent = nullptr);
    ~QuickWindowChrome() override;
    QQuickItem *titleBar() const { return m_titleBar; }
    QQuickItem *minimizeButton() const { return m_minimizeButton; }
    QQuickItem *maximizeButton() const { return m_maximizeButton; }
    QQuickItem *closeButton() const { return m_closeButton; }
    void setTitleBar(QQuickItem *item);
    void setMinimizeButton(QQuickItem *item);
    void setMaximizeButton(QQuickItem *item);
    void setCloseButton(QQuickItem *item);
    bool dark() const { return m_dark; }
    void setDark(bool dark);
    int cornerRadius() const { return m_cornerRadius; }
    void setCornerRadius(int radius);
    int resizeInset() const { return m_resizeInset; }
    void setResizeInset(int inset);
    bool nativeEnabled() const;
    bool captionHovered() const { return m_captionHovered; }
    bool maximizeHovered() const { return m_maximizeHovered; }
    bool maximizePressed() const { return m_maximizePressed; }
    // All positions are logical client coordinates, after native DPI conversion.
    HitRegion hitTest(const QPointF &position, const QSizeF &border,
                      bool maximized, bool fullScreen) const;
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;
signals:
    void controlsChanged();
    void darkChanged();
    void cornerRadiusChanged();
    void resizeInsetChanged();
    void captionHoveredChanged();
    void maximizeInteractionChanged();
    void maximizeClicked();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void attachWindow(QQuickWindow *window);
    void applyPlatformStyle();
    void updateWindowMask();
    bool containsItemAt(QQuickItem *item, const QPointF &position) const;
    void setCaptionHovered(bool hovered);
    void setMaximizeHovered(bool hovered);
    void cancelMaximizePress();
    void showSystemMenu(const QPoint &position);
    QPointF fromNativeClientPosition(const QPoint &position) const;
    QPointer<QQuickWindow> m_window;
    QPointer<QQuickItem> m_titleBar;
    QPointer<QQuickItem> m_minimizeButton;
    QPointer<QQuickItem> m_maximizeButton;
    QPointer<QQuickItem> m_closeButton;
    quintptr m_nativeWindowId = 0;
    bool m_dark = false;
    int m_cornerRadius = 12;
    int m_resizeInset = 0;
    bool m_nativeRoundedCorners = false;
    bool m_maskApplied = false;
    bool m_captionHovered = false;
    bool m_maximizeHovered = false;
    bool m_maximizePressed = false;
};
