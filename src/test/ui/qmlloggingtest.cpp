#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/importpagestate.h"
#include "logging/logconfiguration.h"
#include "logging/logcategories.h"
#include <QClipboard>
#include <QFile>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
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
    static QQuickItem *visualItem(QQuickItem *parent, const QString &name)
    {
        if (parent->objectName() == name) return parent;
        for (auto *child : parent->childItems()) if (auto *found = visualItem(child, name)) return found;
        return nullptr;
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
        QVERIFY(model.index(0).data(LogListModel::Message).toString() == QString(5000, 'x'));
        for (int i = 0; i < 2001; ++i) model.append(now, 1, "log.app", QString::number(i));
        QCOMPARE(model.rowCount(), 2000); QCOMPARE(model.dropped(), 4);
        QCOMPARE(model.index(0).data(LogListModel::Message).toString(), QString("2000"));
        QCOMPARE(model.index(1999).data(LogListModel::Message).toString(), QString("1"));
        QVERIFY(!model.data({}, LogListModel::Message).isValid());
        model.clear(); QCOMPARE(model.rowCount(), 0); QCOMPARE(model.dropped(), 0);
    }
    void typedRecordsAndIndependentBudgets()
    {
        const auto now = QDateTime::currentDateTime();
        auto packet = makeLogRecord(now, 1, "powercomm.comm.packet.104", "RX 01 02 0A FF", 1);
        QCOMPARE(packet.direction, QString("RX")); QCOMPARE(packet.bytes, 4);
        QCOMPARE(packet.hex, QString("01 02 0A FF")); QVERIFY(packet.channel.isEmpty());
        const auto identified = makeLogRecord(now, 1, "powercomm.comm.packet.104",
            "RX endpoint=192.0.2.1:2404 session=2 capturedAt=2026-10-10T00:00:00Z bytes=6 68 04 43 00 00 00", 1);
        QCOMPARE(identified.channel, QString("192.0.2.1:2404")); QCOMPARE(identified.bytes, 6);
        QCOMPARE(makeLogRecord(now, 1, "log.comm.packet.104", "RX 01 02", 1, true).bytes, -1);
        auto mms = makeLogRecord(now, 0, "powercomm.comm.packet.mms", "client TX 192.0.2.1 102 \"03 00 01 02\"", 1);
        QCOMPARE(mms.bytes, 4); QVERIFY(mms.channel.contains("192.0.2.1"));
        auto unknown = makeLogRecord(now, 1, "log.comm.packet.ntp", "not a hex frame", 1);
        QCOMPARE(unknown.bytes, -1); QVERIFY(unknown.direction.isEmpty());
        auto perf = makeLogRecord(now, 2, "log.performance.runtime", "{\"event\":\"event_loop_stall\",\"cpu_percent\":12.5,\"nested\":{}}", 2);
        QCOMPARE(perf.event, QString("event_loop_stall")); QCOMPARE(perf.metrics.size(), 1);
        const auto actualCpu = makeLogRecord(now, 2, "log.performance.runtime",
            "{\"event\":\"event_loop_stall\",\"process_cpu_percent\":24.2}", 2);
        QCOMPARE(actualCpu.metrics[0].toMap().value("label").toString(), QString("CPU"));
        QCOMPARE(actualCpu.metrics[0].toMap().value("value").toString(), QString("24.2%"));
        QVERIFY(makeLogRecord(now, 1, "log.performance", "{broken", 2).metrics.isEmpty());
        LogListModel model; LogViewFilter filter; filter.setSourceModel(&model);
        model.append(now, 2, "log.app", "keep system"); model.append(perf);
        for (int i = 0; i < 2001; ++i) model.append(packet);
        QCOMPARE(model.count(0), 1); QCOMPARE(model.count(1), 2000); QCOMPARE(model.count(2), 1);
        QCOMPARE(model.dropped(1), 1); QCOMPARE(model.anomalies(-1), 2);
        filter.setKind(1); filter.setCriteria(-1, {}, "01", "IEC 104", {}, "RX"); QCOMPARE(filter.rowCount(), 2000);
        filter.setCriteria(-1, {}, {}, "MMS"); QCOMPARE(filter.rowCount(), 0);
        filter.setKind(-1); filter.setCriteria(-1, {}, {}, {}, {}, {}, true); QCOMPARE(filter.rowCount(), 2);
        auto oldPacket = packet; oldPacket.id = 1; oldPacket.time = now.addDays(-1); oldPacket.text = "older backlog";
        model.append(oldPacket); QCOMPARE(model.count(1), 2000); QCOMPARE(model.dropped(1), 2);
        for (int row = 0; row < model.rowCount(); ++row) QVERIFY(model.index(row).data(LogListModel::Message).toString() != "older backlog");
        LogListModel ordered; auto beforeClockChange = packet; beforeClockChange.id = 1;
        auto afterClockChange = packet; afterClockChange.id = 2; afterClockChange.time = now.addDays(-1);
        ordered.append(beforeClockChange); ordered.append(afterClockChange); QCOMPARE(ordered.record(0).id, quint64(2));
        auto oneByte = makeLogRecord(now, 1, "log.comm.packet.mms", "RX FF", 1); QCOMPARE(oneByte.bytes, 1);
        auto corruptTail = makeLogRecord(now, 1, "log.comm.packet.104", QString("RX ") + QString("01 ").repeated(10000) + "invalid", 1); QCOMPARE(corruptTail.bytes, -1);
        const int oldCount = model.rowCount(); model.append(makeLogRecord(now, 1, "log.app", QString(9 * 1024 * 1024, 'x')));
        QCOMPARE(model.rowCount(), oldCount); QCOMPARE(model.dropped(0), 1);
    }
    void hiddenWindowDoesNotUpdatePresentation()
    {
        QTemporaryDir directory;
        auto config = pointMatchLogConfiguration(); config.baseDirectory = directory.path();
        LogManager logger(config); QVERIFY(logger.install());
        LogPageState logs; logs.attach(&logger); logs.setActive(false);
        QSignalSpy inserted(logs.table(), &QAbstractItemModel::rowsInserted);
        QSignalSpy reset(logs.table(), &QAbstractItemModel::modelReset);
        QSignalSpy changed(&logs, &LogPageState::changed);
        QVector<LogManager::LogEntry> entries;
        const auto now = QDateTime::currentDateTime();
        for (int i = 0; i < 6003; ++i)
            entries.append({now, 1, "log.app", QString::number(i), i % 3, false, quint64(i + 1)});
        logger.entriesLogged(entries);
        QCOMPARE(logs.visibleCount(), 0); QCOMPARE(inserted.size(), 0); QCOMPARE(reset.size(), 0); QCOMPARE(changed.size(), 0);
        logs.setActive(true); logs.setKind(-1);
        QCOMPARE(logs.count(), 6000); QCOMPARE(reset.size(), 1); QCOMPARE(inserted.size(), 0);
        QCOMPARE(logs.dropped(), 3); QCOMPARE(logs.visibleRecords().first().text, QString("6002"));
        logs.setPaused(true); logs.setActive(false);
        logger.entriesLogged({{now, 2, "log.app", "paused while hidden", 0, false, 7000}});
        QCOMPARE(logs.pendingCount(), qint64(1)); logs.setActive(true);
        QCOMPARE(logs.visibleRecords().first().text, QString("6002"));
        logs.setPaused(false); QCOMPARE(logs.visibleRecords().first().text, QString("paused while hidden"));
        logs.setActive(false); logs.clear(); logs.setActive(true); QCOMPARE(logs.count(), 0);
    }
    void storageFailureAndRetentionConfiguration()
    {
        QTemporaryDir directory;
        const auto settingsPath = directory.filePath("logging.ini");
        QFile settings(settingsPath); QVERIFY(settings.open(QIODevice::WriteOnly));
        settings.write("[storage]\nretentionDays=7\n"); settings.close();
        QCOMPARE(pointMatchLogConfiguration(settingsPath).globalRetentionDays, 7);
        QVERIFY(settings.open(QIODevice::WriteOnly | QIODevice::Truncate));
        settings.write("[storage]\nretentionDays=-1\n"); settings.close();
        QCOMPARE(pointMatchLogConfiguration(settingsPath).globalRetentionDays, 30);
        QVERIFY(settings.open(QIODevice::WriteOnly | QIODevice::Truncate));
        settings.write("[storage]\nretentionDays=invalid\n"); settings.close();
        QCOMPARE(pointMatchLogConfiguration(settingsPath).globalRetentionDays, 30);
        auto config = pointMatchLogConfiguration(); config.baseDirectory = directory.filePath("blocked"); config.notificationIntervalMs = 1;
        QFile blocker(config.baseDirectory); QVERIFY(blocker.open(QIODevice::WriteOnly)); blocker.write("x"); blocker.close();
        LogManager logger(config); QVERIFY(logger.install()); WorkflowState workflow; auto &logs = *workflow.logs(); logs.attach(&logger);
        ImportPageState imports; QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().first();
        auto *button = root->findChild<QObject *>("btn_logs"); QVERIFY(button);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        auto *banner = root->findChild<QObject *>("lbl_log_storage_error"); QVERIFY(banner);
        qCCritical(appCategory) << "disk failure";
        QTRY_VERIFY(!logs.storageHealthy()); QVERIFY(!logs.storageError().isEmpty());
        QTRY_VERIFY(banner->property("visible").toBool()); QVERIFY(banner->property("text").toString().contains("未保存"));
        QTRY_VERIFY(logs.visibleText().contains("日志写盘失败"));
        QVERIFY(QFile::remove(config.baseDirectory)); qCInfo(appCategory) << "storage recovered";
        QTRY_VERIFY(logs.storageHealthy()); QVERIFY(logs.storageError().isEmpty());
        QTRY_VERIFY(!banner->property("visible").toBool()); QCOMPARE(warnings.size(), 0);
    }
    void pauseSelectionAndClear()
    {
        QTemporaryDir directory;
        auto config = pointMatchLogConfiguration(); config.baseDirectory = directory.path(); config.notificationIntervalMs = 1;
        LogManager logger(config); QVERIFY(logger.install()); LogPageState logs; logs.attach(&logger);
        qCInfo(appCategory).noquote() << "first full text"; QTRY_COMPARE(logs.count(), 1);
        logs.selectRow(0); const auto selectedId = logs.selected().value("recordId");
        logs.setPaused(true);
        qCInfo(appCategory) << "pending system"; qCInfo(iec104PacketCategory).noquote() << "TX 01 02";
        QTRY_COMPARE(logs.pendingCount(), 2); QCOMPARE(logs.count(), 1); QCOMPARE(logs.counts()[1].toInt(), 0);
        logs.setPaused(false); QCOMPARE(logs.count(), 2); QCOMPARE(logs.counts()[1].toInt(), 1);
        QCOMPARE(logs.selected().value("recordId"), selectedId); QCOMPARE(logs.selected().value("message").toString(), QString("first full text"));
        logs.setKind(1); logs.filter(-1, {}, {}, "IEC 104", {}, "TX"); QCOMPARE(logs.visibleCount(), 1);
        logs.setPaused(true); qCInfo(appCategory) << "must clear pending"; QTRY_COMPARE(logs.pendingCount(), 1);
        logs.clear(); logs.setPaused(false); logs.setKind(-1); QCOMPARE(logs.count(), 0); QVERIFY(logs.selected().isEmpty());
        qCInfo(appCategory) << "immediately after clear"; QTRY_COMPARE(logs.count(), 1);
        logs.setKind(99); QCOMPARE(logs.kind(), -1);
        logs.clear();
        logs.setKind(0); logs.setPaused(false);
        qCInfo(appCategory).noquote() << QString(5000, 'x'); QTRY_COMPARE(logs.count(), 1);
        logs.selectRow(0); QCOMPARE(logs.selected().value("message").toString().size(), 5000);
        LogExportState exportState; logs.prepareCsv(&exportState, "full text");
        QCOMPARE(exportState.csvCount(), 1); QCOMPARE(exportState.csvPreview()[0].toMap().value("message").toString().size(), 5000);
    }
    void runtimeRoutingAndThreadDelivery()
    {
        QTemporaryDir global, project; QVERIFY(global.isValid()); QVERIFY(project.isValid());
        auto config = pointMatchLogConfiguration(); config.baseDirectory = global.path(); config.notificationIntervalMs = 10;
        config.releaseFilterRules.clear();
        LogManager logger(config); QString error; QVERIFY2(logger.install(&error), qPrintable(error));
        WorkflowState workflow; auto *logs = workflow.logs(); logs->setActive(true); logs->attach(&logger); QVERIFY(logs->available());
        logger.setContextDirectory(project.path());
        auto task = QtConcurrent::run([] { qCInfo(importCategory) << "qml-log-worker-token"; }); task.waitForFinished();
        qCWarning(appCategory) << "qml-log-global-token";
        qCInfo(iec104PacketCategory) << "qml-packet-token";
        qCInfo(runtimePerformanceCategory) << "qml-performance-token";
        logs->filter(-1, {}, "qml-log-"); QTRY_COMPARE(logs->visibleCount(), 2);
        QCOMPARE(logs->count(), 2); // Default system view remains independent of the other streams.
        logs->setKind(1); logs->filter(-1, {}, {}); QCOMPARE(logs->visibleCount(), 1);
        logs->setKind(2); QCOMPARE(logs->visibleCount(), 1);
        logs->setKind(-1); QCOMPARE(logs->visibleCount(), 4);
        logs->setKind(0);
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
    void rightClickCopiesFullMessageAcrossRefresh()
    {
        QTemporaryDir directory;
        auto config = pointMatchLogConfiguration(); config.baseDirectory = directory.path(); config.notificationIntervalMs = 10;
        LogManager logger(config); QVERIFY(logger.install());
        WorkflowState workflow; workflow.logs()->attach(&logger);
        ImportPageState imports;
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("btn_logs"), "clicked"));
        auto *dialog = window->findChild<QObject *>("dlg_application_logs"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        const QString message = QStringLiteral("copy-long-target ") + QString(1800, QChar(u'中')) + " 原文结尾";
        qCInfo(appCategory).noquote() << message;
        auto *search = dialog->findChild<QObject *>("le_log_search"); QVERIFY(search);
        QVERIFY(search->setProperty("text", "copy-long-target"));
        QTRY_COMPARE(workflow.logs()->visibleCount(), 1);
        const auto id = workflow.logs()->table()->index(0, 0).data(LogListModel::RecordId).toString();
        QQuickItem *content = nullptr;
        QTRY_VERIFY((content = visualItem(window->contentItem(), "lbl_log_content_" + id)));
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
            content->mapToScene(QPointF(content->width() / 2, content->height() / 2)).toPoint());
        auto *menu = dialog->findChild<QObject *>("menu_table_copy"); QVERIFY(menu);
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(workflow.logs()->selected().isEmpty());
        auto *copy = menu->findChild<QObject *>("menu_table_copy_cell"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), message);
        workflow.logs()->clear();
        QTRY_COMPARE(workflow.logs()->visibleCount(), 0);
        copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QVERIFY(QGuiApplication::clipboard()->text().endsWith('\t' + message));
        QCOMPARE(warnings.count(), 0);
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
        qCInfo(appCategory).noquote() << "<b>qml-log-plain-text</b>";
        QTRY_VERIFY(workflow.logs()->count() > 0);
        auto *search = dialog->findChild<QObject *>("le_log_search"); QVERIFY(search);
        search->setProperty("text", "qml-log-plain-text"); QTRY_COMPARE(workflow.logs()->visibleCount(), 1);
        auto *copy = dialog->findChild<QObject *>("btn_log_copy"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "clicked"));
        QVERIFY(QGuiApplication::clipboard()->text().contains("<b>qml-log-plain-text</b>"));
        workflow.logs()->selectRow(0);
        QCOMPARE(workflow.logs()->selected().value("message").toString(), QString("<b>qml-log-plain-text</b>"));
        auto *csv = root->findChild<QObject *>("btn_log_csv"); QVERIFY(csv); QVERIFY(csv->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(csv, "clicked")); QCOMPARE(dialog->property("viewMode").toInt(), 1);
        QCOMPARE(workflow.logExport()->csvCount(), 1);
        qCInfo(appCategory) << "csv-snapshot-excluded"; QTest::qWait(35); QCOMPARE(workflow.logExport()->csvCount(), 1);
        if (qEnvironmentVariableIsSet("PMG_QML_LOG_CAPTURE")) {
            auto *window = qobject_cast<QQuickWindow *>(root); window->resize(1440, 900); workflow.setTheme(1); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("PMG_QML_LOG_CAPTURE") + ".csv.png"));
        }
        auto *windowForExport = qobject_cast<QQuickWindow *>(root); QVERIFY(windowForExport);
        workflow.logExport()->saveCsv(QUrl::fromLocalFile(directory.filePath("screen.csv"))); QVERIFY(workflow.logExport()->busy());
        auto *close = root->findChild<QObject *>("btn_log_close"); QVERIFY(close); QVERIFY(!close->property("enabled").toBool());
        QVERIFY(!windowForExport->close()); QVERIFY(windowForExport->isVisible());
        QTRY_VERIFY(!workflow.logExport()->busy());
        QFile exported(directory.filePath("screen.csv")); QVERIFY(exported.open(QIODevice::ReadOnly));
        const auto csvData = exported.readAll(); QVERIFY(csvData.contains("qml-log-plain-text")); QVERIFY(!csvData.contains("snapshot-excluded"));
        auto *notice = root->findChild<QObject *>("dlg_workflow_message"); QVERIFY(notice); QVERIFY(QMetaObject::invokeMethod(notice, "close"));
        auto *back = root->findChild<QObject *>("btn_log_export_back"); QVERIFY(back);
        QVERIFY(QMetaObject::invokeMethod(back, "clicked")); QCOMPARE(dialog->property("viewMode").toInt(), 0);
        for (int theme : {0,1,2}) { workflow.setTheme(theme); QCoreApplication::processEvents(); }
        if (qEnvironmentVariableIsSet("PMG_QML_LOG_CAPTURE")) {
            auto *window = qobject_cast<QQuickWindow *>(root); QVERIFY(window);
            auto *logs = workflow.logs(); const QString path = qEnvironmentVariable("PMG_QML_LOG_CAPTURE");
            window->resize(1440, 900); workflow.setTheme(1); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(path));
            search->setProperty("text", "");
            qCInfo(iec104PacketCategory).noquote() << "RX 01 01 03 00 01 00 64 00 00 01";
            qCWarning(runtimePerformanceCategory).noquote() << "{\"event\":\"event_loop_stall\",\"event_loop_lag_ms\":360,\"cpu_percent\":24.2,\"resident_bytes\":129000000}";
            QTRY_COMPARE(logs->counts()[1].toInt(), 1); QTRY_COMPARE(logs->counts()[2].toInt(), 1);
            for (int kind : {1, 2}) {
                auto *tab = visualItem(window->contentItem(), QString("btn_log_kind_%1").arg(kind)); QVERIFY(tab);
                QVERIFY(QMetaObject::invokeMethod(tab, "clicked")); logs->selectRow(0); QTest::qWait(100);
                QVERIFY(window->grabWindow().save(path + QString(".%1.png").arg(kind)));
            }
            workflow.setTheme(0); QTest::qWait(100); QVERIFY(window->grabWindow().save(path + ".standard.png"));
            workflow.setTheme(2); QTest::qWait(100); QVERIFY(window->grabWindow().save(path + ".dark.png"));
            window->resize(900, 780); QTest::qWait(100); QVERIFY(window->grabWindow().save(path + ".narrow.png"));
            auto *tab = visualItem(window->contentItem(), "btn_log_kind_0"); QVERIFY(QMetaObject::invokeMethod(tab, "clicked"));
            search->setProperty("text", "qml-log-plain-text");
        }
        auto *clear = dialog->findChild<QObject *>("btn_log_clear"); QVERIFY(clear);
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked")); QCOMPARE(workflow.logs()->count(), 0);
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTest::qWait(15); qCInfo(appCategory) << "qml-log-plain-text while hidden";
        QTest::qWait(35); QCOMPARE(workflow.logs()->visibleCount(), 0);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked")); QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(workflow.logs()->visibleCount(), 1);
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlLoggingTest)
#include "qmlloggingtest.moc"
