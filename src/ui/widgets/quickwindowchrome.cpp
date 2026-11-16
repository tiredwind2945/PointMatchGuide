#include "quickwindowchrome.h"

#include <QCoreApplication>
#include <QPainterPath>
#include <QPlatformSurfaceEvent>
#include <QRegion>
#include <QTimer>
#include <qqml.h>

namespace {
void registerQuickWindowChrome()
{
    qmlRegisterType<QuickWindowChrome>("PointMatch.Window", 1, 0, "NativeWindowChrome");
}
}
Q_COREAPP_STARTUP_FUNCTION(registerQuickWindowChrome)

QuickWindowChrome::QuickWindowChrome(QQuickItem *parent) : QQuickItem(parent)
{
    connect(this, &QQuickItem::windowChanged, this, &QuickWindowChrome::attachWindow);
    attachWindow(window());
}

QuickWindowChrome::~QuickWindowChrome()
{
    // The base item detaches after this object's members have been destroyed.
    disconnect(this, &QQuickItem::windowChanged, this, &QuickWindowChrome::attachWindow);
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
        if (m_maskApplied) m_window->setMask({});
    }
}

void QuickWindowChrome::setCornerRadius(int radius)
{
    radius = qMax(0, radius);
    if (m_cornerRadius == radius) return;
    m_cornerRadius = radius;
    emit cornerRadiusChanged();
    updateWindowMask();
}

void QuickWindowChrome::attachWindow(QQuickWindow *window)
{
    if (m_window == window) return;
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
        if (m_maskApplied) m_window->setMask({});
    }
    m_maskApplied = false;
    m_window = window;
    if (m_window) {
        m_window->installEventFilter(this);
        connect(m_window, &QWindow::widthChanged, this, &QuickWindowChrome::updateWindowMask);
        connect(m_window, &QWindow::heightChanged, this, &QuickWindowChrome::updateWindowMask);
        connect(m_window, &QWindow::windowStateChanged, this, &QuickWindowChrome::updateWindowMask);
        updateWindowMask();
        QTimer::singleShot(0, this, &QuickWindowChrome::updateWindowMask);
    }
}

bool QuickWindowChrome::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_window) {
        if (event->type() == QEvent::Show || event->type() == QEvent::WindowStateChange) {
            updateWindowMask();
            QTimer::singleShot(0, this, &QuickWindowChrome::updateWindowMask);
        } else if (event->type() == QEvent::PlatformSurface) {
            const auto *surface = static_cast<QPlatformSurfaceEvent *>(event);
            if (surface->surfaceEventType() != QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
                QTimer::singleShot(0, this, &QuickWindowChrome::updateWindowMask);
        }
    }
    return QQuickItem::eventFilter(watched, event);
}

void QuickWindowChrome::updateWindowMask()
{
    if (!m_window) return;
    QRegion mask;
    if (m_cornerRadius > 0 && m_window->flags().testFlag(Qt::FramelessWindowHint)
        && m_window->windowState() != Qt::WindowMaximized
        && m_window->windowState() != Qt::WindowFullScreen
        && m_window->width() > 0 && m_window->height() > 0) {
        const qreal radius = qMin(qreal(m_cornerRadius),
                                  qMin(m_window->width(), m_window->height()) / 2.0);
        QPainterPath outline;
        outline.addRoundedRect(QRectF(QPointF(), m_window->size()), radius, radius);
        mask = QRegion(outline.toFillPolygon().toPolygon());
    }
    if (m_maskApplied || !mask.isEmpty()) {
        if (m_window->mask() != mask) m_window->setMask(mask);
        m_maskApplied = !mask.isEmpty();
    }
}
