#include "ui/qml/workflowstate.h"
#include "ui/qml/importpagestate.h"
#include "logging/logconfiguration.h"
#include "logging/logcategories.h"
#include <QClipboard>
#include <QFile>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtConcurrentRun>
#include <QtTest>

using namespace PointMatchGuide::Logging;
using PowerComm::Logging::LogManager;

class QmlLoggingTest final : public QObject
{
    Q_OBJECT
    static QByteArray read(const QString &root, const QString &category, const QString &suffix = {})
    {
        QFile file(root + '/' + category + '/' + QDate::currentDate().toString("yyyyMMdd") + suffix + ".log");
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void boundedModelAndFilters()
    {
        LogListModel model; LogViewFilter filter; filter.setSourceModel(&model);
        const auto now = QDateTime::currentDateTime();
        model.append(now, -1, "log.app", "invalid"); model.append(now, 4, "log.app", "invalid");
        QCOMPARE(model.rowCount(), 0);
        model.append(now, 1, "log.import", "中文导入 SUCCESS");
        model.append(now, 2, "log.comm", "Disconnected");
        filter.setCriteria(1, "IMPORT", "success"); QCOMPARE(filter.rowCount(), 1);
        filter.setCriteria(2, "comm", "success"); QCOMPARE(filter.rowCount(), 0);
        filter.setCriteria(-1, {}, {}); QCOMPARE(filter.rowCount(), 2);
        model.append(now, 3, "log.app", QString(5000, 'x'));
        QVERIFY(model.index(2).data(LogListModel::Message).toString().endsWith(" …（界面截断，详见日志）"));
        for (int i = 0; i < 2001; ++i) model.append(now, 1, "log.app", QString::number(i));
        QCOMPARE(model.rowCount(), 2000); QCOMPARE(model.dropped(), 4);
        QCOMPARE(model.index(0).data(LogListModel::Message).toString(), QString("1"));
        QCOMPARE(model.index(1999).data(LogListModel::Message).toString(), QString("2000"));
        QVERIFY(!model.data({}, LogListModel::Message).isValid());
        model.clear(); QCOMPARE(model.rowCount(), 0); QCOMPARE(model.dropped(), 0);
    }
    void runtimeRoutingAndThreadDelivery()
    {
        QTemporaryDir global, project; QVERIFY(global.isValid()); QVERIFY(project.isValid());
        auto config = pointMatchLogConfiguration(); config.baseDirectory = global.path(); config.notificationIntervalMs = 10;
        config.releaseFilterRules.clear();
        LogManager logger(config); QString error; QVERIFY2(logger.install(&error), qPrintable(error));
        WorkflowState workflow; auto *logs = workflow.logs(); logs->attach(&logger); QVERIFY(logs->available());
        logger.setContextDirectory(project.path());
        auto task = QtConcurrent::run([] { qCInfo(importCategory) << "qml-log-worker-token"; }); task.waitForFinished();
        qCWarning(appCategory) << "qml-log-global-token";
        qCInfo(iec104PacketCategory) << "qml-packet-token";
        qCInfo(runtimePerformanceCategory) << "qml-performance-token";
        logs->filter(-1, {}, "qml-log-"); QTRY_COMPARE(logs->visibleCount(), 2);
        QCOMPARE(logs->count(), 2); // Packet and performance traffic never flood the system log view.
        logs->filter(1, "IMPORT", "WORKER"); QCOMPARE(logs->visibleCount(), 1);
        logs->copyVisible(); QVERIFY(QGuiApplication::clipboard()->text().contains("qml-log-worker-token"));
        QVERIFY(!QGuiApplication::clipboard()->text().contains("qml-log-global-token"));
        logger.setContextDirectory({});
        qCInfo(importCategory) << "qml-log-after-close-token";
        logs->filter(-1, {}, {}); QTRY_COMPARE(logs->count(), 3);
        logger.uninstall();
        const auto globalLog = read(global.path(), "system");
        const auto projectLog = read(project.path()+"/logs", "system");
        QVERIFY(globalLog.contains("qml-log-worker-token")); QVERIFY(globalLog.contains("qml-log-global-token"));
        QVERIFY(projectLog.contains("qml-log-worker-token")); QVERIFY(!projectLog.contains("qml-log-global-token"));
        QVERIFY(!projectLog.contains("qml-log-after-close-token"));
        QVERIFY(read(project.path()+"/logs", "communication", "_104").contains("qml-packet-token"));
        QVERIFY(read(global.path(), "performance").contains("qml-performance-token"));
        QVERIFY(!globalLog.contains("qml-packet-token"));
        logs->clear(); QCOMPARE(logs->count(), 0); QVERIFY(read(global.path(), "system") == globalLog);
    }
    void clearAndLifetime()
    {
        QTemporaryDir directory;
        auto config = pointMatchLogConfiguration(); config.baseDirectory = directory.path(); config.notificationIntervalMs = 10;
        LogPageState logs;
        {
            LogManager logger(config); QVERIFY(logger.install()); logs.attach(&logger);
            qCInfo(appCategory) << "queued before clear";
            logs.clear();
            QTest::qWait(35); QCOMPARE(logs.count(), 0);
            qCInfo(appCategory) << "after clear";
            QTRY_COMPARE(logs.count(), 1);
            logs.attach(&logger); QCOMPARE(logs.count(), 1); // Attaching twice doesn't duplicate subscriptions.
            logs.attach(nullptr); QVERIFY(!logs.available()); QCOMPARE(logs.count(), 0);
            qCInfo(appCategory) << "detached"; QTest::qWait(35); QCOMPARE(logs.count(), 0);
            logs.attach(&logger);
        }
        QVERIFY(!logs.available());
        logs.copyVisible(); QCOMPARE(QGuiApplication::clipboard()->text(), QString());
    }
    void toolbarAndDialog()
    {
        QTemporaryDir directory;
        auto config = pointMatchLogConfiguration(); config.baseDirectory = directory.path(); config.notificationIntervalMs = 10;
        LogManager logger(config); QVERIFY(logger.install());
        WorkflowState workflow; workflow.logs()->attach(&logger);
        ImportPageState imports;
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().first();
        auto *button = root->findChild<QObject *>("btn_logs"); QVERIFY(button);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        auto *dialog = root->findChild<QObject *>("dlg_application_logs"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        qCInfo(appCategory) << "<b>qml-log-plain-text</b>";
        QTRY_VERIFY(workflow.logs()->count() > 0);
        auto *search = dialog->findChild<QObject *>("le_log_search"); QVERIFY(search);
        search->setProperty("text", "qml-log-plain-text"); QTRY_COMPARE(workflow.logs()->visibleCount(), 1);
        auto *copy = dialog->findChild<QObject *>("btn_log_copy"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "clicked"));
        QVERIFY(QGuiApplication::clipboard()->text().contains("<b>qml-log-plain-text</b>"));
        for (int theme : {0,1,2}) { workflow.setTheme(theme); QCoreApplication::processEvents(); }
        if (qEnvironmentVariableIsSet("PMG_QML_LOG_CAPTURE")) {
            auto *window = qobject_cast<QQuickWindow *>(root); window->resize(1920, 1080); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("PMG_QML_LOG_CAPTURE")));
        }
        auto *clear = dialog->findChild<QObject *>("btn_log_clear"); QVERIFY(clear);
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked")); QCOMPARE(workflow.logs()->count(), 0);
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTest::qWait(15); qCInfo(appCategory) << "qml-log-plain-text while hidden";
        QTRY_COMPARE(workflow.logs()->visibleCount(), 1);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked")); QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlLoggingTest)
#include "qmlloggingtest.moc"
