#include "ui/widgets/quickwindowchrome.h"
#include <QGuiApplication>
#include <QSignalSpy>
#include <QRegion>
#include <QtTest>

class QuickWindowChromeTest : public QObject
{
    Q_OBJECT
private slots:
    void roundedWindowMask()
    {
        // Exercise the mask before a platform surface is created.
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

};
QTEST_MAIN(QuickWindowChromeTest)
#include "quickwindowchrometest.moc"
