#include "test/projectdata/qmlimportfixture.h"
#include "projectdata/import/filecontenttask.h"
#include "ui/qml/states/filecontentstate.h"
#include "ui/qml/states/importpagestate.h"
#include <QCryptographicHash>
#include <QSemaphore>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <xlsxcell.h>

class QmlFileContentTest final : public QObject
{
    Q_OBJECT
    static QByteArray compositeRcd()
    {
        return QStringLiteral(
            "<!Entity=RCD>\n<合并计算参与量信息>\n@ sn reference des alias\n"
            "# 1 IED1LD0/GGIO1$ST$Ind$stVal 参与量 OP1\n</合并计算参与量信息>\n"
            "<合并计算生成量>\n@ sn merge_des data_id alias expression type private\n"
            "# 1 outer DST1 CALC (OP1=1) YX NULL\n</合并计算生成量>\n"
            "<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n"
            "# 1 7 DST1 合成遥信 NULL SinglePoint Positive true NULL\n"
            "# 2 9 IED2LD0/GGIO1$ST$Ind$stVal 普通遥信 NULL SinglePoint Positive true NULL\n"
            "</遥信转发信息>\n").toUtf8();
    }
    static bool importRcd(ProjectFixture &fixture, const QByteArray &contents = compositeRcd())
    {
        if (!fixture.init() || !fixture.importScd()) return false;
        const auto source = fixture.write("composite.rcd", contents);
        const auto preview = EngineeringImportTask::prepare(fixture.directory.path(), source, 2);
        return preview.isValid() && EngineeringImportTask::commit(preview.prepared, {}, {100, 0, 0, 0}).committed;
    }
    static bool writeFile(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
    }
    static bool registerContents(ProjectFixture &fixture, const QByteArray &contents)
    {
        const QString path = fixture.directory.filePath("replacement.rcd");
        if (!writeFile(path, contents)) return false;
        ProjectStore files; files.setDatabase(fixture.db);
        return files.saveProjectFile(2, "99", "replacement.rcd", path, contents.size(),
            QString::fromLatin1(QCryptographicHash::hash(contents, QCryptographicHash::Md5).toHex())) > 0;
    }
    static FileContentSnapshot sample(int fileType)
    {
        FileContentSnapshot snapshot;
        snapshot.headers = {"点名", "类型", "IED"};
        snapshot.types = {"遥信", "遥测"}; snapshot.ieds = {"A", "B"};
        snapshot.file = {{"file_name", QString::number(fileType) + ".rcd"}, {"version", "1"}};
        snapshot.rows = {{{"=unsafe", "遥信", "A"}, "遥信", "A", {}, {}},
                         {{"voltage", "遥测", "B"}, "遥测", "B", {}, {}}};
        return snapshot;
    }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
        QCoreApplication::setApplicationName("QmlFileContentTest-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    }
    void registeredRcdExpressionsAndImportedMembers()
    {
        ProjectFixture fixture; QVERIFY(importRcd(fixture));
        // The original selected source is no longer authoritative after commit.
        QVERIFY(writeFile(fixture.source.filePath("composite.rcd"), "not the imported RCD"));
        const auto connections = QSqlDatabase::connectionNames();
        const auto snapshot = FileContentTask::read(fixture.directory.path(), 2);
        QVERIFY2(snapshot.error.isEmpty(), qPrintable(snapshot.error));
        QCOMPARE(snapshot.rows.size(), 2);
        QCOMPARE(snapshot.headers.last(), QStringLiteral("原始合成表达式"));
        QCOMPARE(snapshot.rows.first().cells.first(), QString("107")); // Point offset does not change formula identity.
        QCOMPARE(snapshot.rows.first().cells.last(), QString("(OP1=1)"));
        QVERIFY(snapshot.rows.first().details.contains("[当前选择]"));
        QVERIFY(snapshot.rows.first().details.contains("IED1LD0/GGIO1$ST$Ind$stVal"));
        QVERIFY(snapshot.rows.last().cells.last().isEmpty());
        QVERIFY(snapshot.rows.last().details.contains("未提供该 Reference"));
        QVERIFY(snapshot.expressionStatus.contains("已从当前登记"));
        QVERIFY(snapshot.expressionsLoaded);
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
    }
    void relativeRegisteredCopyAndUppercaseDigest()
    {
        ProjectFixture fixture; QVERIFY(importRcd(fixture));
        const auto registered = FileContentReader::read(fixture.directory.path(), 2).file;
        QSqlQuery query(fixture.db);
        query.prepare("UPDATE project_file SET file_path=?,md5=UPPER(md5) WHERE file_type=2 AND is_current=1");
        query.addBindValue(QDir(fixture.directory.path()).relativeFilePath(registered.value("file_path").toString()));
        QVERIFY(query.exec());
        const auto snapshot = FileContentTask::read(fixture.directory.path(), 2);
        QVERIFY(snapshot.error.isEmpty()); QVERIFY(snapshot.expressionsLoaded);
        QCOMPARE(snapshot.rows.first().cells.last(), QString("(OP1=1)"));
    }
    void mixedCaseFormulaIdentifiers_data()
    {
        QTest::addColumn<QString>("reference");
        QTest::newRow("data-id") << QString("dSt1");
        QTest::newRow("alias") << QString("cAlC");
    }
    void mixedCaseFormulaIdentifiers()
    {
        QFETCH(QString, reference);
        auto contents = compositeRcd();
        contents.replace("outer DST1 CALC", "outer DsT1 CaLc");
        contents.replace("# 1 7 DST1", "# 1 7 " + reference.toUtf8());
        ProjectFixture fixture; QVERIFY(importRcd(fixture, contents));
        const auto snapshot = FileContentTask::read(fixture.directory.path(), 2);
        QVERIFY(snapshot.error.isEmpty()); QVERIFY(snapshot.expressionsLoaded);
        QCOMPARE(snapshot.rows.first().reference, reference);
        QCOMPARE(snapshot.rows.first().cells.last(), QString("(OP1=1)"));
        QVERIFY(snapshot.rows.first().details.contains("IED1LD0/GGIO1$ST$Ind$stVal"));
    }
    void sourceFailurePreservesCommittedRows_data()
    {
        QTest::addColumn<QString>("failure");
        for (const char *failure : {"missing", "changed", "missing-md5", "invalid", "too-large"})
            QTest::newRow(failure) << QString(failure);
    }
    void sourceFailurePreservesCommittedRows()
    {
        QFETCH(QString, failure);
        ProjectFixture fixture; QVERIFY(importRcd(fixture));
        const auto original = FileContentReader::read(fixture.directory.path(), 2);
        const auto path = original.file.value("file_path").toString();
        QString expected;
        if (failure == "missing") { QVERIFY(QFile::remove(path)); expected = "不存在"; }
        else if (failure == "changed") { QVERIFY(writeFile(path, "changed")); expected = "已变化"; }
        else if (failure == "missing-md5") {
            QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project_file SET md5=NULL WHERE file_type=2")); expected = "缺少有效摘要";
        } else if (failure == "invalid") { QVERIFY(registerContents(fixture, "invalid RCD")); expected = "加载失败"; }
        else { QFile large(path); QVERIFY(large.open(QIODevice::ReadWrite)); QVERIFY(large.resize(256LL * 1024 * 1024 + 1)); large.close(); expected = "超过 256"; }
        const auto snapshot = FileContentTask::read(fixture.directory.path(), 2);
        QVERIFY2(snapshot.error.isEmpty(), qPrintable(snapshot.error));
        QCOMPARE(snapshot.rows.size(), original.rows.size());
        QCOMPARE(snapshot.rows.first().cells.first(), original.rows.first().cells.first());
        QVERIFY2(snapshot.expressionStatus.contains(expected), qPrintable(snapshot.expressionStatus));
        QVERIFY(snapshot.rows.first().cells.last().isEmpty());
        QVERIFY(!snapshot.expressionsLoaded);
        QVERIFY(snapshot.rows.first().details.contains(original.rows.first().details));
    }
    void noFormulaAndInvalidCurrentRegistration()
    {
        ProjectFixture fixture; QVERIFY(importRcd(fixture));
        const auto noFormula = QStringLiteral("<!Entity=RCD>\n<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n"
            "# 1 7 IED1LD0/GGIO1$ST$Ind$stVal 普通遥信 NULL SinglePoint Positive true NULL\n</遥信转发信息>\n").toUtf8();
        QVERIFY(registerContents(fixture, noFormula));
        auto snapshot = FileContentTask::read(fixture.directory.path(), 2);
        QVERIFY(snapshot.error.isEmpty()); QCOMPARE(snapshot.rows.size(), 2);
        QVERIFY(snapshot.expressionStatus.contains("未提供合成表达式"));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project_file SET is_current=0 WHERE file_type=2"));
        snapshot = FileContentTask::read(fixture.directory.path(), 2);
        QVERIFY(!snapshot.error.isEmpty()); QVERIFY(snapshot.rows.isEmpty());
        QVERIFY(query.exec("UPDATE project_file SET is_current=1 WHERE file_type=2"));
        snapshot = FileContentTask::read(fixture.directory.path(), 2);
        QVERIFY(snapshot.error.contains("多个当前")); QVERIFY(snapshot.rows.isEmpty());
        QVERIFY(!FileContentTask::read(fixture.directory.path(), 0).error.isEmpty());
    }
    void iedMetadataIncludesDevicesWithoutPoints()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        IedStore ieds; ieds.setDatabase(fixture.db);
        QVERIFY(ieds.saveIED("EMPTY", "Example", "没有点位的设备", "AP2", "192.0.2.1", {}, {}, "198.51.100.1") > 0);
        const auto snapshot = FileContentTask::read(fixture.directory.path(), 1);
        QVERIFY(snapshot.error.isEmpty()); QCOMPARE(snapshot.iedMetadata.size(), 3);
        QVERIFY(snapshot.ieds.contains("EMPTY"));
        const auto device = snapshot.iedMetadata.first();
        QCOMPARE(device.value("name").toString(), QString("EMPTY"));
        QCOMPARE(device.value("manufacturer").toString(), QString("Example"));
        QCOMPARE(device.value("description").toString(), QString("没有点位的设备"));
        QCOMPARE(device.value("access_point").toString(), QString("AP2"));
        QCOMPARE(device.value("ip").toString(), QString("192.0.2.1"));
        QCOMPARE(device.value("ip_b").toString(), QString("198.51.100.1"));
        FileContentModel model; model.replace(snapshot.rows); model.filter("", "", "EMPTY");
        QVERIFY(model.visibleRows().isEmpty());
    }
    void asyncSelectionAndFilterRemainConsistent()
    {
        ProjectFixture fixture; QVERIFY(importRcd(fixture));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        QSemaphore started, proceed;
        FileContentState state(&imports, [&](const QString &, int type) {
            if (type == 1) { started.release(); proceed.acquire(); }
            return sample(type);
        });
        const auto unblock = qScopeGuard([&] { proceed.release(2); });
        state.openFile(1); QVERIFY(started.tryAcquire(1, 2000));
        state.openFile(2); state.filter("voltage", 2, 2);
        proceed.release();
        QTRY_VERIFY(!state.loading());
        QCOMPARE(state.currentFile().value("file_name").toString(), QString("2.rcd"));
        auto *model = qobject_cast<FileContentModel *>(state.model()); QVERIFY(model);
        QCOMPARE(model->rowCount(), 1); QCOMPARE(model->visibleRows().first().first(), QString("voltage"));
        state.openFile(1); QVERIFY(started.tryAcquire(1, 2000)); state.clear(); proceed.release();
        QTest::qWait(50); QVERIFY(!state.loading()); QCOMPARE(state.total(), 0); QVERIFY(state.headers().isEmpty());
    }
    void exportFreezesVisibleRowsAndPreservesExistingTarget()
    {
        ProjectFixture fixture; QVERIFY(importRcd(fixture));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        TableReport frozen;
        FileContentState state(&imports, [](const QString &, int type) { return sample(type); },
            [&](const TableReport &report, const QString &path) { frozen = report; return TableReportWriter::write(report, path); });
        state.openFile(2); QTRY_VERIFY(!state.loading());
        state.filter("unsafe", 1, 1); QVERIFY(state.canExport());
        const auto path = fixture.directory.filePath("filtered.xlsx");
        state.exportReport(QUrl::fromLocalFile(path)); QVERIFY(state.exporting());
        state.filter("voltage", 2, 2); // Later UI filters cannot alter the submitted export.
        QTRY_VERIFY(!state.exporting()); QVERIFY(state.exportMessage().contains("已导出"));
        QCOMPARE(frozen.rows.size(), 1); QCOMPARE(frozen.rows.first().first(), QString("=unsafe"));
        QXlsx::Document workbook(path); QVERIFY(workbook.load());
        const int dataRow = workbook.dimension().lastRow();
        QCOMPARE(workbook.read(dataRow, 1).toString(), QString("=unsafe"));
        QVERIFY(!workbook.cellAt(dataRow, 1)->hasFormula());
        QFile existing(path); QVERIFY(existing.open(QIODevice::ReadOnly)); const auto before = existing.readAll(); existing.close();
        state.exportReport(QUrl::fromLocalFile(path)); QTRY_VERIFY(!state.exporting());
        QVERIFY(state.exportMessage().contains("目标文件已存在"));
        QVERIFY(existing.open(QIODevice::ReadOnly)); QCOMPARE(existing.readAll(), before); existing.close();
        state.exportReport(QUrl("https://example.invalid/export.xlsx")); QVERIFY(!state.exporting());
        QVERIFY(state.exportMessage().contains("本地"));
        state.filter("no match", 0, 0); QVERIFY(!state.canExport());
    }
    void defaultExportProtectsProjectAndExportsExpressions()
    {
        ProjectFixture fixture; QVERIFY(importRcd(fixture));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        auto *state = qobject_cast<FileContentState *>(imports.fileContent()); QVERIFY(state);
        state->openFile(2); QTRY_VERIFY(!state->loading()); QVERIFY(state->canExport());
        state->filter("(OP1=1)", 0, 0);
        const auto path = fixture.directory.filePath("expressions.xlsx");
        state->exportReport(QUrl::fromLocalFile(path)); QVERIFY(state->exporting());
        QVERIFY(imports.busy()); QVERIFY(imports.pointMatchBusy());
        imports.closeProject(); QVERIFY(imports.hasProject());
        QTRY_VERIFY(!state->exporting());
        QXlsx::Document workbook(path); QVERIFY(workbook.load());
        QCOMPARE(workbook.read(workbook.dimension().lastRow(), 10).toString(), QString("(OP1=1)"));
        imports.closeProject(); QVERIFY(!imports.hasProject());
    }
    void qmlMetadataAndExportAvailability()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        IedStore ieds; ieds.setDatabase(fixture.db);
        QVERIFY(ieds.saveIED("EMPTY", "Example", "空设备", "AP2", "192.0.2.1", {}, {}, "198.51.100.1") > 0);
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        auto *state = qobject_cast<FileContentState *>(imports.fileContent()); QVERIFY(state);
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\nimport QtQuick.Controls\n"
            "ApplicationWindow {\n"
            "    id: host\n"
            "    required property QtObject contentState\n"
            "    width: 1200; height: 900; visible: true\n"
            "    readonly property color surface: 'white'\n"
            "    readonly property color ink: '#172030'\n"
            "    readonly property color muted: '#667080'\n"
            "    readonly property color accent: '#2360aa'\n"
            "    readonly property color edge: '#ccd0da'\n"
            "    readonly property color primaryFill: '#2360aa'\n"
            "    function themeColor(dark, light, black) { return light }\n"
            "    Loader {\n"
            "        objectName: 'file_content_loader'\n"
            "        Component.onCompleted: setSource('qrc:/qml/filecontentdialog.qml', {'state':host.contentState,'colors':host,'parent':host.contentItem})\n"
            "    }\n"
            "}", QUrl("qrc:/qml/filecontenttest.qml"));
        std::unique_ptr<QObject> root(component.createWithInitialProperties({{"contentState", QVariant::fromValue(static_cast<QObject *>(state))}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *loader = root->findChild<QObject *>("file_content_loader"); QVERIFY(loader);
        QTRY_VERIFY(loader->property("item").value<QObject *>());
        auto *dialog = loader->property("item").value<QObject *>();
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant, QVariant(QVariantMap{{"fileType", 1}, {"title", "SCD"}}))));
        QTRY_VERIFY(!state->loading());
        auto *metadata = dialog->findChild<QObject *>("txb_file_content_ied_metadata"); QVERIFY(metadata);
        QVERIFY(metadata->property("text").toString().contains("Example"));
        QVERIFY(metadata->property("text").toString().contains("AP2"));
        QVERIFY(metadata->property("text").toString().contains("198.51.100.1"));
        auto *iedFilter = dialog->findChild<QObject *>("cmb_file_content_ied"); QVERIFY(iedFilter);
        QVERIFY(iedFilter->setProperty("currentIndex", state->ieds().indexOf("EMPTY")));
        auto *model = qobject_cast<FileContentModel *>(state->model()); QVERIFY(model);
        QCOMPARE(model->rowCount(), 0);
        auto *exportButton = dialog->findChild<QObject *>("btn_file_content_export"); QVERIFY(exportButton);
        QVERIFY(!exportButton->property("enabled").toBool());
        QVERIFY(iedFilter->setProperty("currentIndex", 0));
        QVERIFY(exportButton->property("enabled").toBool());
    }
};

QTEST_MAIN(QmlFileContentTest)
#include "qmlfilecontenttest.moc"
