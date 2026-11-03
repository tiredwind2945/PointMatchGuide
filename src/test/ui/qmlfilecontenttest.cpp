#include "test/projectdata/qmlimportfixture.h"
#include "projectdata/import/filecontenttask.h"
#include "ui/qml/states/filecontentstate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include <QClipboard>
#include <QCryptographicHash>
#include <QSemaphore>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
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
    static void prepareQmlHost(QQmlComponent &component)
    {
        component.setData(
            "import QtQuick\nimport QtQuick.Controls\nimport \"qrc:/qml\" as Pages\n"
            "ApplicationWindow {\n"
            "    id: host\n"
            "    required property QtObject contentState\n"
            "    width: 1200; height: 900; visible: true\n"
            "    readonly property bool dark: false\n"
            "    readonly property color surface: 'white'\n"
            "    readonly property color ink: '#172030'\n"
            "    readonly property color muted: '#667080'\n"
            "    readonly property color accent: '#2360aa'\n"
            "    readonly property color edge: '#ccd0da'\n"
            "    readonly property color primaryFill: '#2360aa'\n"
            "    function themeColor(dark, light, black) { return light }\n"
            "    Pages.FileContentWindow { state: host.contentState; colors: host; ownerWindow: host }\n"
            "}", QUrl("qrc:/qml/filecontenttest.qml"));
    }
    static QQuickItem *findVisualItem(QQuickItem *parent, const QString &name)
    {
        if (!parent) return nullptr;
        if (parent->objectName() == name) return parent;
        for (auto *child : parent->childItems())
            if (auto *item = findVisualItem(child, name)) return item;
        return nullptr;
    }
    struct DialogHost
    {
        QQmlApplicationEngine engine;
        QQmlComponent component{&engine};
        std::unique_ptr<QObject> root;
        explicit DialogHost(FileContentState &state)
        {
            prepareQmlHost(component);
            root.reset(component.createWithInitialProperties({{"contentState", QVariant::fromValue(static_cast<QObject *>(&state))}}));
        }
        QQuickWindow *window() const { return qobject_cast<QQuickWindow *>(dialog()); }
        QQuickWindow *ownerWindow() const { return qobject_cast<QQuickWindow *>(root.get()); }
        QObject *dialog() const { return root ? root->findChild<QObject *>("dlg_import_file") : nullptr; }
    };
    static FileContentSnapshot reviewSnapshot(int fileType, int rowCount = 96)
    {
        FileContentSnapshot snapshot;
        snapshot.file = {{"file_name", fileType == 1 ? "station.scd" : "points.rcd"},
            {"version", "20261013"}, {"create_time", "2026-10-13 09:30:26"},
            {"file_path", "/project/imported/" + QString(fileType == 1 ? "station.scd" : "points.rcd")}};
        snapshot.headers = fileType == 1
            ? QStringList{"IED", "类型", "Reference", "FC", "LD", "LN", "DO", "DA", "描述"}
            : QStringList{"点号", "类型", "名称", "描述", "别名", "Reference", "负序", "带时标", "子信号数", "原始合成表达式"};
        snapshot.types = {"遥信", "遥测"};
        if (fileType == 1) {
            for (int ied = 0; ied < 8; ++ied) {
                const QString name = QString("IED%1").arg(ied + 1);
                snapshot.ieds.append(name);
                snapshot.iedMetadata.append({{"name", name}, {"manufacturer", "Example Electric"},
                    {"description", "线路保护测控装置"}, {"access_point", "S1"},
                    {"ip", QString("192.0.2.%1").arg(ied + 1)}});
            }
        } else {
            snapshot.expressionStatus = "已从当前登记 RCD 副本读取原始合成表达式。";
        }
        for (int row = 0; row < rowCount; ++row) {
            FileContentRow point;
            point.type = row % 2 ? "遥测" : "遥信";
            point.ied = QString("IED%1").arg(row % 8 + 1);
            point.reference = point.ied + "LD0/GGIO1$ST$Ind$stVal";
            const QString name = QString("线路%1保护动作").arg(row + 1);
            point.cells = fileType == 1
                ? QStringList{point.ied, point.type, point.reference, "ST", "LD0", "GGIO1", "Ind", "stVal", name}
                : QStringList{QString::number(1001 + row), point.type, name, "断路器三相位置及保护动作状态", "Trip", point.reference, "否", "是", "1", "(OP1=1)"};
            for (int line = 0; line < 24; ++line)
                point.details += QString("参与量%1：%2\n").arg(line + 1).arg(point.reference);
            snapshot.rows.append(std::move(point));
        }
        return snapshot;
    }
    static QRectF sceneBounds(QQuickItem *item)
    {
        return QRectF(item->mapToScene(QPointF()), QSizeF(item->width(), item->height()));
    }
    static QQuickItem *itemAtIndex(QQuickItem *view, int row)
    {
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, row));
        return item;
    }
    static void clickItem(QQuickWindow *window, QQuickItem *item)
    {
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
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
    void visiblePointSnapshotAndUnchangedFilters()
    {
        FileContentModel model;
        const auto snapshot = sample(2);
        model.replace(snapshot.rows);
        QCOMPARE(model.pointAt(0).value("cells").toStringList(), snapshot.rows.first().cells);
        QVERIFY(model.pointAt(-1).isEmpty());
        QVERIFY(model.pointAt(model.rowCount()).isEmpty());
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        model.filter("", "", "");
        QCOMPARE(resets.size(), 0);
        model.filter("voltage", "遥测", "B");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.pointAt(0).value("cells").toStringList(), snapshot.rows.last().cells);
        QCOMPARE(model.pointAt(0).value("type").toString(), QString("遥测"));
        QCOMPARE(model.pointAt(0).value("ied").toString(), QString("B"));
        QVERIFY(model.pointAt(1).isEmpty());
        QCOMPARE(resets.size(), 1);
        model.filter("  VOLTAGE  ", "遥测", "B");
        QCOMPARE(resets.size(), 1);
        model.filter("missing", "", "");
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(model.pointAt(0).isEmpty());
        QCOMPARE(resets.size(), 2);
        model.filter("", "", "");
        QCOMPARE(model.visibleRows().size(), snapshot.rows.size());
        QCOMPARE(resets.size(), 3);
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
        prepareQmlHost(component);
        std::unique_ptr<QObject> root(component.createWithInitialProperties({{"contentState", QVariant::fromValue(static_cast<QObject *>(state))}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *dialog = root->findChild<QObject *>("dlg_import_file"); QVERIFY(dialog);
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
    void qmlTitleBarClosesEachFileType_data()
    {
        QTest::addColumn<int>("fileType");
        QTest::addColumn<QString>("title");
        QTest::newRow("scd") << 1 << QString("SCD");
        QTest::newRow("rcd") << 2 << QString("RCD");
        QTest::newRow("master") << 3 << QString("主站点表");
        QTest::newRow("cime") << 4 << QString("CIME");
    }
    void qmlTitleBarClosesEachFileType()
    {
        QFETCH(int, fileType);
        QFETCH(QString, title);
        ProjectFixture fixture; QVERIFY(fixture.init());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        const auto snapshot = sample(fileType);
        FileContentState state(&imports, [snapshot](const QString &, int) { return snapshot; });
        DialogHost host(state); QVERIFY2(host.root, qPrintable(host.component.errorString()));
        auto *window = host.window(); QVERIFY(window);
        QTRY_VERIFY(host.dialog());
        auto *dialog = host.dialog();
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant,
            QVariant(QVariantMap{{"fileType", fileType}, {"title", title}}))));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(!state.loading());
        QCOMPARE(window->transientParent(), host.ownerWindow());
        QCOMPARE(window->modality(), Qt::NonModal);
        QVERIFY(window->findChild<QObject *>("area_window_drag"));
        auto *titleLabel = findVisualItem(window->contentItem(), "lbl_window_title");
        auto *close = findVisualItem(window->contentItem(), "btn_window_close");
        auto *maximize = findVisualItem(window->contentItem(), "btn_window_maximize");
        auto *minimize = findVisualItem(window->contentItem(), "btn_window_minimize");
        QVERIFY(titleLabel && close && maximize && minimize);
        QCOMPARE(titleLabel->property("text").toString(), title + QStringLiteral(" · 文件点位"));
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QVERIFY(QMetaObject::invokeMethod(minimize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant,
            QVariant(QVariantMap{{"fileType", fileType}, {"title", title}}))));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QTRY_VERIFY(!state.loading());
        QVERIFY(close->isVisible() && close->isEnabled());
        clickItem(window, close);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(state.currentFile().isEmpty());
    }
    void qmlViewerFollowsProjectAndOwnerLifetime()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)},
                                     {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *owner = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(owner);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        auto *viewer = owner->findChild<QQuickWindow *>("dlg_import_file"); QVERIFY(viewer);
        auto *button = findVisualItem(owner->contentItem(), "btn_file_details_0"); QVERIFY(button);
        QTRY_VERIFY(button->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(viewer->isVisible());
        auto *content = qobject_cast<FileContentState *>(imports.fileContent()); QVERIFY(content);
        QTRY_VERIFY(!content->loading());
        QVERIFY(!content->currentFile().isEmpty());
        imports.closeProject();
        QTRY_VERIFY(!imports.hasProject());
        QTRY_VERIFY(!viewer->isVisible());
        QVERIFY(content->currentFile().isEmpty());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        button = findVisualItem(owner->contentItem(), "btn_file_details_0"); QVERIFY(button);
        QTRY_VERIFY(button->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(viewer->isVisible());
        QTRY_VERIFY(!owner->property("shutdownBlocked").toBool());
        QVERIFY(owner->close());
        QTRY_VERIFY(!viewer->isVisible());
        QCOMPARE(warnings.size(), 0);
    }
    void qmlTableScrollBars_data()
    {
        QTest::addColumn<int>("columnCount");
        QTest::addColumn<int>("rowCount");
        QTest::newRow("wide-long") << 10 << 81;
        QTest::newRow("wide-empty") << 10 << 0;
        QTest::newRow("narrow-short") << 3 << 2;
    }
    void qmlTableScrollBars()
    {
        QFETCH(int, columnCount);
        QFETCH(int, rowCount);
        FileContentSnapshot snapshot;
        snapshot.file = {{"file_name", "scrollbars.rcd"}, {"version", "1"}};
        snapshot.types = {"遥信"};
        for (int column = 0; column < columnCount; ++column)
            snapshot.headers.append(QString("列%1").arg(column));
        for (int row = 0; row < rowCount; ++row) {
            FileContentRow point;
            point.type = "遥信";
            for (int column = 0; column < columnCount; ++column)
                point.cells.append(column == 0 && row == 0 ? QString("unique-point")
                    : QString("点%1列%2").arg(row).arg(column));
            snapshot.rows.append(std::move(point));
        }
        ProjectFixture fixture; QVERIFY(fixture.init());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        FileContentState state(&imports, [snapshot](const QString &, int) { return snapshot; });
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        QQmlComponent component(&engine);
        prepareQmlHost(component);
        std::unique_ptr<QObject> root(component.createWithInitialProperties({{"contentState", QVariant::fromValue(static_cast<QObject *>(&state))}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *dialog = root->findChild<QObject *>("dlg_import_file"); QVERIFY(dialog);
        auto *window = qobject_cast<QQuickWindow *>(dialog); QVERIFY(window);
        window->resize(1112, 792);
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant, QVariant(QVariantMap{{"fileType", 2}, {"title", "RCD"}}))));
        QTRY_VERIFY(!state.loading());
        QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));
        QTRY_VERIFY(findVisualItem(window->contentItem(), "grp_file_content_table"));
        auto *viewport = findVisualItem(window->contentItem(), "grp_file_content_table");
        auto *points = findVisualItem(window->contentItem(), "lsv_file_content_points");
        auto *horizontalBar = findVisualItem(window->contentItem(), "scb_file_content_horizontal");
        auto *verticalBar = findVisualItem(window->contentItem(), "scb_file_content_vertical");
        QVERIFY(points && horizontalBar && verticalBar);
        auto *horizontalContent = qobject_cast<QQuickItem *>(viewport->property("contentItem").value<QObject *>());
        QVERIFY(horizontalContent);
        QTRY_COMPARE(points->property("count").toInt(), rowCount);
        QTRY_VERIFY(viewport->width() > 0 && viewport->height() > 0 && points->height() > 0);
        const auto sceneBounds = [](QQuickItem *item) {
            return QRectF(item->mapToScene(QPointF()), QSizeF(item->width(), item->height()));
        };
        const auto barFitsViewport = [&](QQuickItem *bar) {
            return sceneBounds(viewport).adjusted(-1, -1, 1, 1).contains(sceneBounds(bar));
        };
        const auto thumbReady = [](QQuickItem *bar) {
            auto *thumb = qobject_cast<QQuickItem *>(bar->property("contentItem").value<QObject *>());
            return thumb && thumb->width() > 0 && thumb->height() > 0;
        };
        const auto dragThumb = [&](QQuickItem *bar, bool horizontal) {
            auto *thumb = qobject_cast<QQuickItem *>(bar->property("contentItem").value<QObject *>());
            const QPoint start = thumb->mapToScene(QPointF(thumb->width() / 2, thumb->height() / 2)).toPoint();
            const int distance = int((horizontal ? bar->width() : bar->height()) * 0.2);
            const QPoint end = start + (horizontal ? QPoint(distance, 0) : QPoint(0, distance));
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
            QTest::qWait(30);
            const bool pressed = bar->property("pressed").toBool();
            QTest::mouseMove(window, start + (end - start) / 2, 30);
            QTest::mouseMove(window, end, 30);
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
            return pressed;
        };
        const bool horizontalOverflow = columnCount == 10;
        const bool verticalOverflow = rowCount > 2;
        if (verticalOverflow) {
            QTRY_VERIFY(verticalBar->isVisible() && verticalBar->isEnabled());
            QTRY_VERIFY(verticalBar->property("size").toReal() < 1);
            QTRY_VERIFY2(barFitsViewport(verticalBar), "The vertical scrollbar must be inside the visible table viewport before horizontal scrolling");
            QTRY_VERIFY(thumbReady(verticalBar));
            const qreal before = points->property("contentY").toReal();
            QVERIFY2(dragThumb(verticalBar, false), "The initial vertical scrollbar thumb must receive mouse presses");
            QTRY_VERIFY(points->property("contentY").toReal() > before + 20);
        } else {
            QTRY_VERIFY(points->property("contentHeight").toReal() <= points->height());
            QTRY_VERIFY(!verticalBar->isVisible());
        }
        if (horizontalOverflow) {
            QTRY_VERIFY(horizontalContent->property("contentWidth").toReal() > horizontalContent->width());
            QTRY_VERIFY(horizontalBar->isVisible() && horizontalBar->isEnabled());
            QTRY_VERIFY(horizontalBar->property("size").toReal() < 1);
            QTRY_VERIFY2(barFitsViewport(horizontalBar), "The horizontal scrollbar must be inside the visible table viewport");
            QTRY_VERIFY(thumbReady(horizontalBar));
            const QRectF verticalBefore = sceneBounds(verticalBar);
            const qreal before = horizontalContent->property("contentX").toReal();
            QVERIFY2(dragThumb(horizontalBar, true), "The horizontal scrollbar thumb must receive mouse presses");
            QTRY_VERIFY(horizontalContent->property("contentX").toReal() > before + 20);
            if (verticalOverflow) {
                QTRY_VERIFY(barFitsViewport(verticalBar));
                QTRY_VERIFY(qAbs(sceneBounds(verticalBar).x() - verticalBefore.x()) < 1);
                QTRY_VERIFY(qAbs(sceneBounds(verticalBar).y() - verticalBefore.y()) < 1);
                const qreal beforeVertical = points->property("contentY").toReal();
                QVERIFY2(dragThumb(verticalBar, false), "The vertical scrollbar must remain draggable after horizontal scrolling");
                QTRY_VERIFY(points->property("contentY").toReal() > beforeVertical + 20);
            }
        } else {
            QTRY_VERIFY(horizontalContent->property("contentWidth").toReal() <= horizontalContent->width() + 1);
            QTRY_VERIFY(horizontalBar->property("size").toReal() >= 1);
        }
        if (verticalOverflow) {
            auto *search = dialog->findChild<QObject *>("le_file_content_search"); QVERIFY(search);
            QVERIFY(search->setProperty("text", "unique-point"));
            QTRY_COMPARE(points->property("count").toInt(), 1);
            QTRY_VERIFY(points->property("contentHeight").toReal() <= points->height());
            QTRY_VERIFY(!verticalBar->isVisible());
            QVERIFY(search->setProperty("text", "no-matching-point"));
            QTRY_COMPARE(points->property("count").toInt(), 0);
            QTRY_VERIFY(!verticalBar->isVisible());
            QVERIFY(search->setProperty("text", ""));
            QTRY_COMPARE(points->property("count").toInt(), rowCount);
            QTRY_VERIFY(verticalBar->isVisible());
            QTRY_VERIFY(barFitsViewport(verticalBar));
        }
        QCOMPARE(warnings.size(), 0);
    }
    void qmlMinimumSizeKeepsTableUsable_data()
    {
        QTest::addColumn<int>("fileType");
        QTest::newRow("rcd-long-details") << 2;
        QTest::newRow("scd-metadata-long-details") << 1;
    }
    void qmlMinimumSizeKeepsTableUsable()
    {
        QFETCH(int, fileType);
        ProjectFixture fixture; QVERIFY(fixture.init());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        const auto snapshot = reviewSnapshot(fileType);
        FileContentState state(&imports, [snapshot](const QString &, int) { return snapshot; },
            [](const TableReport &, const QString &) { return QString(); });
        DialogHost host(state); QVERIFY2(host.root, qPrintable(host.component.errorString()));
        auto *window = host.window(); QVERIFY(window);
        auto *owner = host.ownerWindow(); QVERIFY(owner);
        owner->setMinimumSize(QSize(640, 480));
        owner->resize(820, 600);
        const QSize ownerSize = owner->size();
        window->resize(1112, 792);
        QTRY_VERIFY(host.dialog());
        auto *dialog = host.dialog();
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant,
            QVariant(QVariantMap{{"fileType", fileType}, {"title", fileType == 1 ? "SCD" : "RCD"}}))));
        QTRY_VERIFY(!state.loading());
        QCOMPARE(window->minimumWidth(), 1112);
        QCOMPARE(window->minimumHeight(), 792);
        QCOMPARE(owner->size(), ownerSize);
        QCOMPARE(owner->minimumSize(), QSize(640, 480));
        auto *points = findVisualItem(window->contentItem(), "lsv_file_content_points"); QVERIFY(points);
        QTRY_COMPARE(points->property("count").toInt(), snapshot.rows.size());
        QTRY_VERIFY2(points->height() >= 120, "The minimum window size must retain several usable table rows");
        QVERIFY(QMetaObject::invokeMethod(dialog, "selectPoint", Q_ARG(QVariant, QVariant(0))));
        QTRY_COMPARE(dialog->property("selectedRow").toInt(), 0);
        QTRY_VERIFY(dialog->property("detailExpanded").toBool());
        auto *details = dialog->findChild<QObject *>("txb_file_content_detail"); QVERIFY(details);
        QTRY_VERIFY(details->property("text").toString().contains("参与量24"));
        QTRY_VERIFY2(points->height() >= 120, "Long details and IED metadata must not collapse the table");
        auto *informationToggle = findVisualItem(window->contentItem(), "btn_file_content_information"); QVERIFY(informationToggle);
        clickItem(window, informationToggle);
        auto *information = findVisualItem(window->contentItem(), "grp_file_content_information"); QVERIFY(information);
        auto *table = findVisualItem(window->contentItem(), "grp_file_content_table"); QVERIFY(table);
        auto *detailPanel = findVisualItem(window->contentItem(), "grp_file_content_detail"); QVERIFY(detailPanel);
        auto *detailBar = findVisualItem(window->contentItem(), "scb_file_content_detail_vertical"); QVERIFY(detailBar);
        auto *exportButton = findVisualItem(window->contentItem(), "btn_file_content_export"); QVERIFY(exportButton);
        auto *footer = exportButton->parentItem(); QVERIFY(footer);
        QTRY_VERIFY(information->isVisible() && detailPanel->isVisible());
        QTRY_VERIFY2(points->height() >= 120, "Expanded file information and details must preserve several table rows");
        QVERIFY2(sceneBounds(information).bottom() <= sceneBounds(table).top() + 1,
            "Expanded file information must not overlap the table");
        QVERIFY2(sceneBounds(table).bottom() <= sceneBounds(detailPanel).top() + 1,
            "Expanded details must follow the table");
        QVERIFY2(sceneBounds(detailPanel).bottom() <= sceneBounds(footer).top() + 1,
            "Expanded details must stay above the footer");
        QTRY_VERIFY(detailBar->isVisible());
        QVERIFY2(qAbs(sceneBounds(detailBar).right() - sceneBounds(detailPanel).right()) <= 1,
            "The detail scrollbar must stay on the right edge of its panel");
        QVERIFY(state.canExport());
        state.exportReport(QUrl::fromLocalFile(fixture.directory.filePath("layout-check.xlsx")));
        QTRY_VERIFY(state.exportMessage().contains("已导出"));
        QTRY_COMPARE(dialog->property("selectedRow").toInt(), 0);
        QTRY_VERIFY2(points->height() >= 120, "Export status must not collapse the table at minimum size");
        QVERIFY2(sceneBounds(detailPanel).bottom() <= sceneBounds(footer).top() + 1,
            "Export status must not move details behind the footer");
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(owner->minimumSize(), QSize(640, 480));
    }
    void qmlEmptyStateAndClearFilters_data()
    {
        QTest::addColumn<bool>("emptyFile");
        QTest::newRow("wide-file-without-points") << true;
        QTest::newRow("wide-filter-without-matches") << false;
    }
    void qmlEmptyStateAndClearFilters()
    {
        QFETCH(bool, emptyFile);
        ProjectFixture fixture; QVERIFY(fixture.init());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        const auto snapshot = reviewSnapshot(2, emptyFile ? 0 : 96);
        FileContentState state(&imports, [snapshot](const QString &, int) { return snapshot; });
        DialogHost host(state); QVERIFY2(host.root, qPrintable(host.component.errorString()));
        auto *window = host.window(); QVERIFY(window); window->resize(820, 600);
        QTRY_VERIFY(host.dialog()); auto *dialog = host.dialog();
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant,
            QVariant(QVariantMap{{"fileType", 2}, {"title", "RCD"}}))));
        QTRY_VERIFY(!state.loading());
        auto *search = dialog->findChild<QObject *>("le_file_content_search"); QVERIFY(search);
        auto *type = dialog->findChild<QObject *>("cmb_file_content_type"); QVERIFY(type);
        auto *points = findVisualItem(window->contentItem(), "lsv_file_content_points"); QVERIFY(points);
        if (!emptyFile) {
            QVERIFY(type->setProperty("currentIndex", 1));
            QVERIFY(search->setProperty("text", "missing-point"));
        }
        QTRY_COMPARE(points->property("count").toInt(), 0);
        auto *viewport = findVisualItem(window->contentItem(), "grp_file_content_table"); QVERIFY(viewport);
        auto *empty = findVisualItem(window->contentItem(), "lbl_file_content_empty"); QVERIFY(empty);
        QTRY_VERIFY(empty->isVisible() && !empty->property("text").toString().isEmpty());
        QTRY_VERIFY2(sceneBounds(viewport).contains(sceneBounds(empty)), "The empty-state explanation must be inside the visible viewport of a wide table");
        auto *exportButton = dialog->findChild<QObject *>("btn_file_content_export"); QVERIFY(exportButton);
        QVERIFY(!exportButton->property("enabled").toBool());
        QVERIFY(!state.property("exportUnavailableReason").toString().isEmpty());
        QVERIFY(!exportButton->property("toolTipText").toString().isEmpty());
        if (!emptyFile) {
            auto *clear = findVisualItem(window->contentItem(), "btn_file_content_empty_clear"); QVERIFY(clear);
            QTRY_VERIFY(clear->isVisible() && clear->isEnabled());
            QVERIFY(sceneBounds(viewport).contains(sceneBounds(clear)));
            clickItem(window, clear);
            QTRY_COMPARE(points->property("count").toInt(), snapshot.rows.size());
            QCOMPARE(search->property("text").toString(), QString());
            QCOMPARE(type->property("currentIndex").toInt(), 0);
            QTRY_VERIFY(!empty->isVisible());
            QVERIFY(exportButton->property("enabled").toBool());
            QVERIFY(type->setProperty("currentIndex", 2));
            QTRY_COMPARE(points->property("count").toInt(), snapshot.rows.size() / 2);
            auto *clearAll = findVisualItem(window->contentItem(), "btn_file_content_clear_filters"); QVERIFY(clearAll);
            clickItem(window, clearAll);
            QTRY_COMPARE(points->property("count").toInt(), snapshot.rows.size());
        }
    }
    void qmlColumnsResizeHideAndCopyWholeRow()
    {
        ProjectFixture fixture; QVERIFY(fixture.init());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        const auto snapshot = reviewSnapshot(2);
        FileContentState state(&imports, [snapshot](const QString &, int) { return snapshot; });
        DialogHost host(state); QVERIFY2(host.root, qPrintable(host.component.errorString()));
        auto *window = host.window(); QVERIFY(window);
        QTRY_VERIFY(host.dialog()); auto *dialog = host.dialog();
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant,
            QVariant(QVariantMap{{"fileType", 2}, {"title", "RCD"}}))));
        QTRY_VERIFY(!state.loading());
        auto *handle = findVisualItem(window->contentItem(), "drag_file_content_column_0"); QVERIFY(handle);
        auto *header = handle->parentItem(); QVERIFY(header);
        const qreal initialWidth = header->width();
        const QPoint start = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(window, start + QPoint(60, 0), 30);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(60, 0));
        QTRY_VERIFY(header->width() > initialWidth + 30);
        auto *columnsButton = findVisualItem(window->contentItem(), "btn_file_content_columns"); QVERIFY(columnsButton);
        clickItem(window, columnsButton);
        auto *column = dialog->findChild<QObject *>("menu_file_content_column_1"); QVERIFY(column);
        QVERIFY(column->property("checked").toBool());
        auto *columnItem = qobject_cast<QQuickItem *>(column); QVERIFY(columnItem);
        QTRY_VERIFY(columnItem->isVisible() && columnItem->width() > 0 && columnItem->height() > 0);
        clickItem(window, columnItem);
        QTRY_VERIFY(!column->property("checked").toBool());
        auto *resetWidths = dialog->findChild<QObject *>("menu_file_content_columns_reset"); QVERIFY(resetWidths);
        QVERIFY(QMetaObject::invokeMethod(resetWidths, "triggered"));
        QTRY_VERIFY(!column->property("checked").toBool());
        QTRY_COMPARE(header->width(), initialWidth);
        // Copying a visible cell must still preserve every original data column.
        auto *points = findVisualItem(window->contentItem(), "lsv_file_content_points"); QVERIFY(points);
        QTRY_VERIFY(itemAtIndex(points, 0));
        auto *first = itemAtIndex(points, 0);
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
            first->mapToScene(QPointF(20, first->height() / 2)).toPoint());
        auto *copyMenu = dialog->findChild<QObject *>("menu_table_copy"); QVERIFY(copyMenu);
        QTRY_VERIFY(copyMenu->property("visible").toBool());
        auto *copyRow = copyMenu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copyRow);
        QVERIFY(QMetaObject::invokeMethod(copyRow, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), snapshot.rows.first().cells.join('\t'));
        QVERIFY(QMetaObject::invokeMethod(copyMenu, "close"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "toggleColumn", Q_ARG(QVariant, QVariant(1))));
        QTRY_VERIFY(column->property("checked").toBool());
        for (int index = 1; index < snapshot.headers.size(); ++index)
            QVERIFY(QMetaObject::invokeMethod(dialog, "toggleColumn", Q_ARG(QVariant, QVariant(index))));
        auto *lastVisible = dialog->findChild<QObject *>("menu_file_content_column_0"); QVERIFY(lastVisible);
        QTRY_VERIFY(lastVisible->property("checked").toBool() && !lastVisible->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "toggleColumn", Q_ARG(QVariant, QVariant(0))));
        QVERIFY(lastVisible->property("checked").toBool());
        QTRY_VERIFY(header->width() > 0);
        QVERIFY(QMetaObject::invokeMethod(dialog, "resizeColumn", Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(1))));
        QTRY_VERIFY(header->width() >= 64);
    }
    void qmlKeyboardSelectionAndExportPreserveDetails()
    {
        ProjectFixture fixture; QVERIFY(fixture.init());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        const auto snapshot = reviewSnapshot(2, 8);
        QSemaphore started, proceed;
        TableReport frozen;
        FileContentState state(&imports, [snapshot](const QString &, int) { return snapshot; },
            [&](const TableReport &report, const QString &) {
                frozen = report; started.release(); proceed.acquire(); return QString();
            });
        const auto unblock = qScopeGuard([&] { proceed.release(); });
        DialogHost host(state); QVERIFY2(host.root, qPrintable(host.component.errorString()));
        auto *window = host.window(); QVERIFY(window);
        QTRY_VERIFY(host.dialog()); auto *dialog = host.dialog();
        QVERIFY(QMetaObject::invokeMethod(dialog, "showFile", Q_ARG(QVariant,
            QVariant(QVariantMap{{"fileType", 2}, {"title", "RCD"}}))));
        QTRY_VERIFY(!state.loading());
        auto *search = findVisualItem(window->contentItem(), "le_file_content_search"); QVERIFY(search);
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(search->hasActiveFocus());
        auto *type = dialog->findChild<QObject *>("cmb_file_content_type"); QVERIFY(type);
        QVERIFY(type->setProperty("currentIndex", 1));
        auto *points = findVisualItem(window->contentItem(), "lsv_file_content_points"); QVERIFY(points);
        QTRY_COMPARE(points->property("count").toInt(), 4);
        QTRY_VERIFY(itemAtIndex(points, 0));
        auto *first = itemAtIndex(points, 0);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            first->mapToScene(QPointF(20, first->height() / 2)).toPoint());
        QTRY_COMPARE(dialog->property("selectedRow").toInt(), 0);
        QTRY_VERIFY(dialog->property("detailExpanded").toBool());
        auto *title = dialog->findChild<QObject *>("lbl_file_content_detail_title"); QVERIFY(title);
        QVERIFY(title->property("text").toString().contains(snapshot.rows.first().cells.first()));
        auto *details = dialog->findChild<QObject *>("txb_file_content_detail"); QVERIFY(details);
        QTRY_VERIFY(details->property("text").toString().contains(snapshot.rows.first().reference));
        auto *detailPanel = findVisualItem(window->contentItem(), "grp_file_content_detail"); QVERIFY(detailPanel);
        auto *splitHandle = findVisualItem(window->contentItem(), "sp_file_content_handle"); QVERIFY(splitHandle);
        QTRY_VERIFY(detailPanel->width() > 1000 && detailPanel->height() >= 110 && detailPanel->height() <= 360);
        QTRY_VERIFY(qAbs(sceneBounds(detailPanel).top() - sceneBounds(splitHandle).bottom()) <= 1);
        const qreal initialDetailHeight = detailPanel->height();
        const QPoint handleCenter = splitHandle->mapToScene(QPointF(splitHandle->width() / 2, splitHandle->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, handleCenter);
        QTest::qWait(30);
        QTest::mouseMove(window, handleCenter - QPoint(0, 30), 30);
        QTest::mouseMove(window, handleCenter - QPoint(0, 60), 30);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, handleCenter - QPoint(0, 60));
        QTRY_VERIFY2(detailPanel->height() > initialDetailHeight + 20, "Dragging the divider must enlarge the detail panel");
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(dialog->property("selectedRow").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Up);
        QTRY_COMPARE(dialog->property("selectedRow").toInt(), 0);
        auto *detailToggle = findVisualItem(window->contentItem(), "btn_file_content_detail_toggle"); QVERIFY(detailToggle);
        clickItem(window, detailToggle);
        QTRY_VERIFY(!dialog->property("detailExpanded").toBool());
        points->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(dialog->property("detailExpanded").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(dialog->property("detailExpanded").toBool());
        const QString beforeDetails = details->property("text").toString();
        const QString beforeTitle = title->property("text").toString();
        auto *model = qobject_cast<FileContentModel *>(state.model()); QVERIFY(model);
        QSignalSpy resets(model, &QAbstractItemModel::modelReset);
        auto *exportButton = dialog->findChild<QObject *>("btn_file_content_export"); QVERIFY(exportButton);
        QVERIFY(exportButton->property("text").toString().contains("4"));
        state.exportReport(QUrl::fromLocalFile(fixture.directory.filePath("selected.xlsx")));
        QVERIFY(state.exporting());
        QVERIFY(started.tryAcquire(1, 2000));
        QCOMPARE(dialog->property("selectedRow").toInt(), 0);
        QCOMPARE(details->property("text").toString(), beforeDetails);
        QCOMPARE(title->property("text").toString(), beforeTitle);
        QCOMPARE(resets.size(), 0);
        QVERIFY(!exportButton->property("enabled").toBool());
        auto *titleClose = findVisualItem(window->contentItem(), "btn_window_close"); QVERIFY(titleClose);
        QVERIFY(!titleClose->isEnabled());
        clickItem(window, titleClose);
        QVERIFY(dialog->property("visible").toBool());
        QVERIFY(!window->close());
        QVERIFY(window->isVisible());
        QVERIFY(!state.property("exportUnavailableReason").toString().isEmpty());
        proceed.release();
        QTRY_VERIFY(!state.exporting());
        QCOMPARE(frozen.rows.size(), 4);
        QCOMPARE(dialog->property("selectedRow").toInt(), 0);
        QCOMPARE(details->property("text").toString(), beforeDetails);
        QCOMPARE(title->property("text").toString(), beforeTitle);
        QCOMPARE(resets.size(), 0);
        QVERIFY(dialog->property("detailExpanded").toBool());
        QVERIFY(exportButton->property("enabled").toBool());
        QVERIFY(titleClose->isEnabled());
        QVERIFY(state.property("exportUnavailableReason").toString().isEmpty());
    }
};

QTEST_MAIN(QmlFileContentTest)
#include "qmlfilecontenttest.moc"
