#include "ui/widgets/quickwindowchrome.h"
#include <QGuiApplication>
#include <QSignalSpy>
#include <QRegion>
#include <QtTest>
#ifdef Q_OS_WIN
#  include <windows.h>
#  include <windowsx.h>
#endif

class QuickWindowChromeTest : public QObject
{
    Q_OBJECT
private slots:
    void roundedWindowMask()
    {
        // No platform surface: exercise the fallback on every OS, including Win11.
        QQuickWindow window;
        window.setFlags(Qt::Window | Qt::FramelessWindowHint);
        window.resize(640, 480);
        QuickWindowChrome chrome(window.contentItem());
        QCOMPARE(chrome.cornerRadius(), 12);
        const auto checkShape = [](const QRegion &mask, const QSize &size) {
            return !mask.isEmpty()
                && mask.boundingRect() == QRect(QPoint(), size)
                && !mask.contains(QPoint(0, 0))
                && !mask.contains(QPoint(size.width() - 1, 0))
                && !mask.contains(QPoint(0, size.height() - 1))
                && !mask.contains(QPoint(size.width() - 1, size.height() - 1))
                && mask.contains(QPoint(size.width() / 2, 0))
                && mask.contains(QPoint(0, size.height() / 2))
                && mask.contains(QPoint(size.width() / 2, size.height() - 1))
                && mask.contains(QPoint(size.width() - 1, size.height() / 2));
        };
        QVERIFY(checkShape(window.mask(), window.size()));
        window.resize(820, 600);
        QVERIFY(checkShape(window.mask(), window.size()));
        window.setWindowState(Qt::WindowMaximized);
        QVERIFY(window.mask().isEmpty());
        window.resize(1024, 768);
        QVERIFY(window.mask().isEmpty());
        window.setWindowState(Qt::WindowNoState);
        QVERIFY(checkShape(window.mask(), window.size()));
        window.setWindowState(Qt::WindowFullScreen);
        QVERIFY(window.mask().isEmpty());
        window.setWindowState(Qt::WindowNoState);
        QVERIFY(checkShape(window.mask(), window.size()));
        QSignalSpy radiusChanged(&chrome, &QuickWindowChrome::cornerRadiusChanged);
        chrome.setCornerRadius(12);
        QCOMPARE(radiusChanged.size(), 0);
        chrome.setCornerRadius(-1);
        QCOMPARE(chrome.cornerRadius(), 0);
        QCOMPARE(radiusChanged.size(), 1);
        QVERIFY(window.mask().isEmpty());
        chrome.setCornerRadius(10000);
        QVERIFY(window.mask().contains(QPoint(window.width() / 2, window.height() / 2)));
        QVERIFY(!window.mask().contains(QPoint(0, 0)));
    }
    void maskFollowsWindowLifetime()
    {
        QQuickWindow first, second;
        first.setFlags(Qt::Window | Qt::FramelessWindowHint);
        second.setFlags(Qt::Window | Qt::FramelessWindowHint);
        first.resize(640, 480);
        second.resize(820, 600);
        {
            QuickWindowChrome chrome(first.contentItem());
            QVERIFY(!first.mask().isEmpty());
            chrome.setParentItem(second.contentItem());
            QVERIFY(first.mask().isEmpty());
            QVERIFY(!second.mask().isEmpty());
            // A detached window must no longer drive this adapter's mask.
            first.setWindowState(Qt::WindowMaximized);
            QVERIFY(!second.mask().isEmpty());
            chrome.setParentItem(nullptr);
            QVERIFY(second.mask().isEmpty());
            chrome.setParentItem(second.contentItem());
            QVERIFY(!second.mask().isEmpty());
        }
        QVERIFY(second.mask().isEmpty());
        second.resize(1000, 700);
        QVERIFY(second.mask().isEmpty());
    }
    void nativeFrameKeepsRectangularShape()
    {
        QQuickWindow window;
        window.resize(640, 480);
        QuickWindowChrome chrome(window.contentItem());
        QVERIFY(window.mask().isEmpty());
        chrome.setCornerRadius(24);
        QVERIFY(window.mask().isEmpty());
    }
    void hitRegions_data()
    {
        using Hit = QuickWindowChrome::HitRegion;
        QTest::addColumn<QPointF>("position");
        QTest::addColumn<Hit>("expected");
        QTest::newRow("caption") << QPointF(100, 23) << Hit::Caption;
        QTest::newRow("workspace") << QPointF(100, 100) << Hit::Client;
        QTest::newRow("minimize-before-border") << QPointF(500, 2) << Hit::Client;
        QTest::newRow("maximize-before-border") << QPointF(550, 2) << Hit::Maximize;
        QTest::newRow("close-before-border") << QPointF(600, 2) << Hit::Client;
        QTest::newRow("top-left") << QPointF(0, 0) << Hit::TopLeft;
        QTest::newRow("top-right") << QPointF(639, 0) << Hit::TopRight;
        QTest::newRow("bottom-left") << QPointF(0, 479) << Hit::BottomLeft;
        QTest::newRow("bottom-right") << QPointF(639, 479) << Hit::BottomRight;
        QTest::newRow("left") << QPointF(0, 80) << Hit::Left;
        QTest::newRow("right") << QPointF(639, 80) << Hit::Right;
        QTest::newRow("top") << QPointF(100, 0) << Hit::Top;
        QTest::newRow("bottom") << QPointF(100, 479) << Hit::Bottom;
        QTest::newRow("edge-boundary") << QPointF(7, 7) << Hit::Caption;
        QTest::newRow("outside-negative") << QPointF(-1, 20) << Hit::Client;
        QTest::newRow("outside-width") << QPointF(640, 20) << Hit::Client;
        QTest::newRow("outside-height") << QPointF(20, 480) << Hit::Client;
    }
    void hitRegions()
    {
        QFETCH(QPointF, position);
        QFETCH(QuickWindowChrome::HitRegion, expected);
        QQuickWindow window;
        window.resize(640, 480);
        QuickWindowChrome chrome(window.contentItem());
        QQuickItem title(window.contentItem()), minimize(&title), maximize(&title), close(&title);
        title.setSize(QSizeF(640, 46));
        minimize.setPosition(QPointF(490, 0)); minimize.setSize(QSizeF(40, 32));
        maximize.setPosition(QPointF(540, 0)); maximize.setSize(QSizeF(40, 32));
        close.setPosition(QPointF(590, 0)); close.setSize(QSizeF(40, 32));
        chrome.setTitleBar(&title); chrome.setMinimizeButton(&minimize);
        chrome.setMaximizeButton(&maximize); chrome.setCloseButton(&close);
        QCOMPARE(chrome.hitTest(position, QSizeF(7, 7), false, false), expected);
        QCOMPARE(chrome.hitTest(position, QSizeF(7, 7), false, true), QuickWindowChrome::HitRegion::Client);
    }
    void insetResizeRegions()
    {
        using Hit = QuickWindowChrome::HitRegion;
        QQuickWindow window;
        window.resize(640, 480);
        QuickWindowChrome chrome(window.contentItem());
        QQuickItem title(window.contentItem());
        title.setPosition(QPointF(16, 16)); title.setSize(QSizeF(608, 46));
        chrome.setTitleBar(&title);
        chrome.setResizeInset(16);
        QCOMPARE(chrome.hitTest(QPointF(17, 100), QSizeF(7, 7), false, false), Hit::Left);
        QCOMPARE(chrome.hitTest(QPointF(622, 100), QSizeF(7, 7), false, false), Hit::Right);
        QCOMPARE(chrome.hitTest(QPointF(100, 17), QSizeF(7, 7), false, false), Hit::Top);
        QCOMPARE(chrome.hitTest(QPointF(100, 462), QSizeF(7, 7), false, false), Hit::Bottom);
        QCOMPARE(chrome.hitTest(QPointF(17, 17), QSizeF(7, 7), false, false), Hit::TopLeft);
        QCOMPARE(chrome.hitTest(QPointF(23, 23), QSizeF(7, 7), false, false), Hit::Caption);
        QCOMPARE(chrome.hitTest(QPointF(17, 100), QSizeF(7, 7), true, false), Hit::Client);
        chrome.setResizeInset(-1);
        QCOMPARE(chrome.resizeInset(), 0);
        QCOMPARE(chrome.hitTest(QPointF(17, 100), QSizeF(7, 7), false, false), Hit::Client);
    }
    void stateAndLifetime()
    {
        using Hit = QuickWindowChrome::HitRegion;
        QQuickWindow window;
        window.resize(640, 480);
        QuickWindowChrome chrome(window.contentItem());
        QQuickItem title(window.contentItem());
        title.setSize(QSizeF(640, 46));
        chrome.setTitleBar(&title);
        QCOMPARE(chrome.hitTest(QPointF(2, 2), QSizeF(7, 7), true, false), Hit::Caption);
        QCOMPARE(chrome.hitTest(QPointF(2, 100), QSizeF(7, 7), true, false), Hit::Client);
        {
            QQuickItem maximize(&title);
            maximize.setPosition(QPointF(540, 0)); maximize.setSize(QSizeF(40, 32));
            chrome.setMaximizeButton(&maximize);
            maximize.setEnabled(false);
            QCOMPARE(chrome.hitTest(QPointF(550, 20), QSizeF(7, 7), false, false), Hit::Client);
            maximize.setVisible(false);
            QCOMPARE(chrome.hitTest(QPointF(550, 20), QSizeF(7, 7), false, false), Hit::Caption);
        }
        QVERIFY(!chrome.maximizeButton());
        title.setPosition(QPointF(0, 60));
        QCOMPARE(chrome.hitTest(QPointF(100, 23), QSizeF(7, 7), false, false), Hit::Client);
        QCOMPARE(chrome.hitTest(QPointF(100, 83), QSizeF(7, 7), false, false), Hit::Caption);
        title.setVisible(false);
        QCOMPARE(chrome.hitTest(QPointF(100, 83), QSizeF(7, 7), false, false), Hit::Client);
        chrome.setVisible(false);
        QCOMPARE(chrome.hitTest(QPointF(2, 2), QSizeF(7, 7), false, false), Hit::Client);
        chrome.setVisible(true);
        chrome.setParentItem(nullptr);
        QCOMPARE(chrome.hitTest(QPointF(2, 2), QSizeF(7, 7), false, false), Hit::Client);
        qintptr result = 123;
        QVERIFY(!chrome.nativeEventFilter("windows_generic_MSG", nullptr, &result));
        QCOMPARE(result, qintptr(123));
    }
#ifdef Q_OS_WIN
    void nativeWindowsContract_data()
    {
        QTest::addColumn<QPoint>("origin");
        QTest::newRow("primary") << QPoint(80, 80);
        QTest::newRow("negative-origin") << QPoint(-350, -100);
    }
    void nativeWindowsContract()
    {
        if (QGuiApplication::platformName() != QLatin1String("windows"))
            QSKIP("Requires the Windows desktop platform plugin");
        QFETCH(QPoint, origin);
        QQuickWindow window;
        window.setPosition(origin);
        window.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint
                        | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint);
        window.resize(1000, 700);
        window.setMinimumSize(QSize(640, 480));
        QuickWindowChrome chrome(window.contentItem());
        QQuickItem title(window.contentItem()), maximize(&title);
        title.setSize(QSizeF(1000, 46));
        maximize.setPosition(QPointF(900, 7)); maximize.setSize(QSizeF(40, 32));
        chrome.setTitleBar(&title); chrome.setMaximizeButton(&maximize);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const HWND hwnd = reinterpret_cast<HWND>(window.winId());
        QTRY_VERIFY(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_THICKFRAME);
        QVERIFY(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_MAXIMIZEBOX);
        QVERIFY(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_MINIMIZEBOX);
        QVERIFY(!(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION));
        const qreal scale = window.devicePixelRatio();
        auto screenPoint = [&](int x, int y) {
            POINT point{LONG(x * scale), LONG(y * scale)};
            ClientToScreen(hwnd, &point);
            return MAKELPARAM(point.x, point.y);
        };
        QCOMPARE(SendMessageW(hwnd, WM_NCHITTEST, 0, screenPoint(100, 23)), LRESULT(HTCAPTION));
        QCOMPARE(SendMessageW(hwnd, WM_NCHITTEST, 0, screenPoint(920, 23)), LRESULT(HTMAXBUTTON));
        SendMessageW(hwnd, WM_NCMOUSEMOVE, HTCAPTION, screenPoint(100, 23));
        QVERIFY(chrome.captionHovered());
        SendMessageW(hwnd, WM_NCMOUSELEAVE, 0, 0);
        QVERIFY(!chrome.captionHovered());
        QSignalSpy clicks(&chrome, &QuickWindowChrome::maximizeClicked);
        SendMessageW(hwnd, WM_NCMOUSEMOVE, HTMAXBUTTON, screenPoint(920, 23));
        QVERIFY(chrome.maximizeHovered());
        SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTMAXBUTTON, screenPoint(920, 23));
        QVERIFY(chrome.maximizePressed());
        SendMessageW(hwnd, WM_NCLBUTTONUP, HTMAXBUTTON, screenPoint(920, 23));
        QCOMPARE(clicks.size(), 1);
        QVERIFY(!chrome.maximizePressed());
        SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTMAXBUTTON, screenPoint(920, 23));
        SendMessageW(hwnd, WM_CANCELMODE, 0, 0);
        QVERIFY(!chrome.maximizePressed());
        QCOMPARE(clicks.size(), 1);
        window.showMaximized();
        QTRY_VERIFY(IsZoomed(hwnd));
        MINMAXINFO limits{};
        SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&limits));
        MONITORINFO monitor{sizeof(MONITORINFO)};
        QVERIFY(GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor));
        QCOMPARE(limits.ptMaxSize.x, monitor.rcWork.right - monitor.rcWork.left);
        QCOMPARE(limits.ptMaxSize.y, monitor.rcWork.bottom - monitor.rcWork.top);
        QVERIFY(limits.ptMinTrackSize.x >= 640 * scale);
        window.showNormal();
        QTRY_VERIFY(!IsZoomed(hwnd));
        window.close();
    }
#endif
};
QTEST_MAIN(QuickWindowChromeTest)
#include "quickwindowchrometest.moc"
