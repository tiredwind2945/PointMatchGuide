#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>

// 裁切无边框窗口的圆角；窗口拖动和缩放交由 QML 与桌面窗口系统处理。
class QuickWindowChrome : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(int cornerRadius READ cornerRadius WRITE setCornerRadius NOTIFY cornerRadiusChanged)
public:
    explicit QuickWindowChrome(QQuickItem *parent = nullptr);
    ~QuickWindowChrome() override;
    int cornerRadius() const { return m_cornerRadius; }
    void setCornerRadius(int radius);
signals:
    void cornerRadiusChanged();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void attachWindow(QQuickWindow *window);
    void updateWindowMask();
    QPointer<QQuickWindow> m_window;
    int m_cornerRadius = 12;
    bool m_maskApplied = false;
};
