#include "quickwindowchrome.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QPlatformSurfaceEvent>
#include <QPainterPath>
#include <QRegion>
#include <QTimer>
#include <qqml.h>
#include <cmath>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <windowsx.h>
#  include <dwmapi.h>
#endif

namespace {
void registerQuickWindowChrome()
{
    qmlRegisterType<QuickWindowChrome>("PointMatch.Window", 1, 0, "NativeWindowChrome");
}
#ifdef Q_OS_WIN
UINT dpiForWindow(HWND window)
{
    using GetDpiForWindowFunction = UINT(WINAPI *)(HWND);
    static const auto getDpiForWindow = reinterpret_cast<GetDpiForWindowFunction>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    return getDpiForWindow ? getDpiForWindow(window) : USER_DEFAULT_SCREEN_DPI;
}

int systemMetricForDpi(int metric, UINT dpi)
{
    using GetSystemMetricsForDpiFunction = int(WINAPI *)(int, UINT);
    static const auto getSystemMetricsForDpi =
        reinterpret_cast<GetSystemMetricsForDpiFunction>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"),
                           "GetSystemMetricsForDpi"));
    if (getSystemMetricsForDpi)
        return getSystemMetricsForDpi(metric, dpi);
    return MulDiv(GetSystemMetrics(metric), int(dpi), USER_DEFAULT_SCREEN_DPI);
}
#endif

} // namespace
Q_COREAPP_STARTUP_FUNCTION(registerQuickWindowChrome)

QuickWindowChrome::QuickWindowChrome(QQuickItem *parent) : QQuickItem(parent)
{
    QCoreApplication::instance()->installNativeEventFilter(this);
    connect(this, &QQuickItem::windowChanged, this, &QuickWindowChrome::attachWindow);
    attachWindow(window());
}

QuickWindowChrome::~QuickWindowChrome()
{
    // QQuickItem emits windowChanged while its base destructor detaches the item,
    // after this class's QPointer members have already been destroyed.
    disconnect(this, &QQuickItem::windowChanged, this, &QuickWindowChrome::attachWindow);
    cancelMaximizePress();
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
        if (m_maskApplied) m_window->setMask({});
    }
    QCoreApplication::instance()->removeNativeEventFilter(this);
}

void QuickWindowChrome::setTitleBar(QQuickItem *item)
{
    if (m_titleBar == item) return;
    m_titleBar = item;
    emit controlsChanged();
}
void QuickWindowChrome::setMinimizeButton(QQuickItem *item)
{
    if (m_minimizeButton == item) return;
    m_minimizeButton = item;
    emit controlsChanged();
}
void QuickWindowChrome::setMaximizeButton(QQuickItem *item)
{
    if (m_maximizeButton == item) return;
    cancelMaximizePress();
    m_maximizeButton = item;
    emit controlsChanged();
}
void QuickWindowChrome::setCloseButton(QQuickItem *item)
{
    if (m_closeButton == item) return;
    m_closeButton = item;
    emit controlsChanged();
}
void QuickWindowChrome::setDark(bool dark)
{
    if (m_dark == dark) return;
    m_dark = dark;
    emit darkChanged();
    applyPlatformStyle();
}

void QuickWindowChrome::setCornerRadius(int radius)
{
    radius = qMax(0, radius);
    if (m_cornerRadius == radius) return;
    m_cornerRadius = radius;
    emit cornerRadiusChanged();
    applyPlatformStyle();
}

void QuickWindowChrome::setResizeInset(int inset)
{
    inset = qMax(0, inset);
    if (m_resizeInset == inset) return;
    m_resizeInset = inset;
    emit resizeInsetChanged();
}

bool QuickWindowChrome::nativeEnabled() const
{
#ifdef Q_OS_WIN
    return QGuiApplication::platformName() == QLatin1String("windows");
#else
    return false;
#endif
}

void QuickWindowChrome::attachWindow(QQuickWindow *window)
{
    if (m_window == window) return;
    cancelMaximizePress();
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
        if (m_maskApplied) m_window->setMask({});
    }
    m_maskApplied = false;
    m_nativeRoundedCorners = false;
    m_nativeWindowId = 0;
    m_window = window;
    if (m_window) {
        m_window->installEventFilter(this);
        connect(m_window, &QWindow::widthChanged, this, &QuickWindowChrome::updateWindowMask);
        connect(m_window, &QWindow::heightChanged, this, &QuickWindowChrome::updateWindowMask);
        connect(m_window, &QWindow::windowStateChanged, this, &QuickWindowChrome::updateWindowMask);
        updateWindowMask();
        QTimer::singleShot(0, this, &QuickWindowChrome::applyPlatformStyle);
    }
}

bool QuickWindowChrome::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_window) {
        if (event->type() == QEvent::Show || event->type() == QEvent::WindowStateChange) {
            cancelMaximizePress();
            updateWindowMask();
            QTimer::singleShot(0, this, &QuickWindowChrome::applyPlatformStyle);
        } else if (event->type() == QEvent::PlatformSurface) {
            const auto *surface = static_cast<QPlatformSurfaceEvent *>(event);
            if (surface->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
                cancelMaximizePress();
                m_nativeWindowId = 0;
            } else {
                QTimer::singleShot(0, this, &QuickWindowChrome::applyPlatformStyle);
            }
        }
    }
    return QQuickItem::eventFilter(watched, event);
}

void QuickWindowChrome::updateWindowMask()
{
    if (!m_window) return;
    QRegion mask;
    // Clip the whole native surface, including title/status bars and modal dimmers.
    // Win11 keeps DWM's antialiased corners and shadow; X11/Win10 use a shape mask.
    if (!m_nativeRoundedCorners && m_cornerRadius > 0
        && m_window->flags().testFlag(Qt::FramelessWindowHint)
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

bool QuickWindowChrome::containsItemAt(QQuickItem *item, const QPointF &position) const
{
    return m_window && item && item->window() == m_window && item->isVisible()
        && item->contains(item->mapFromScene(position));
}

QuickWindowChrome::HitRegion QuickWindowChrome::hitTest(
    const QPointF &position, const QSizeF &border, bool maximized, bool fullScreen) const
{
    if (!m_window || !isVisible() || !isEnabled() || fullScreen
        || position.x() < 0 || position.y() < 0
        || position.x() >= m_window->width() || position.y() >= m_window->height())
        return HitRegion::Client;
    // Native maximize hits enable Win11 Snap Layouts; other buttons stay QML input.
    if (containsItemAt(m_maximizeButton, position))
        return m_maximizeButton->isEnabled() ? HitRegion::Maximize : HitRegion::Client;
    if (containsItemAt(m_minimizeButton, position) || containsItemAt(m_closeButton, position))
        return HitRegion::Client;
    if (!maximized) {
        const bool left = position.x() < m_resizeInset + border.width();
        const bool right = position.x() >= m_window->width() - m_resizeInset - border.width();
        const bool top = position.y() < m_resizeInset + border.height();
        const bool bottom = position.y() >= m_window->height() - m_resizeInset - border.height();
        if (top && left) return HitRegion::TopLeft;
        if (top && right) return HitRegion::TopRight;
        if (bottom && left) return HitRegion::BottomLeft;
        if (bottom && right) return HitRegion::BottomRight;
        if (left) return HitRegion::Left;
        if (right) return HitRegion::Right;
        if (top) return HitRegion::Top;
        if (bottom) return HitRegion::Bottom;
    }
    return containsItemAt(m_titleBar, position) ? HitRegion::Caption : HitRegion::Client;
}

QPointF QuickWindowChrome::fromNativeClientPosition(const QPoint &position) const
{
    const qreal scale = m_window ? m_window->devicePixelRatio() : 1;
    return QPointF(position) / scale;
}

void QuickWindowChrome::setCaptionHovered(bool hovered)
{
    if (m_captionHovered == hovered) return;
    m_captionHovered = hovered;
    emit captionHoveredChanged();
}

void QuickWindowChrome::setMaximizeHovered(bool hovered)
{
    if (m_maximizeHovered == hovered) return;
    m_maximizeHovered = hovered;
    emit maximizeInteractionChanged();
}

void QuickWindowChrome::cancelMaximizePress()
{
    setCaptionHovered(false);
    const bool pressed = m_maximizePressed;
    const bool changed = pressed || m_maximizeHovered;
    m_maximizePressed = false;
    m_maximizeHovered = false;
    if (changed) emit maximizeInteractionChanged();
#ifdef Q_OS_WIN
    const HWND window = reinterpret_cast<HWND>(m_nativeWindowId);
    if (pressed && window && GetCapture() == window) ReleaseCapture();
#else
    Q_UNUSED(pressed)
#endif
}

void QuickWindowChrome::applyPlatformStyle()
{
#ifdef Q_OS_WIN
    if (!nativeEnabled() || !m_window || !m_window->handle()) {
        updateWindowMask();
        return;
    }

    const WId windowId = m_window->winId();
    const HWND window = reinterpret_cast<HWND>(windowId);
    if (!window)
        return;
    m_nativeWindowId = quintptr(windowId);

    LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    // 保留 WS_THICKFRAME，让 DWM 继续提供阴影、圆角、贴边和系统过渡动画；
    // WM_NCCALCSIZE 会移除它原本占用的可见非客户区，标题栏仍完全由 Qt Quick 绘制。
    style &= ~(WS_CAPTION | WS_BORDER | WS_DLGFRAME);
    // 无任务栏副屏上的最大化窗口也可能同时带
    // WindowFullScreen。原生 WS_MAXIMIZE 状态优先，不能撤销其缩放框架。
    if ((m_window->windowState() == Qt::WindowFullScreen) && !IsZoomed(window))
        style &= ~WS_THICKFRAME;
    else
        style |= WS_THICKFRAME;
    style |= WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;
    SetWindowLongPtrW(window, GWL_STYLE, style);
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                     | SWP_NOACTIVATE);

    // 显式撤销 DWM 客户区扩展，避免系统框架颜色侵入应用绘制区域。
    const MARGINS clientMargins{0, 0, 0, 0};
    DwmExtendFrameIntoClientArea(window, &clientMargins);

    // Win10 不支持圆角属性时使用窗口遮罩；Win11 保留系统圆角和阴影。
    const BOOL darkMode = m_dark;
    DwmSetWindowAttribute(window, static_cast<DWMWINDOWATTRIBUTE>(20), &darkMode,
                          sizeof(darkMode));
    const int roundCorners = m_cornerRadius > 0 ? 2 : 1; // DWMWCP_ROUND / DONOTROUND
    m_nativeRoundedCorners = SUCCEEDED(DwmSetWindowAttribute(
        window, static_cast<DWMWINDOWATTRIBUTE>(33), &roundCorners, sizeof(roundCorners)));
#endif
    updateWindowMask();
}

void QuickWindowChrome::showSystemMenu(const QPoint &globalPosition)
{
#ifdef Q_OS_WIN
    const HWND window = reinterpret_cast<HWND>(m_nativeWindowId);
    if (!window)
        return;
    HMENU systemMenu = GetSystemMenu(window, FALSE);
    if (!systemMenu)
        return;
    const int command = TrackPopupMenu(
        systemMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
        globalPosition.x(), globalPosition.y(), 0, window, nullptr);
    if (command)
        PostMessageW(window, WM_SYSCOMMAND, WPARAM(command), 0);
#else
    Q_UNUSED(globalPosition)
#endif
}

bool QuickWindowChrome::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
#ifdef Q_OS_WIN
    if (!nativeEnabled() || !m_window || !message || !result
        || (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")) {
        return false;
    }

    auto *nativeMessage = static_cast<MSG *>(message);
    const HWND window = reinterpret_cast<HWND>(m_nativeWindowId);
    if (!window || nativeMessage->hwnd != window)
        return false;

    switch (nativeMessage->message) {
    case WM_NCACTIVATE:
        // WS_THICKFRAME 保留系统交互，但边框由客户区绘制。失活时默认过程会
        // 重画灰色系统框架；lParam=-1 仅禁止这次非客户区重绘，不阻止激活切换。
        // 最小化窗口按 Win32 契约交还默认图标/标题处理。
        *result = qintptr(DefWindowProcW(window, WM_NCACTIVATE, nativeMessage->wParam,
                                     IsIconic(window) ? nativeMessage->lParam : LPARAM(-1)));
        return true;
    case WM_NCCALCSIZE:
        // 保留 WS_THICKFRAME 的 DWM/Aero 能力，但不为系统粗边框预留客户区内缩。
        // 返回完整建议矩形，使 Qt Quick 从窗口左上角开始绘制。
        *result = 0;
        return true;
    case WM_GETMINMAXINFO: {
        auto *minMaxInfo = reinterpret_cast<MINMAXINFO *>(nativeMessage->lParam);
        MONITORINFO monitorInfo{sizeof(MONITORINFO)};
        if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                            &monitorInfo)) {
            const RECT &workArea = monitorInfo.rcWork;
            const RECT &monitorArea = monitorInfo.rcMonitor;
            minMaxInfo->ptMaxPosition.x = workArea.left - monitorArea.left;
            minMaxInfo->ptMaxPosition.y = workArea.top - monitorArea.top;
            minMaxInfo->ptMaxSize.x = workArea.right - workArea.left;
            minMaxInfo->ptMaxSize.y = workArea.bottom - workArea.top;
        }
        const QSize minimum = m_window->minimumSize();
        const qreal scale = m_window->devicePixelRatio();
        minMaxInfo->ptMinTrackSize.x = LONG(std::ceil(minimum.width() * scale));
        minMaxInfo->ptMinTrackSize.y = LONG(std::ceil(minimum.height() * scale));
        *result = 0;
        return true;
    }
    case WM_NCHITTEST: {
        POINT position{GET_X_LPARAM(nativeMessage->lParam), GET_Y_LPARAM(nativeMessage->lParam)};
        if (!ScreenToClient(window, &position)) break;
        const UINT dpi = dpiForWindow(window);
        const qreal scale = m_window->devicePixelRatio();
        const QSizeF border(
            (systemMetricForDpi(SM_CXSIZEFRAME, dpi) + systemMetricForDpi(SM_CXPADDEDBORDER, dpi)) / scale,
            (systemMetricForDpi(SM_CYSIZEFRAME, dpi) + systemMetricForDpi(SM_CXPADDEDBORDER, dpi)) / scale);
        const bool maximized = IsZoomed(window);
        const auto region = hitTest(fromNativeClientPosition(QPoint(position.x, position.y)), border,
                                    maximized, m_window->windowState() == Qt::WindowFullScreen && !maximized);
        switch (region) {
        case HitRegion::Caption: *result = HTCAPTION; break;
        case HitRegion::Maximize: *result = HTMAXBUTTON; break;
        case HitRegion::Left: *result = HTLEFT; break;
        case HitRegion::Right: *result = HTRIGHT; break;
        case HitRegion::Top: *result = HTTOP; break;
        case HitRegion::Bottom: *result = HTBOTTOM; break;
        case HitRegion::TopLeft: *result = HTTOPLEFT; break;
        case HitRegion::TopRight: *result = HTTOPRIGHT; break;
        case HitRegion::BottomLeft: *result = HTBOTTOMLEFT; break;
        case HitRegion::BottomRight: *result = HTBOTTOMRIGHT; break;
        default: *result = HTCLIENT; break;
        }
        return true;
    }
    case WM_NCMOUSEMOVE: {
        setCaptionHovered(nativeMessage->wParam == HTCAPTION);
        setMaximizeHovered(nativeMessage->wParam == HTMAXBUTTON);
        TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT,
                                 window, 0};
        TrackMouseEvent(&tracking);
        // 保留 DWM 的悬停处理，使 Win11 能显示 Snap Layouts。
        LRESULT dwmResult = 0;
        if (DwmDefWindowProc(window, nativeMessage->message, nativeMessage->wParam,
                             nativeMessage->lParam, &dwmResult)) {
            *result = qintptr(dwmResult);
            return true;
        }
        break;
    }
    case WM_NCMOUSELEAVE: {
        setCaptionHovered(false);
        setMaximizeHovered(false);
        LRESULT dwmResult = 0;
        if (DwmDefWindowProc(window, nativeMessage->message, nativeMessage->wParam,
                             nativeMessage->lParam, &dwmResult)) {
            *result = qintptr(dwmResult);
            return true;
        }
        break;
    }
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (nativeMessage->wParam == HTMAXBUTTON && m_maximizeButton
            && m_maximizeButton->isEnabled()) {
            m_maximizePressed = true;
            emit maximizeInteractionChanged();
            SetCapture(window);
            *result = 0;
            return true;
        }
        break;
    case WM_MOUSEMOVE:
        if (m_maximizePressed) {
            const QPointF position = fromNativeClientPosition(QPoint(
                GET_X_LPARAM(nativeMessage->lParam), GET_Y_LPARAM(nativeMessage->lParam)));
            const bool inside = containsItemAt(m_maximizeButton, position);
            setMaximizeHovered(inside);
            *result = 0;
            return true;
        }
        break;
    case WM_LBUTTONUP:
    case WM_NCLBUTTONUP:
        if (m_maximizePressed) {
            POINT position{GET_X_LPARAM(nativeMessage->lParam),
                           GET_Y_LPARAM(nativeMessage->lParam)};
            const bool valid = nativeMessage->message == WM_LBUTTONUP
                || ScreenToClient(window, &position);
            const bool click = valid && containsItemAt(m_maximizeButton,
                fromNativeClientPosition(QPoint(position.x, position.y)));
            cancelMaximizePress();
            // 交给 QML 执行一次窗口操作，避免系统和 Qt 各切换一次。
            if (click && m_maximizeButton && m_maximizeButton->isEnabled())
                emit maximizeClicked();
            *result = 0;
            return true;
        }
        break;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        cancelMaximizePress();
        break;
    case WM_ACTIVATE:
        if (LOWORD(nativeMessage->wParam) == WA_INACTIVE)
            cancelMaximizePress();
        break;
    case WM_NCRBUTTONUP:
        if (nativeMessage->wParam == HTCAPTION) {
            showSystemMenu(QPoint(GET_X_LPARAM(nativeMessage->lParam),
                                  GET_Y_LPARAM(nativeMessage->lParam)));
            *result = 0;
            return true;
        }
        break;
    case WM_DWMCOMPOSITIONCHANGED:
    case WM_THEMECHANGED:
    case WM_SETTINGCHANGE:
    case WM_DPICHANGED:
        QTimer::singleShot(0, this, &QuickWindowChrome::applyPlatformStyle);
        break;
    default:
        break;
    }
#else
    Q_UNUSED(eventType)
    Q_UNUSED(message)
    Q_UNUSED(result)
#endif
    return false;
}
