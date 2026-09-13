#include "windowchrome.h"

#include "ui/theme/themedicon.h"

#include <QAbstractButton>
#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPalette>
#include <QTimer>
#include <QToolButton>
#include <QWindow>
#include <QWidget>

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

constexpr int kResizeBorder = 7;
constexpr int kResizeCorner = 14;

class WindowResizeHandle final : public QWidget
{
public:
    WindowResizeHandle(QWidget *window, Qt::Edges edges, Qt::CursorShape cursor)
        : QWidget(window), m_window(window), m_edges(edges)
    {
        setObjectName(QStringLiteral("window_resize_handle"));
        setCursor(cursor);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_window && m_window->windowHandle()
            && m_window->windowHandle()->startSystemResize(m_edges)) {
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

private:
    QPointer<QWidget> m_window;
    Qt::Edges m_edges;
};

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

WindowChrome::WindowChrome(QWidget *window, QWidget *titleBar, QLabel *titleLabel,
                           QToolButton *minimizeButton, QToolButton *maximizeButton,
                           QToolButton *closeButton, QObject *parent)
    : QObject(parent)
    , m_window(window)
    , m_titleBar(titleBar)
    , m_titleLabel(titleLabel)
    , m_minimizeButton(minimizeButton)
    , m_maximizeButton(maximizeButton)
    , m_closeButton(closeButton)
{
    Q_ASSERT(m_window);
    Q_ASSERT(m_titleBar);
    Q_ASSERT(m_titleLabel);
    Q_ASSERT(m_minimizeButton);
    Q_ASSERT(m_maximizeButton);
    Q_ASSERT(m_closeButton);

    m_window->installEventFilter(this);
#ifdef Q_OS_LINUX
    m_titleBar->installEventFilter(this);
    m_titleBar->setMouseTracking(true);
#endif

    // 系统标题栏按钮不参与页面焦点链；避免鼠标点击后残留业务按钮的焦点描边。
    m_minimizeButton->setFocusPolicy(Qt::NoFocus);
    m_maximizeButton->setFocusPolicy(Qt::NoFocus);
    m_closeButton->setFocusPolicy(Qt::NoFocus);

    // 标题区中的图标和文本应与空白区一样参与窗口拖动；按钮仍接收点击。
    const auto titleChildren = m_titleBar->findChildren<QWidget *>();
    for (QWidget *child : titleChildren) {
        if (!qobject_cast<QAbstractButton *>(child))
            child->setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    connect(m_minimizeButton, &QToolButton::clicked, m_window, &QWidget::showMinimized);
    connect(m_maximizeButton, &QToolButton::clicked, this, &WindowChrome::toggleMaximized);
    connect(m_closeButton, &QToolButton::clicked, m_window, &QWidget::close);

#ifdef Q_OS_LINUX
    createResizeHandles();
#endif
    refreshControlIcons();
    updateWindowState();
    QTimer::singleShot(0, this, &WindowChrome::applyPlatformStyle);
}

bool WindowChrome::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_window || !m_titleBar)
        return QObject::eventFilter(watched, event);

    if (watched == m_window) {
        switch (event->type()) {
        case QEvent::Resize:
            layoutResizeHandles();
            break;
        case QEvent::Show:
        case QEvent::WinIdChange:
            layoutResizeHandles();
            QTimer::singleShot(0, this, &WindowChrome::applyPlatformStyle);
            break;
        case QEvent::WindowStateChange:
#ifdef Q_OS_WIN
            cancelMaximizePress();
#endif
            updateWindowState();
            layoutResizeHandles();
            break;
        case QEvent::WindowTitleChange:
            if (m_titleLabel) {
                m_titleLabel->setText(m_window->windowTitle());
                m_titleLabel->setToolTip(m_window->windowTitle());
            }
            break;
        case QEvent::PaletteChange:
        case QEvent::StyleChange:
            refreshControlIcons();
            QTimer::singleShot(0, this, &WindowChrome::applyPlatformStyle);
            break;
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

#ifdef Q_OS_LINUX
    if (watched == m_titleBar) {
        auto *mouseEvent = dynamic_cast<QMouseEvent *>(event);
        switch (event->type()) {
        case QEvent::MouseButtonDblClick:
            if (mouseEvent && mouseEvent->button() == Qt::LeftButton) {
                m_titlePressed = false;
                toggleMaximized();
                return true;
            }
            break;
        case QEvent::MouseButtonPress:
            if (mouseEvent && mouseEvent->button() == Qt::LeftButton) {
                m_titlePressed = true;
                m_titlePressPosition = mouseEvent->globalPos();
                return true;
            }
            break;
        case QEvent::MouseMove:
            if (mouseEvent && m_titlePressed
                && mouseEvent->buttons().testFlag(Qt::LeftButton)
                && (mouseEvent->globalPos() - m_titlePressPosition).manhattanLength()
                    >= QApplication::startDragDistance()) {
                m_titlePressed = false;
                if (m_window->windowHandle())
                    m_window->windowHandle()->startSystemMove();
                return true;
            }
            break;
        case QEvent::MouseButtonRelease:
            m_titlePressed = false;
            break;
        case QEvent::UngrabMouse:
            m_titlePressed = false;
            break;
        default:
            break;
        }
    }
#else
    Q_UNUSED(event)
#endif
    return QObject::eventFilter(watched, event);
}

void WindowChrome::applyPlatformStyle()
{
#ifdef Q_OS_WIN
    if (!m_window)
        return;

    const WId windowId = m_window->winId();
    const HWND window = reinterpret_cast<HWND>(windowId);
    if (!window)
        return;
    m_nativeWindowId = quintptr(windowId);

    LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    // 保留 WS_THICKFRAME，让 DWM 继续提供阴影、圆角、贴边和系统过渡动画；
    // WM_NCCALCSIZE 会移除它原本占用的可见非客户区，标题栏仍完全由 QWidget 绘制。
    style &= ~(WS_CAPTION | WS_BORDER | WS_DLGFRAME);
    // Qt 5.15 按几何判断全屏：无任务栏副屏上的最大化窗口也会同时带
    // WindowFullScreen。原生 WS_MAXIMIZE 状态优先，不能撤销其缩放框架。
    if (m_window->isFullScreen() && !IsZoomed(window))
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

    // 新属性在 Win10 返回 E_INVALIDARG，忽略即可；Win11 使用应用主题和圆角。
    const BOOL darkMode = m_window->palette().color(QPalette::Window).lightness() < 128;
    DwmSetWindowAttribute(window, static_cast<DWMWINDOWATTRIBUTE>(20), &darkMode,
                          sizeof(darkMode));
    const int roundCorners = 2; // DWMWCP_ROUND，Windows 11 Build 22000+
    DwmSetWindowAttribute(window, static_cast<DWMWINDOWATTRIBUTE>(33), &roundCorners,
                          sizeof(roundCorners));
#endif
}

void WindowChrome::createResizeHandles()
{
    struct HandleSpec {
        Qt::Edges edges;
        Qt::CursorShape cursor;
    };
    const HandleSpec specs[] = {
        {Qt::LeftEdge, Qt::SizeHorCursor},
        {Qt::RightEdge, Qt::SizeHorCursor},
        {Qt::TopEdge, Qt::SizeVerCursor},
        {Qt::BottomEdge, Qt::SizeVerCursor},
        {Qt::LeftEdge | Qt::TopEdge, Qt::SizeFDiagCursor},
        {Qt::RightEdge | Qt::TopEdge, Qt::SizeBDiagCursor},
        {Qt::LeftEdge | Qt::BottomEdge, Qt::SizeBDiagCursor},
        {Qt::RightEdge | Qt::BottomEdge, Qt::SizeFDiagCursor},
    };

    m_resizeHandles.reserve(int(sizeof(specs) / sizeof(specs[0])));
    for (const HandleSpec &spec : specs)
        m_resizeHandles.append(new WindowResizeHandle(m_window, spec.edges, spec.cursor));
    layoutResizeHandles();
}

void WindowChrome::layoutResizeHandles()
{
    if (!m_window || m_resizeHandles.size() != 8)
        return;

    const int width = m_window->width();
    const int height = m_window->height();
    const int edgeWidth = qMax(0, width - 2 * kResizeCorner);
    const int edgeHeight = qMax(0, height - 2 * kResizeCorner);
    const QRect geometries[] = {
        {0, kResizeCorner, kResizeBorder, edgeHeight},
        {qMax(0, width - kResizeBorder), kResizeCorner, kResizeBorder, edgeHeight},
        {kResizeCorner, 0, edgeWidth, kResizeBorder},
        {kResizeCorner, qMax(0, height - kResizeBorder), edgeWidth, kResizeBorder},
        {0, 0, kResizeCorner, kResizeCorner},
        {qMax(0, width - kResizeCorner), 0, kResizeCorner, kResizeCorner},
        {0, qMax(0, height - kResizeCorner), kResizeCorner, kResizeCorner},
        {qMax(0, width - kResizeCorner), qMax(0, height - kResizeCorner),
         kResizeCorner, kResizeCorner},
    };
    const bool visible = m_window->isVisible() && !m_window->isMaximized()
        && !m_window->isFullScreen();
    for (int index = 0; index < m_resizeHandles.size(); ++index) {
        QWidget *handle = m_resizeHandles.at(index);
        if (!handle)
            continue;
        handle->setGeometry(geometries[index]);
        handle->setVisible(visible);
        if (visible)
            handle->raise();
    }
}

void WindowChrome::refreshControlIcons()
{
    if (!m_titleBar)
        return;
    QPalette colors = m_titleBar->palette();
    colors.setColor(QPalette::Text, colors.color(QPalette::WindowText));
    if (m_minimizeButton)
        m_minimizeButton->setIcon(createThemedIcon(
            QStringLiteral(":/theme/windowminimize.svg"), colors));
    if (m_closeButton)
        m_closeButton->setIcon(createThemedIcon(
            QStringLiteral(":/theme/windowclose.svg"), colors));
    updateWindowState();
}

void WindowChrome::showSystemMenu(const QPoint &globalPosition)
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

#ifdef Q_OS_WIN
QPoint WindowChrome::fromNativeClientPosition(const QPoint &position) const
{
    // 只转换客户区局部坐标，避免混合 DPI 屏幕原点参与缩放。
    const qreal scale = m_window->devicePixelRatioF();
    return QPoint(int(std::floor(position.x() / scale)),
                  int(std::floor(position.y() / scale)));
}

void WindowChrome::setMaximizeHovered(bool hovered)
{
    if (!m_maximizeButton || m_maximizeHovered == hovered)
        return;
    m_maximizeHovered = hovered;
    m_maximizeButton->setAttribute(Qt::WA_UnderMouse, hovered);
    QEvent event(hovered ? QEvent::Enter : QEvent::Leave);
    QApplication::sendEvent(m_maximizeButton, &event);
    m_maximizeButton->update();
}

void WindowChrome::cancelMaximizePress()
{
    const bool pressed = m_maximizePressed;
    m_maximizePressed = false;
    if (m_maximizeButton)
        m_maximizeButton->setDown(false);
    setMaximizeHovered(false);
    const HWND window = reinterpret_cast<HWND>(m_nativeWindowId);
    if (pressed && GetCapture() == window)
        ReleaseCapture();
}

bool WindowChrome::containsWidgetAt(QWidget *widget, const QPoint &windowPosition) const
{
    if (!m_window || !widget || !widget->isVisible())
        return false;
    const QPoint widgetPosition = widget->mapFrom(m_window, windowPosition);
    return widget->rect().contains(widgetPosition);
}
#endif

void WindowChrome::updateWindowState()
{
    if (!m_window)
        return;
    if (m_titleLabel) {
        m_titleLabel->setText(m_window->windowTitle());
        m_titleLabel->setToolTip(m_window->windowTitle());
    }
    if (!m_maximizeButton || !m_titleBar)
        return;

    QPalette colors = m_titleBar->palette();
    colors.setColor(QPalette::Text, colors.color(QPalette::WindowText));
    const bool maximized = m_window->isMaximized();
    m_maximizeButton->setIcon(createThemedIcon(
        maximized ? QStringLiteral(":/theme/windowrestore.svg")
                  : QStringLiteral(":/theme/windowmaximize.svg"),
        colors));
    m_maximizeButton->setToolTip(maximized ? tr("还原") : tr("最大化"));
    m_maximizeButton->setAccessibleName(maximized ? tr("还原窗口") : tr("最大化窗口"));
}

void WindowChrome::toggleMaximized()
{
    if (!m_window)
        return;
    if (m_window->isMaximized())
        m_window->showNormal();
    else
        m_window->showMaximized();
}

#ifdef Q_OS_WIN
bool WindowChrome::nativeEvent(const QByteArray &eventType, void *message, long *result)
{
    if (!m_window || !message || !result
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
        *result = long(DefWindowProcW(window, WM_NCACTIVATE, nativeMessage->wParam,
                                     IsIconic(window) ? nativeMessage->lParam : LPARAM(-1)));
        return true;
    case WM_NCCALCSIZE:
        // 保留 WS_THICKFRAME 的 DWM/Aero 能力，但不为系统粗边框预留客户区内缩。
        // 返回完整建议矩形，使 QWidget 从窗口左上角开始绘制。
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
        const QSize minimum = m_window->minimumSize().expandedTo(m_window->minimumSizeHint());
        const qreal scale = m_window->devicePixelRatioF();
        minMaxInfo->ptMinTrackSize.x = LONG(std::ceil(minimum.width() * scale));
        minMaxInfo->ptMinTrackSize.y = LONG(std::ceil(minimum.height() * scale));
        *result = 0;
        return true;
    }
    case WM_NCHITTEST: {
        // 工作区等于整屏时，Qt 可同时报告 Maximized 和 FullScreen；此时
        // 仍须保留标题栏拖动及最大化按钮命中，只在真正全屏时关闭装饰交互。
        if (m_window->isFullScreen() && !IsZoomed(window)) {
            *result = HTCLIENT;
            return true;
        }
        const POINT screenPosition{GET_X_LPARAM(nativeMessage->lParam),
                                   GET_Y_LPARAM(nativeMessage->lParam)};
        POINT clientPosition = screenPosition;
        if (!ScreenToClient(window, &clientPosition))
            break;
        const QPoint windowPosition = fromNativeClientPosition(
            QPoint(clientPosition.x, clientPosition.y));
        // 控件优先于边缘命中，避免标题按钮上缘被系统缩放带截走。
        if (containsWidgetAt(m_maximizeButton, windowPosition)) {
            *result = m_maximizeButton->isEnabled() ? HTMAXBUTTON : HTCLIENT;
            return true;
        }
        if (containsWidgetAt(m_minimizeButton, windowPosition)
            || containsWidgetAt(m_closeButton, windowPosition)) {
            *result = HTCLIENT;
            return true;
        }
        RECT windowRect{};
        if (!GetWindowRect(window, &windowRect))
            break;

        if (!IsZoomed(window)) {
            const UINT dpi = dpiForWindow(window);
            const int horizontalBorder = systemMetricForDpi(SM_CXSIZEFRAME, dpi)
                + systemMetricForDpi(SM_CXPADDEDBORDER, dpi);
            const int verticalBorder = systemMetricForDpi(SM_CYSIZEFRAME, dpi)
                + systemMetricForDpi(SM_CXPADDEDBORDER, dpi);
            const bool left = screenPosition.x < windowRect.left + horizontalBorder;
            const bool right = screenPosition.x >= windowRect.right - horizontalBorder;
            const bool top = screenPosition.y < windowRect.top + verticalBorder;
            const bool bottom = screenPosition.y >= windowRect.bottom - verticalBorder;
            if (top && left) { *result = HTTOPLEFT; return true; }
            if (top && right) { *result = HTTOPRIGHT; return true; }
            if (bottom && left) { *result = HTBOTTOMLEFT; return true; }
            if (bottom && right) { *result = HTBOTTOMRIGHT; return true; }
            if (left) { *result = HTLEFT; return true; }
            if (right) { *result = HTRIGHT; return true; }
            if (top) { *result = HTTOP; return true; }
            if (bottom) { *result = HTBOTTOM; return true; }
        }

        if (containsWidgetAt(m_titleBar, windowPosition)) {
            *result = HTCAPTION;
            return true;
        }
        *result = HTCLIENT;
        return true;
    }
    case WM_NCMOUSEMOVE: {
        setMaximizeHovered(nativeMessage->wParam == HTMAXBUTTON);
        TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT,
                                 window, 0};
        TrackMouseEvent(&tracking);
        // 保留 DWM 的悬停处理，使 Win11 能显示 Snap Layouts。
        LRESULT dwmResult = 0;
        if (DwmDefWindowProc(window, nativeMessage->message, nativeMessage->wParam,
                             nativeMessage->lParam, &dwmResult)) {
            *result = long(dwmResult);
            return true;
        }
        break;
    }
    case WM_NCMOUSELEAVE: {
        setMaximizeHovered(false);
        LRESULT dwmResult = 0;
        if (DwmDefWindowProc(window, nativeMessage->message, nativeMessage->wParam,
                             nativeMessage->lParam, &dwmResult)) {
            *result = long(dwmResult);
            return true;
        }
        break;
    }
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (nativeMessage->wParam == HTMAXBUTTON && m_maximizeButton
            && m_maximizeButton->isEnabled()) {
            m_maximizePressed = true;
            m_maximizeButton->setDown(true);
            SetCapture(window);
            *result = 0;
            return true;
        }
        break;
    case WM_MOUSEMOVE:
        if (m_maximizePressed) {
            const QPoint position = fromNativeClientPosition(QPoint(
                GET_X_LPARAM(nativeMessage->lParam), GET_Y_LPARAM(nativeMessage->lParam)));
            const bool inside = containsWidgetAt(m_maximizeButton, position);
            setMaximizeHovered(inside);
            m_maximizeButton->setDown(inside);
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
            const bool click = valid && containsWidgetAt(m_maximizeButton,
                fromNativeClientPosition(QPoint(position.x, position.y)));
            cancelMaximizePress();
            // 客户区按钮仍通过 clicked 信号执行动作，避免系统和 Qt 各切换一次。
            if (click && m_maximizeButton)
                m_maximizeButton->click();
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
        QTimer::singleShot(0, this, &WindowChrome::applyPlatformStyle);
        break;
    default:
        break;
    }
    return false;
}
#endif
