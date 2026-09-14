#include "ui/widgets/windowchrome.h"

#include <QtTest>
#include <QtWidgets>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <windowsx.h>
#endif

class ChromeHost final : public QWidget
{
public:
    WindowChrome *chrome = nullptr;
    int defaultFrameActivations = 0;

#ifdef Q_OS_WIN
protected:
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override
    {
        if (chrome && chrome->nativeEvent(eventType, message, result))
            return true;
        if (chrome && static_cast<MSG *>(message)->message == WM_NCACTIVATE)
            ++defaultFrameActivations;
        return QWidget::nativeEvent(eventType, message, result);
    }
#endif
};

class WindowChromeTest final : public QObject
{
    Q_OBJECT

private slots:
    void nativeWindowBehavior_data();
    void nativeWindowBehavior();
};

void WindowChromeTest::nativeWindowBehavior_data()
{
    QTest::addColumn<QPoint>("origin");
    QTest::newRow("primary") << QPoint(80, 80);
    QTest::newRow("negative-origin") << QPoint(-350, -100);
    for (QScreen *screen : QGuiApplication::screens()) {
        // 无任务栏副屏的工作区等于整屏，Qt 5.15 会把原生最大化同时标记为全屏。
        if (screen->availableGeometry() == screen->geometry()) {
            const QByteArray name = "unreserved-screen-" + screen->name().toUtf8();
            QTest::newRow(name.constData()) << screen->geometry().topLeft() + QPoint(20, 20);
        }
    }
}

void WindowChromeTest::nativeWindowBehavior()
{
#ifndef Q_OS_WIN
    QSKIP("Windows 原生窗口命中回归仅在 Windows 执行");
#else
    QFETCH(QPoint, origin);
    ChromeHost window;
    window.setWindowFlags(Qt::Window | Qt::FramelessWindowHint
                          | Qt::WindowSystemMenuHint | Qt::WindowMinimizeButtonHint
                          | Qt::WindowMaximizeButtonHint | Qt::WindowCloseButtonHint);
    window.setMinimumSize(500, 320);
    window.resize(900, 600);
    window.move(80, 80);
    window.setWindowTitle(QStringLiteral("WindowChrome Win10/Win11 回归"));

    auto *root = new QVBoxLayout(&window);
    root->setContentsMargins(0, 0, 0, 0);
    auto *titleBar = new QFrame(&window);
    titleBar->setFixedHeight(46);
    auto *titleLayout = new QHBoxLayout(titleBar);
    auto *titleLabel = new QLabel(window.windowTitle(), titleBar);
    auto *minimizeButton = new QToolButton(titleBar);
    auto *maximizeButton = new QToolButton(titleBar);
    auto *closeButton = new QToolButton(titleBar);
    for (QToolButton *button : {minimizeButton, maximizeButton, closeButton}) {
        button->setFixedSize(40, 32);
        button->setProperty("role", QStringLiteral("windowControl"));
    }
    titleLayout->addWidget(titleLabel, 1);
    titleLayout->addWidget(minimizeButton);
    titleLayout->addWidget(maximizeButton);
    titleLayout->addWidget(closeButton);
    root->addWidget(titleBar);
    root->addWidget(new QWidget(&window), 1);

    WindowChrome chrome(&window, titleBar, titleLabel, minimizeButton,
                        maximizeButton, closeButton);
    window.chrome = &chrome;
    QCOMPARE(minimizeButton->focusPolicy(), Qt::NoFocus);
    QCOMPARE(maximizeButton->focusPolicy(), Qt::NoFocus);
    QCOMPARE(closeButton->focusPolicy(), Qt::NoFocus);
    window.show();
    QTRY_VERIFY(window.windowHandle());
    QTest::qWait(100);
    window.move(origin);
    QTest::qWait(30);
    qInfo() << "DPR" << window.devicePixelRatioF() << "origin" << window.pos();

    const HWND nativeWindow = reinterpret_cast<HWND>(window.winId());
    QVERIFY(nativeWindow);
    const LONG_PTR style = GetWindowLongPtrW(nativeWindow, GWL_STYLE);
    QVERIFY(!(style & WS_CAPTION));
    QVERIFY(style & WS_THICKFRAME);
    QVERIFY(!(style & WS_BORDER));
    QVERIFY(!(style & WS_DLGFRAME));
    QVERIFY(style & WS_MINIMIZEBOX);
    QVERIFY(style & WS_MAXIMIZEBOX);
    QVERIFY(style & WS_SYSMENU);

    // 保留系统可缩放窗口样式，但客户区仍须覆盖整个窗口，避免自绘标题栏四周
    // 再出现灰黑色的非客户区内缩。
    RECT windowRect{};
    RECT clientRect{};
    POINT clientOrigin{0, 0};
    QVERIFY(GetWindowRect(nativeWindow, &windowRect));
    QVERIFY(GetClientRect(nativeWindow, &clientRect));
    QVERIFY(ClientToScreen(nativeWindow, &clientOrigin));
    QCOMPARE(clientOrigin.x, windowRect.left);
    QCOMPARE(clientOrigin.y, windowRect.top);
    QCOMPARE(clientRect.right - clientRect.left, windowRect.right - windowRect.left);
    QCOMPARE(clientRect.bottom - clientRect.top, windowRect.bottom - windowRect.top);

    QVERIFY(window.findChildren<QWidget *>(
        QStringLiteral("window_resize_handle")).isEmpty());

    // 使用实际 Win32 客户区尺寸将控件坐标映射到原生像素，不能将 Qt 全局坐标
    // 直接塞入 LPARAM，否则测试会和被测实现犯同一个 DPI 错误。
    const auto nativeClientPosition = [&](const QPoint &position) {
        RECT rect{};
        GetClientRect(nativeWindow, &rect);
        return QPoint(qRound(position.x() * double(rect.right) / window.width()),
                      qRound(position.y() * double(rect.bottom) / window.height()));
    };
    const auto nativeScreenPosition = [&](const QPoint &position) {
        const QPoint client = nativeClientPosition(position);
        POINT screen{client.x(), client.y()};
        ClientToScreen(nativeWindow, &screen);
        return QPoint(screen.x, screen.y);
    };
    const auto hitTest = [&](const QPoint &windowPosition) {
        const QPoint screenPosition = nativeScreenPosition(windowPosition);
        return SendMessageW(nativeWindow, WM_NCHITTEST, 0,
                            MAKELPARAM(screenPosition.x(), screenPosition.y()));
    };
    QCOMPARE(hitTest(QPoint(1, 1)), LRESULT(HTTOPLEFT));
    QCOMPARE(hitTest(QPoint(window.width() - 2, 1)), LRESULT(HTTOPRIGHT));
    QCOMPARE(hitTest(QPoint(1, window.height() - 2)), LRESULT(HTBOTTOMLEFT));
    QCOMPARE(hitTest(QPoint(window.width() - 2, window.height() - 2)), LRESULT(HTBOTTOMRIGHT));
    QCOMPARE(hitTest(QPoint(1, window.height() / 2)), LRESULT(HTLEFT));
    QCOMPARE(hitTest(QPoint(window.width() - 2, window.height() / 2)), LRESULT(HTRIGHT));
    QCOMPARE(hitTest(QPoint(window.width() / 2, 1)), LRESULT(HTTOP));
    QCOMPARE(hitTest(QPoint(window.width() / 2, window.height() - 2)), LRESULT(HTBOTTOM));
    QCOMPARE(hitTest(titleBar->mapTo(&window, QPoint(300, 20))),
             LRESULT(HTCAPTION));
    QCOMPARE(hitTest(minimizeButton->mapTo(&window, minimizeButton->rect().center())),
             LRESULT(HTCLIENT));
    QCOMPARE(hitTest(maximizeButton->mapTo(&window, maximizeButton->rect().center())),
             LRESULT(HTMAXBUTTON));
    QCOMPARE(hitTest(closeButton->mapTo(&window, closeButton->rect().center())),
             LRESULT(HTCLIENT));

    const auto maximizePosition = [&] {
        return maximizeButton->mapTo(&window, maximizeButton->rect().center());
    };
    const auto checkActivation = [&] {
        // 第二个顶层窗口接收激活，相当于切走；同时检查默认非客户区重绘没有泄漏。
        QWidget otherWindow;
        otherWindow.setWindowTitle(QStringLiteral("窗口激活回归辅助窗口"));
        otherWindow.resize(240, 120);
        otherWindow.show();
        const HWND otherHandle = reinterpret_cast<HWND>(otherWindow.winId());
        SetActiveWindow(nativeWindow);
        QTest::qWait(20);
        QCOMPARE(GetActiveWindow(), nativeWindow);
        RECT before{};
        QVERIFY(GetWindowRect(nativeWindow, &before));
        window.defaultFrameActivations = 0;
        for (int cycle = 0; cycle < 3; ++cycle) {
            SetActiveWindow(otherHandle);
            QTest::qWait(20);
            QCOMPARE(GetActiveWindow(), otherHandle);
            QVERIFY(!window.isActiveWindow());
            // 来自其他进程时 lParam 可为 NULL，失活必须被允许，不能锁住焦点。
            QVERIFY(SendMessageW(nativeWindow, WM_NCACTIVATE, FALSE, 0));
            QCOMPARE(window.defaultFrameActivations, 0);
            RECT client{};
            POINT topLeft{0, 0};
            QVERIFY(GetClientRect(nativeWindow, &client));
            QVERIFY(ClientToScreen(nativeWindow, &topLeft));
            QCOMPARE(topLeft.x, before.left);
            QCOMPARE(topLeft.y, before.top);
            QCOMPARE(client.right, before.right - before.left);
            QCOMPARE(client.bottom, before.bottom - before.top);
            QVERIFY(GetWindowLongPtrW(nativeWindow, GWL_STYLE) & WS_THICKFRAME);
            QCOMPARE(hitTest(titleBar->mapTo(&window, QPoint(300, 20))), LRESULT(HTCAPTION));
            QCOMPARE(hitTest(maximizePosition()), LRESULT(HTMAXBUTTON));
            SetActiveWindow(nativeWindow);
            QTest::qWait(20);
            QCOMPARE(GetActiveWindow(), nativeWindow);
            QVERIFY(window.isActiveWindow());
            QCOMPARE(window.defaultFrameActivations, 0);
        }
    };
    checkActivation();
    const auto pressMaximize = [&] {
        const QPoint screen = nativeScreenPosition(maximizePosition());
        const LRESULT hit = SendMessageW(nativeWindow, WM_NCHITTEST, 0,
            MAKELPARAM(screen.x(), screen.y()));
        QCOMPARE(hit, LRESULT(HTMAXBUTTON));
        SendMessageW(nativeWindow, WM_NCLBUTTONDOWN, WPARAM(hit),
                     MAKELPARAM(screen.x(), screen.y()));
    };
    const auto releaseAt = [&](const QPoint &position) {
        const QPoint client = nativeClientPosition(position);
        SendMessageW(nativeWindow, WM_LBUTTONUP, 0, MAKELPARAM(client.x(), client.y()));
    };
    QSignalSpy clicks(maximizeButton, &QToolButton::clicked);
    const QPoint hoverPosition = nativeScreenPosition(maximizePosition());
    SendMessageW(nativeWindow, WM_NCMOUSEMOVE, HTMAXBUTTON,
                 MAKELPARAM(hoverPosition.x(), hoverPosition.y()));
    QVERIFY(maximizeButton->underMouse());
    SendMessageW(nativeWindow, WM_NCMOUSELEAVE, 0, 0);
    QVERIFY(!maximizeButton->underMouse());
    pressMaximize();
    QVERIFY(maximizeButton->isDown());
    releaseAt(QPoint(window.width() / 2, 150));
    QCOMPARE(clicks.count(), 0);
    QVERIFY(!maximizeButton->isDown());
    QVERIFY(!window.isMaximized());

    pressMaximize();
    SendMessageW(nativeWindow, WM_CANCELMODE, 0, 0);
    releaseAt(maximizePosition());
    QCOMPARE(clicks.count(), 0);
    QVERIFY(!maximizeButton->isDown());

    pressMaximize();
    ReleaseCapture();
    releaseAt(maximizePosition());
    QCOMPARE(clicks.count(), 0);
    QVERIFY(!maximizeButton->isDown());

    // 通过 HWND 消息链路执行点击，覆盖 HTMAXBUTTON 后 Qt 不再接收普通点击的情况。
    pressMaximize();
    const QPoint outside = nativeClientPosition(QPoint(window.width() / 2, 150));
    SendMessageW(nativeWindow, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(outside.x(), outside.y()));
    QVERIFY(!maximizeButton->isDown());
    const QPoint inside = nativeClientPosition(maximizePosition());
    SendMessageW(nativeWindow, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(inside.x(), inside.y()));
    QVERIFY(maximizeButton->isDown());
    releaseAt(maximizePosition());
    QTRY_VERIFY(window.isMaximized());
    QTest::qWait(80); // 等待最大化后的 Qt 布局与原生窗口几何同步。
    QCOMPARE(clicks.count(), 1);
    QCOMPARE(maximizeButton->toolTip(), QStringLiteral("还原"));

    MONITORINFO monitor{sizeof(MONITORINFO)};
    QVERIFY(GetMonitorInfoW(MonitorFromWindow(nativeWindow, MONITOR_DEFAULTTONEAREST), &monitor));
    QVERIFY(GetClientRect(nativeWindow, &clientRect));
    clientOrigin = {0, 0};
    QVERIFY(ClientToScreen(nativeWindow, &clientOrigin));
    QCOMPARE(clientOrigin.x, monitor.rcWork.left);
    QCOMPARE(clientOrigin.y, monitor.rcWork.top);
    QCOMPARE(clientRect.right, monitor.rcWork.right - monitor.rcWork.left);
    QCOMPARE(clientRect.bottom, monitor.rcWork.bottom - monitor.rcWork.top);
    QCOMPARE(hitTest(QPoint(1, 1)), LRESULT(HTCAPTION));
    QCOMPARE(hitTest(maximizePosition()), LRESULT(HTMAXBUTTON));
    checkActivation();
    // 主题变化会延迟重设原生样式，不得因 Qt 的全屏标记丢掉最大化窗口的边框身份。
    SendMessageW(nativeWindow, WM_THEMECHANGED, 0, 0);
    QTest::qWait(50);
    QVERIFY(IsZoomed(nativeWindow));
    QVERIFY(GetWindowLongPtrW(nativeWindow, GWL_STYLE) & WS_THICKFRAME);
    QCOMPARE(hitTest(QPoint(1, 1)), LRESULT(HTCAPTION));
    QCOMPARE(hitTest(maximizePosition()), LRESULT(HTMAXBUTTON));

    pressMaximize();
    releaseAt(maximizePosition());
    QCOMPARE(clicks.count(), 2);
    QTRY_VERIFY(!window.isMaximized());
    QCOMPARE(maximizeButton->toolTip(), QStringLiteral("最大化"));
    QTest::qWait(30);
    QVERIFY(GetWindowRect(nativeWindow, &windowRect));
    QVERIFY(GetClientRect(nativeWindow, &clientRect));
    clientOrigin = {0, 0};
    QVERIFY(ClientToScreen(nativeWindow, &clientOrigin));
    QCOMPARE(clientOrigin.x, windowRect.left);
    QCOMPARE(clientOrigin.y, windowRect.top);
    QCOMPARE(clientRect.right, windowRect.right - windowRect.left);
    QCOMPARE(clientRect.bottom, windowRect.bottom - windowRect.top);
    window.showMinimized();
    QTest::qWait(30);
    QVERIFY(window.isMinimized());
    window.showNormal();
    QTest::qWait(30);
    QCOMPARE(hitTest(maximizePosition()), LRESULT(HTMAXBUTTON));
    window.showFullScreen();
    QTest::qWait(30);
    QCOMPARE(hitTest(QPoint(1, 1)), LRESULT(HTCLIENT));
    window.showNormal();
    QTest::qWait(30);
    QCOMPARE(hitTest(QPoint(1, 1)), LRESULT(HTTOPLEFT));
    maximizeButton->setEnabled(false);
    QCOMPARE(hitTest(maximizePosition()), LRESULT(HTCLIENT));
    long nativeResult = 123;
    MSG unrelated{};
    unrelated.hwnd = nativeWindow;
    QVERIFY(!chrome.nativeEvent("unsupported", &unrelated, &nativeResult));
    QVERIFY(!chrome.nativeEvent("windows_generic_MSG", nullptr, &nativeResult));
    QVERIFY(!chrome.nativeEvent("windows_generic_MSG", &unrelated, nullptr));
    unrelated.hwnd = nullptr;
    QVERIFY(!chrome.nativeEvent("windows_generic_MSG", &unrelated, &nativeResult));
    window.close();
    window.chrome = nullptr;
#endif
}

int main(int argc, char **argv)
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    WindowChromeTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "windowchrometest.moc"
