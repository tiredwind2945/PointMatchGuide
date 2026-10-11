#include "ui/qml/states/logexportstate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/importpagestate.h"
#include <QBuffer>
#include <QFile>
#include <QDir>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <private/qzipreader_p.h>
#include <QtTest>

class QmlLogExportTest final : public QObject
{
    Q_OBJECT
    static bool write(const QString &root, const QString &name, const QByteArray &data)
    {
        const QString path = QDir(root).filePath(name); QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
    static QByteArray read(const QString &path)
    { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{}; }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void selectionSnapshotAndRoundtrip()
    {
        QTemporaryDir global, project, output;
        QVERIFY(write(global.path(), "system/20260905.log", QByteArray::fromHex("00ff0a")));
        QVERIFY(write(global.path(), "communication/20260905_104.log.1", "packet"));
        QVERIFY(write(global.path(), "performance/20260904.log", "old"));
        QVERIFY(write(global.path(), "system/secret.txt", "excluded"));
        QVERIFY(write(project.path(), "logs/system/20260905.log", "project"));
        LogExportState state(nullptr, global.path());
        state.refresh(project.path(), "2026-09-05", "2026-09-05"); QVERIFY(state.busy());
        state.toggleAll(); // Busy operations must not race with a new snapshot.
        QTRY_VERIFY(!state.busy()); QCOMPARE(state.files().size(), 3); QCOMPARE(state.selectedCount(), 3);
        QCOMPARE(state.selectedBytes(), qint64(16)); QVERIFY(state.scope().contains(project.path()));
        state.select(-1, true); state.select(999, true); QCOMPARE(state.selectedCount(), 3);
        state.toggleAll(); QCOMPARE(state.selectedCount(), 0); state.toggleAll(); QCOMPARE(state.selectedCount(), 3); state.toggleAll(); QCOMPARE(state.selectedCount(), 0);
        state.save(QUrl::fromLocalFile(output.filePath("empty.zip"))); QVERIFY(!state.busy()); QVERIFY(!QFile::exists(output.filePath("empty.zip")));
        state.toggleAll();
        QFile appended(global.filePath("system/20260905.log")); QVERIFY(appended.open(QIODevice::Append)); appended.write("later"); appended.close();
        state.save(QUrl::fromLocalFile(output.filePath("logs.zip"))); QVERIFY(state.busy());
        state.select(0, false); QCOMPARE(state.selectedCount(), 3);
        QTRY_VERIFY(!state.busy()); QVERIFY2(state.message().contains("已保存"), qPrintable(state.message()));
        QZipReader zip(output.filePath("logs.zip")); QCOMPARE(zip.status(), QZipReader::NoError);
        QCOMPARE(zip.fileInfoList().size(), 3);
        QCOMPARE(zip.fileData("global/system/20260905.log"), QByteArray::fromHex("00ff0a"));
        QCOMPARE(zip.fileData("global/communication/20260905_104.log.1"), QByteArray("packet"));
        QCOMPARE(zip.fileData("project/system/20260905.log"), QByteArray("project"));
        state.invalidate(); QCOMPARE(state.files().size(), 0); QCOMPARE(state.selectedCount(), 0);
        state.refresh({}, "2026-09-04", "2026-09-04"); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.files().size(), 1); QCOMPARE(state.selectedCount(), 1);
        state.refresh({}, "2026-02-30", "2026-09-05"); QVERIFY(!state.busy()); QVERIFY(state.files().isEmpty()); QVERIFY(state.message().contains("日期"));
        state.refresh({}, "2026-09-06", "2026-09-05"); QVERIFY(!state.busy()); QVERIFY(state.files().isEmpty());
    }
    void csvSnapshotAndFailureContracts()
    {
        QTemporaryDir dir; LogExportState state(nullptr, dir.path());
        QVector<LogRecord> rows{makeLogRecord(QDateTime::currentDateTime(), 1, "log.import", "中文,\"引号\"\n下一行"),
            makeLogRecord(QDateTime::currentDateTime(), 2, "log.app", "  =SUM(1,2)"),
            makeLogRecord(QDateTime::currentDateTime(), 1, "log.comm.packet.104", "TX 01 02 FF", 1)};
        state.prepareCsv(rows, "系统和报文 · 已冻结"); rows[0].text = "mutated";
        QCOMPARE(state.csvCount(), 3); QCOMPARE(state.csvPreview().size(), 3);
        QVERIFY(state.csvPreview()[0].toMap().value("message").toString().contains("下一行"));
        state.saveCsv(QUrl("https://example.org/log.csv")); QVERIFY(!state.busy()); QVERIFY(state.message().contains("本地"));
        state.saveCsv(QUrl::fromLocalFile(dir.filePath("log.zip"))); QVERIFY(!state.busy());
        state.saveCsv(QUrl::fromLocalFile(dir.filePath("log.csv"))); QVERIFY(state.busy());
        state.prepareCsv({}, "ignored while busy"); QCOMPARE(state.csvCount(), 3);
        QTRY_VERIFY(!state.busy()); QVERIFY(state.message().contains("已保存"));
        const auto data = read(dir.filePath("log.csv")); QVERIFY(data.startsWith(QByteArray::fromHex("efbbbf")));
        QVERIFY(data.contains(QString("中文,\"\"引号\"\"\n下一行").toUtf8()));
        QVERIFY(data.contains("\"'  =SUM(1,2)\"")); QVERIFY(data.contains("TX 01 02 FF")); QVERIFY(!data.contains("mutated"));
        state.saveCsv(QUrl::fromLocalFile(dir.filePath("missing/log.csv"))); QTRY_VERIFY(!state.busy()); QVERIFY(state.message().contains("失败"));
        state.prepareCsv({}, "empty"); state.saveCsv(QUrl::fromLocalFile(dir.filePath("empty.csv"))); QVERIFY(!state.busy()); QVERIFY(!QFile::exists(dir.filePath("empty.csv")));
        QVERIFY(write(dir.path(), "system/20260905.log", "global"));
        QVERIFY(write(dir.path(), "project/logs/performance/20260905.log", "performance"));
        state.refresh(dir.filePath("project"), "2026-09-05", "2026-09-05", false, true); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.files().size(), 1); QVERIFY(state.files()[0].toMap().value("path").toString().startsWith("project/"));
        QCOMPARE(state.selectedCount(), 1);
        state.refresh({}, "2026-09-05", "2026-09-05", false, true); QVERIFY(!state.busy()); QVERIFY(state.files().isEmpty()); QVERIFY(state.message().contains("请选择"));
    }
    void failuresPreserveDestination()
    {
        QTemporaryDir dir;
        QVERIFY(write(dir.path(), "system/20260905.log", "original source"));
        QVERIFY(write(dir.path(), "out.zip", "existing destination"));
        LogExportState state(nullptr, dir.path());
        state.refresh({}, "2026-09-05", "2026-09-05"); QTRY_VERIFY(!state.busy());
        state.save(QUrl("https://example.org/logs.zip")); QVERIFY(!state.busy()); QVERIFY(state.message().contains("本地"));
        state.save(QUrl::fromLocalFile(dir.filePath("not-a-zip.txt"))); QVERIFY(!state.busy());
        state.save(QUrl::fromLocalFile(dir.filePath("absent/out.zip"))); QTRY_VERIFY(!state.busy()); QVERIFY(state.message().contains("失败"));
        QVERIFY(write(dir.path(), "system/20260905.log", "x"));
        state.save(QUrl::fromLocalFile(dir.filePath("out.zip"))); QTRY_VERIFY(!state.busy());
        QVERIFY(state.message().contains("轮转")); QCOMPARE(read(dir.filePath("out.zip")), QByteArray("existing destination"));
        QVERIFY(QFile::remove(dir.filePath("system/20260905.log")));
        state.save(QUrl::fromLocalFile(dir.filePath("out.zip"))); QTRY_VERIFY(!state.busy());
        QVERIFY(!state.message().contains("已保存")); QCOMPARE(read(dir.filePath("out.zip")), QByteArray("existing destination"));
    }
    void rotationRejectsReplacementOfSameOrGreaterSize()
    {
        QTemporaryDir directory;
        const QString source = directory.filePath("system/20260905.log");
        for (const QByteArray replacement : {QByteArray("REPLACED"), QByteArray("REPLACED AND LONGER")}) {
            QVERIFY(write(directory.path(), "system/20260905.log", "ORIGINAL"));
            const auto files = LogArchive::listFiles(directory.path(), {}, QDate(2026,9,5), QDate(2026,9,5));
            QCOMPARE(files.size(), 1); QVERIFY(!files[0].identity.isEmpty());
            QVERIFY(QFile::rename(source, source + ".1"));
            QVERIFY(write(directory.path(), "system/20260905.log", replacement));
            const auto result = LogArchive::create(files);
            QVERIFY(result.error.contains("轮转")); QVERIFY(result.data.isEmpty());
            QVERIFY(QFile::remove(source + ".1"));
            const auto refreshed = LogArchive::listFiles(directory.path(), {}, QDate(2026,9,5), QDate(2026,9,5));
            const auto valid = LogArchive::create(refreshed); QVERIFY(valid.error.isEmpty());
            QBuffer buffer; buffer.setData(valid.data); QVERIFY(buffer.open(QIODevice::ReadOnly));
            QZipReader zip(&buffer); QCOMPARE(zip.fileData("global/system/20260905.log"), replacement);
        }
    }
    void archiveBoundaries()
    {
        QTemporaryDir dir; QVERIFY(write(dir.path(), "system/20260905.log", {}));
        const auto files = LogArchive::listFiles(dir.path(), {}, QDate(2026,9,5), QDate(2026,9,5)); QCOMPARE(files.size(), 1);
        QVERIFY(LogArchive::create(files).error.isEmpty()); QVERIFY(!LogArchive::create({}).error.isEmpty());
        QVERIFY(!LogArchive::create(QVector<LogArchive::File>(513, files.first())).error.isEmpty());
        for (qint64 bytes : {qint64(-1), LogArchive::MaxSourceBytes + 1, qint64(1)}) {
            auto invalid = files; invalid[0].bytes = bytes; QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        }
        auto invalid = files; invalid[0].archivePath = "../outside"; QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        invalid = files; invalid[0].relativePath = "../outside"; QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        invalid = files; invalid.append(files.first()); QVERIFY(!LogArchive::create(invalid).error.isEmpty());
#ifndef Q_OS_WIN
        QVERIFY(QFile::link(dir.filePath("system/20260905.log"), dir.filePath("system/20260906.log")));
        QCOMPARE(LogArchive::listFiles(dir.path(), {}, QDate(2026,9,5), QDate(2026,9,6)).size(), 1);
#endif
        QFile large(dir.filePath("system/20260907.log")); QVERIFY(large.open(QIODevice::WriteOnly)); QVERIFY(large.resize(LogArchive::MaxSourceBytes + 1)); large.close();
        LogExportState state(nullptr, dir.path()); state.refresh({}, "2026-09-07", "2026-09-07"); QTRY_VERIFY(!state.busy());
        state.save(QUrl::fromLocalFile(dir.filePath("too-big.zip"))); QVERIFY(!state.busy()); QVERIFY(state.message().contains("64 MiB"));
        QVERIFY(!QFile::exists(dir.filePath("too-big.zip")));
    }
    void selectionCountLimit()
    {
        QTemporaryDir dir;
        for (int i = 0; i < 513; ++i)
            QVERIFY(write(dir.path(), QString("system/20260905_%1.log").arg(i), {}));
        LogExportState state(nullptr, dir.path()); state.refresh({}, "2026-09-05", "2026-09-05"); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.selectedCount(), 513);
        state.save(QUrl::fromLocalFile(dir.filePath("logs.zip"))); QVERIFY(!state.busy()); QVERIFY(state.message().contains("512"));
        QVERIFY(!QFile::exists(dir.filePath("logs.zip")));
        state.select(0, false); QCOMPARE(state.selectedCount(), 512);
        state.save(QUrl::fromLocalFile(dir.filePath("logs.zip"))); QTRY_VERIFY(!state.busy());
        QVERIFY2(state.message().contains("已保存"), qPrintable(state.message()));
        QZipReader zip(dir.filePath("logs.zip")); QCOMPARE(zip.fileInfoList().size(), 512);
    }
    void destructionWaitsForSave()
    {
        QTemporaryDir dir; QVERIFY(write(dir.path(), "system/20260905.log", "shutdown snapshot"));
        {
            LogExportState state(nullptr, dir.path()); state.refresh({}, "2026-09-05", "2026-09-05"); QTRY_VERIFY(!state.busy());
            state.save(QUrl::fromLocalFile(dir.filePath("out.zip"))); QVERIFY(state.busy());
        }
        QZipReader zip(dir.filePath("out.zip")); QCOMPARE(zip.fileData("global/system/20260905.log"), QByteArray("shutdown snapshot"));
    }
    void qmlDialogAndExitGuard()
    {
        QTemporaryDir directory;
        WorkflowState workflow; ImportPageState imports;
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().first(); auto *window = qobject_cast<QQuickWindow *>(root); QVERIFY(window);
        auto *action = root->findChild<QObject *>("action_export_logs"); QVERIFY(action); QVERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "triggered"));
        auto *runtime = root->findChild<QObject *>("dlg_application_logs"); QVERIFY(runtime); QTRY_VERIFY(runtime->property("visible").toBool());
        QCOMPARE(runtime->property("viewMode").toInt(), 2);
        auto *dialog = runtime->findChild<QObject *>("grp_log_export"); QVERIFY(dialog); QVERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(!workflow.logExport()->busy());
        QVERIFY(write(directory.path(), "logs/system/20260905.log", "qml export"));
        dialog->setProperty("projectDirectory", directory.path());
        auto *from = dialog->findChild<QObject *>("le_log_export_from"); QVERIFY(from);
        auto *to = dialog->findChild<QObject *>("le_log_export_to"); QVERIFY(to);
        from->setProperty("text", "2026-09-05"); to->setProperty("text", "2026-09-05");
        QVERIFY(QMetaObject::invokeMethod(dialog, "showForProject", Q_ARG(QVariant, QVariant(directory.path()))));
        QTRY_VERIFY(!workflow.logExport()->busy());
        auto *save = dialog->findChild<QObject *>("btn_log_export_save"); QVERIFY(save); QVERIFY(save->property("enabled").toBool());
        workflow.logExport()->save(QUrl::fromLocalFile(directory.filePath("out.zip"))); QVERIFY(workflow.logExport()->busy());
        QVERIFY(!save->property("enabled").toBool());
        QVERIFY(!window->close()); QVERIFY(window->isVisible()); // A scheduled but not yet delivered completion still protects exit.
        QTRY_VERIFY(!workflow.logExport()->busy()); QVERIFY(workflow.logExport()->message().contains("已保存"));
        auto *notice = root->findChild<QObject *>("dlg_workflow_message"); QVERIFY(notice);
        QCOMPARE(notice->property("title").toString(), QStringLiteral("任务执行中"));
        QVERIFY(QMetaObject::invokeMethod(notice, "close"));
        for (int theme : {0,1,2}) { workflow.setTheme(theme); QCoreApplication::processEvents(); }
        if (qEnvironmentVariableIsSet("PMG_QML_LOG_EXPORT_CAPTURE")) {
            const QString path = qEnvironmentVariable("PMG_QML_LOG_EXPORT_CAPTURE");
            window->resize(1440, 900); workflow.setTheme(1); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(path));
            workflow.setTheme(2); window->resize(900, 780); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(path + ".narrow.png"));
        }
        from->setProperty("text", "2026-09-06"); QVERIFY(QMetaObject::invokeMethod(from, "textEdited"));
        QCOMPARE(workflow.logExport()->selectedCount(), 0); QVERIFY(workflow.logExport()->files().isEmpty());
        QVERIFY(!save->property("enabled").toBool());
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlLogExportTest)
#include "qmllogexporttest.moc"
