#include <QGuiApplication>
#include <QIcon>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>
#include <QtTest>

class QmlApplicationIconTest : public QObject
{
    Q_OBJECT
private slots:
    void applicationAndMainWindowHaveUsableIcons()
    {
        const QIcon applicationIcon = QGuiApplication::windowIcon();
        QVERIFY(!applicationIcon.isNull());
        for (const int size : {16, 32, 48, 256})
            QVERIFY2(!applicationIcon.pixmap(size, size).isNull(), qPrintable(QString::number(size)));

        QWindow *mainWindow = nullptr;
        for (QWindow *window : QGuiApplication::topLevelWindows()) {
            if (window->objectName() == QStringLiteral("window_workflow")) {
                mainWindow = window;
                break;
            }
        }
        QVERIFY(mainWindow);
        QVERIFY(mainWindow->isVisible());
        QVERIFY(!mainWindow->icon().isNull());
        QVERIFY(!mainWindow->icon().pixmap(32, 32).isNull());
    }
};

static void scheduleApplicationIconTest()
{
    QStandardPaths::setTestModeEnabled(true);
    // Run after the production entry has set the icon and loaded its QML window.
    QTimer::singleShot(0, qApp, [] {
        QmlApplicationIconTest test;
        QCoreApplication::exit(QTest::qExec(&test));
    });
}

Q_COREAPP_STARTUP_FUNCTION(scheduleApplicationIconTest)

#include "qmlapplicationicontest.moc"
