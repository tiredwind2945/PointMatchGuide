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
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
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

#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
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

#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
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
#ifdef Q_OS_WIN
            if (mouseEvent && mouseEvent->button() == Qt::RightButton) {
                m_titlePressed = false;
                showSystemMenu(mouseEvent->globalPos());
                return true;
            }
#endif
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
    // QWidget 客户区承担全部窗口绘制。WS_CAPTION 会重复绘制系统按钮，
    // WS_THICKFRAME 会在部分 Win10/Win11 主题下留下明显灰黑边，因此都清除；
    // 移动和八方向缩放由 QWindow 的系统交互接口发起。
    style &= ~(WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME);
    style |= WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;
    SetWindowLongPtrW(window, GWL_STYLE, style);
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                     | SWP_NOACTIVATE);

    // 显式撤销 DWM 客户区扩展，避免系统框架颜色侵入应用绘制区域。
    const MARGINS clientMargins{0, 0, 0, 0};
    DwmExtendFrameIntoClientArea(window, &clientMargins);

    // 新属性在 Win10 返回 E_INVALIDARG，忽略即可；Win11 使用应用主题和圆角，
    // 并关闭 DWM 额外绘制的一像素外框。
    const BOOL darkMode = m_window->palette().color(QPalette::Window).lightness() < 128;
    DwmSetWindowAttribute(window, static_cast<DWMWINDOWATTRIBUTE>(20), &darkMode,
                          sizeof(darkMode));
    const int roundCorners = 2; // DWMWCP_ROUND，Windows 11 Build 22000+
    DwmSetWindowAttribute(window, static_cast<DWMWINDOWATTRIBUTE>(33), &roundCorners,
                          sizeof(roundCorners));
    const COLORREF noBorder = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(window, static_cast<DWMWINDOWATTRIBUTE>(34), &noBorder,
                          sizeof(noBorder));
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
