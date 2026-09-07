#include "ui/widgets/windowchrome.h"

#include <QtTest>
#include <QtWidgets>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

class ChromeHost final : public QWidget
{
public:
    WindowChrome *chrome = nullptr;

#ifdef Q_OS_WIN
protected:
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override
    {
        if (chrome && chrome->nativeEvent(eventType, message, result))
            return true;
        return QWidget::nativeEvent(eventType, message, result);
    }
#endif
};

class WindowChromeTest final : public QObject
{
    Q_OBJECT

private slots:
    void nativeWindowBehavior();
};

void WindowChromeTest::nativeWindowBehavior()
{
#ifndef Q_OS_WIN
    QSKIP("Windows 原生窗口命中回归仅在 Windows 执行");
#else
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

    const HWND nativeWindow = reinterpret_cast<HWND>(window.winId());
    QVERIFY(nativeWindow);
    const LONG_PTR style = GetWindowLongPtrW(nativeWindow, GWL_STYLE);
    QVERIFY(!(style & WS_CAPTION));
    QVERIFY(!(style & WS_THICKFRAME));
    QVERIFY(!(style & WS_BORDER));
    QVERIFY(!(style & WS_DLGFRAME));
    QVERIFY(style & WS_MINIMIZEBOX);
    QVERIFY(style & WS_MAXIMIZEBOX);
    QVERIFY(style & WS_SYSMENU);

    // 无系统粗边框时，客户区必须从窗口左上角开始并覆盖整个窗口；这直接防止
    // Win10/Win11 在自绘标题栏四周留下灰黑色的非客户区边框。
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

    const auto resizeHandles = window.findChildren<QWidget *>(
        QStringLiteral("window_resize_handle"));
    QCOMPARE(resizeHandles.size(), 8);
    for (QWidget *handle : resizeHandles)
        QVERIFY(handle->isVisible());

    // 自绘 QToolButton 位于完整客户区，确保收到完整点击序列。
    QTest::mouseClick(maximizeButton, Qt::LeftButton);
    QTRY_VERIFY(window.isMaximized());
    QCOMPARE(maximizeButton->toolTip(), QStringLiteral("还原"));

    QTest::mouseClick(maximizeButton, Qt::LeftButton);
    QTRY_VERIFY(!window.isMaximized());
    QCOMPARE(maximizeButton->toolTip(), QStringLiteral("最大化"));
    window.close();
#endif
}

QTEST_MAIN(WindowChromeTest)
#include "windowchrometest.moc"
