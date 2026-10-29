#include <QStandardPaths>
#include "projectdata/import/engineeringimporttask.h"
#include "ui/qml/states/importpagestate.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/configuration/pointtableimportconfigstore.h"

#include <QFile>
#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QUuid>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include "ui/qml/states/workflowstate.h"
#include <QtTest>
#include <xlsxdocument.h>
#include <limits>

#include "qmlimportfixture.h"

class QmlEngineeringImportTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle(QStringLiteral("Basic")); }
    void generatedMasterImportsCommittedRcd()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        auto rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY2(rcd.isValid(), qPrintable(rcd.error));
        QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {1, 2, 0, 0}).committed);
        auto generated = EngineeringImportTask::prepareGeneratedMaster(fixture.directory.path());
        QVERIFY2(generated.isValid(), qPrintable(generated.error));
        QVERIFY(generated.generatedFromRcd);
        QCOMPARE(generated.offsets, QVector<int>({0, 0, 0}));
        QCOMPARE(generated.parsedCount, 3);
        const auto result = EngineeringImportTask::commit(generated.prepared, {}, {0, 0, 0});
        QVERIFY2(result.committed, qPrintable(result.error));
        QCOMPARE(fixture.scalar("SELECT count(*) FROM master_point").toInt(), 3);
        QCOMPARE(fixture.scalar("SELECT ioa FROM master_point WHERE point_type=2").toInt(), 0x4000 + 22);
        QCOMPARE(fixture.scalar("SELECT count(*) FROM master_point WHERE point_type IN (3,4)").toInt(), 0);
        QVERIFY(fixture.scalar("SELECT file_name FROM project_file WHERE file_type=4 AND is_current=1").toString().startsWith("RCD生成主站点表-"));
        ImportPageState state;
        state.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(!state.busy());
        QVariantMap master;
        for (const auto &value : state.files()) if (value.toMap().value("fileType").toInt() == 4) master = value.toMap();
        QVERIFY(master.value("generatedMaster").toBool());
        QVERIFY(!master.value("generatedMasterStale").toBool());
        rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY(rcd.isValid()); QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {0, 0, 0, 0}).committed);
        state.refresh(); QTRY_VERIFY(!state.busy());
        for (const auto &value : state.files()) if (value.toMap().value("fileType").toInt() == 4) master = value.toMap();
        QVERIFY(master.value("generatedMasterStale").toBool());
        const auto duplicate = EngineeringImportTask::prepareGeneratedMaster(fixture.directory.path());
        QVERIFY(!duplicate.isValid());
    }
    void generatedMasterStateFlow()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        auto rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY(rcd.isValid()); QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {0, 0, 0, 0}).committed);
        ImportPageState state;
        state.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(!state.busy());
        state.prepareGeneratedMaster(); QTRY_VERIFY(state.awaitingConfirmation());
        QVERIFY(state.generatedMasterPreview());
        state.confirmImport({}, {0, 0, 0}); QTRY_VERIFY(!state.busy());
        QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));
        QCOMPARE(fixture.scalar("SELECT count(*) FROM master_point").toInt(), 3);
    }
    void generatedMasterHoverAction()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        const auto rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY(rcd.isValid()); QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {0, 0, 0, 0}).committed);
        WorkflowState workflow; ImportPageState state; QQmlApplicationEngine engine;
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&state)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        window->resize(1920, 1000); window->show();
        state.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(!state.busy());
        const auto findItem = [](auto &&self, QQuickItem *parent, const QString &name) -> QQuickItem * {
            if (parent->objectName() == name) return parent;
            for (auto *child : parent->childItems()) if (auto *found = self(self, child, name)) return found;
            return nullptr;
        };
        auto *importButton = findItem(findItem, window->contentItem(), "btn_import_file_4"); QVERIFY(importButton);
        QTest::mouseMove(window, importButton->mapToScene(QPointF(importButton->width() / 2, importButton->height() / 2)).toPoint());
        QQuickItem *generate = nullptr;
        QTRY_VERIFY((generate = findItem(findItem, window->contentItem(), "btn_generate_master_from_rcd")) && generate->isVisible());
        QTest::mouseMove(window, generate->mapToScene(QPointF(generate->width() / 2, generate->height() / 2)).toPoint());
        QTest::qWait(500); QVERIFY(generate->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, generate->mapToScene(QPointF(generate->width() / 2, generate->height() / 2)).toPoint());
        QTRY_VERIFY(state.awaitingConfirmation()); QVERIFY(state.generatedMasterPreview());
        state.cancelImport();
    }
    void generatedMasterRejectsInvalidRcd()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        QVERIFY(!EngineeringImportTask::prepareGeneratedMaster(fixture.directory.path()).isValid());
        auto rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY(rcd.isValid()); QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {0, 0, 0, 0}).committed);
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE rcd_point SET point_no=0 WHERE point_type=1"));
        const auto invalid = EngineeringImportTask::prepareGeneratedMaster(fixture.directory.path());
        QVERIFY(!invalid.isValid());
        QCOMPARE(fixture.scalar("SELECT count(*) FROM master_point").toInt(), 0);
    }
    void modeSpecificFileRequirements_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QList<int>>("order");
        QTest::addColumn<QList<int>>("requiredTypes");
        QTest::newRow("station") << QString("station_remote_check") << QList<int>{1, 2, 4, 3} << QList<int>{1, 2};
        QTest::newRow("master-simulation") << QString("master_station_simulation") << QList<int>{4, 2, 1, 3} << QList<int>{4};
        QTest::newRow("master-point-match") << QString("master_station_point_match") << QList<int>{1, 2, 4, 3} << QList<int>{1, 2, 4};
        QTest::newRow("sequence") << QString("sequence_forwarding") << QList<int>{1, 2, 4, 3} << QList<int>{1, 2, 4};
        QTest::newRow("unknown-policy-fallback") << QString("unknown_mode") << QList<int>{1, 2, 4, 3} << QList<int>{1, 2};
    }
    void modeSpecificFileRequirements()
    {
        QFETCH(QString, mode); QFETCH(QList<int>, order); QFETCH(QList<int>, requiredTypes);
        ProjectFixture fixture; QVERIFY(fixture.init());
        QSqlQuery query(fixture.db);
        query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState state;
        state.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(!state.busy());
        QVERIFY(state.hasProject());
        QList<int> actualOrder, actualRequired;
        QStringList missingNames;
        for (const auto &value : state.files()) {
            const auto file = value.toMap();
            const int type = file.value("fileType").toInt();
            actualOrder.append(type);
            if (file.value("required").toBool()) {
                actualRequired.append(type);
                missingNames.append(file.value("title").toString());
            }
            QVERIFY(!file.value("loaded").toBool());
            QVERIFY(!file.value("purpose").toString().isEmpty());
            QVERIFY(!file.value("help").toString().isEmpty());
            if (type == 2 || type == 4)
                QCOMPARE(file.value("importHint").toString().contains("请先导入 SCD"), mode != "master_station_simulation");
            if (type == 3) QVERIFY(file.value("importHint").toString().contains("请先导入 SCD"));
        }
        QCOMPARE(actualOrder, order);
        QCOMPARE(actualRequired, requiredTypes);
        QCOMPARE(state.importGuidance(), QString("还需导入：%1；完成后进行静态校验。").arg(missingNames.join("、")));
    }
    void fileGuidanceTracksCommittedImports()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        ImportPageState state;
        QCOMPARE(state.importGuidance(), QString("请先打开工程。"));
        state.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.importGuidance(), QString("还需导入：RCD；完成后进行静态校验。"));
        auto preview = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY2(preview.isValid(), qPrintable(preview.error));
        const auto result = EngineeringImportTask::commit(preview.prepared, {}, {0, 0, 0, 0});
        QVERIFY2(result.committed, qPrintable(result.error));
        state.refresh(); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.importGuidance(), QString("必需资料已导入，可开始静态校验。"));
        for (const auto &value : state.files()) {
            const auto file = value.toMap();
            if (file.value("required").toBool()) QVERIFY(file.value("loaded").toBool());
            else QVERIFY(!file.value("loaded").toBool());
        }
        state.closeProject();
        QCOMPARE(state.importGuidance(), QString("请先打开工程。"));
    }
    void masterSimulationGuidanceNeedsOnlyMasterTable()
    {
        ProjectFixture fixture; QVERIFY(fixture.init());
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState state;
        state.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(!state.busy());
        const QString missingMaster = "还需导入：主站点表；完成后进行静态校验。";
        QCOMPARE(state.importGuidance(), missingMaster);
        const auto rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY2(rcd.isValid(), qPrintable(rcd.error));
        QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {0, 0, 0, 0}).committed);
        state.refresh(); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.importGuidance(), missingMaster);
        const auto master = EngineeringImportTask::prepare(fixture.directory.path(), fixture.master(), 4);
        QVERIFY2(master.isValid(), qPrintable(master.error));
        QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {0, 0, 0}).committed);
        state.refresh(); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.importGuidance(), QString("必需资料已导入，可开始静态校验。"));
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM project_file WHERE file_type IN (1,3)").toInt(), 0);
    }
    void qmlFileCardsFollowMode_data() { modeSpecificFileRequirements_data(); }
    void qmlFileCardsFollowMode()
    {
        QFETCH(QString, mode); QFETCH(QList<int>, order); QFETCH(QList<int>, requiredTypes);
        ProjectFixture fixture; QVERIFY(fixture.init());
        QSqlQuery query(fixture.db);
        query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        WorkflowState workflow;
        ImportPageState state;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&state)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        window->resize(1920, 1000);
        state.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(!state.busy());
        const auto findItem = [](auto &&self, QQuickItem *parent, const QString &name) -> QQuickItem * {
            if (parent->objectName() == name) return parent;
            for (auto *child : parent->childItems()) if (auto *found = self(self, child, name)) return found;
            return nullptr;
        };
        const QStringList icons{"document.svg", "documentrcd.svg", "locationgold.svg", "documentcime.svg"};
        qreal previousY = -1;
        for (const int type : order) {
            const int visualIndex = type == 4 ? 2 : type == 3 ? 3 : type - 1;
            auto *card = findItem(findItem, window->contentItem(), QString("card_import_file_%1").arg(visualIndex));
            QVERIFY(card);
            QTRY_VERIFY(card->mapToScene(QPointF()).y() > previousY);
            previousY = card->mapToScene(QPointF()).y();
            auto *requirement = findItem(findItem, card, QString("lbl_import_requirement_%1").arg(type));
            QVERIFY(requirement);
            QCOMPARE(requirement->property("text").toString(), requiredTypes.contains(type) ? QString("必需") : QString("可选"));
            auto *purpose = findItem(findItem, card, QString("lbl_import_purpose_%1").arg(type)); QVERIFY(purpose);
            QVERIFY(!purpose->property("text").toString().isEmpty());
            auto *image = findItem(findItem, card, QString("img_import_file_%1").arg(type)); QVERIFY(image);
            QCOMPARE(image->property("source").toUrl(), QUrl("qrc:/qml/assets/" + icons.at(visualIndex)));
            auto *importButton = findItem(findItem, card, QString("btn_import_file_%1").arg(type)); QVERIFY(importButton);
            QVERIFY(importButton->property("toolTipText").toString().contains(state.importGuidance()));
            QVERIFY(findItem(findItem, card, QString("btn_file_details_%1").arg(visualIndex)));
            auto *help = findItem(findItem, card, QString("btn_import_help_%1").arg(type)); QVERIFY(help);
            QVERIFY(QMetaObject::invokeMethod(help, "clicked"));
            auto *dialog = window->findChild<QObject *>("dlg_import_file_help"); QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("visible").toBool());
            QVERIFY(dialog->property("message").toString().contains(purpose->property("text").toString()));
            QVERIFY(dialog->property("message").toString().contains(type == 4 ? "XLS / XLSX" : type == 3 ? "CIME 导入" : type == 2 ? "RCD 描述" : "SCD 描述"));
            QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        }
        QVERIFY(!findItem(findItem, window->contentItem(), QString("lbl_import_status")));
        auto *statusBar = findItem(findItem, window->contentItem(), QString("bar_workflow_status")); QVERIFY(statusBar);
        auto *status = findItem(findItem, statusBar, QString("lbl_workflow_task_status")); QVERIFY(status);
        QTRY_COMPARE(status->property("text").toString(), state.status().isEmpty() ? state.importGuidance() : state.status());
        const auto capture = qEnvironmentVariable("PMG_QML_FILE_GUIDANCE_CAPTURE");
        if (!capture.isEmpty() && mode == "master_station_simulation") {
            for (const auto &size : {QSize(1440, 900), QSize(820, 600)}) {
                window->resize(size); QTest::qWait(100);
                QVERIFY(window->grabWindow().save(capture + QString(".%1.png").arg(size.width())));
            }
        }
        QCoreApplication::processEvents();
        QCOMPARE(warnings.size(), 0);
    }
    void selectedScdAndStableSnapshot()
    {
        ProjectFixture fixture; QVERIFY(fixture.init());
        const QString file = fixture.scd();
        auto preview = EngineeringImportTask::prepare(fixture.directory.path(), file, 1);
        QVERIFY2(preview.isValid(), qPrintable(preview.error));
        QCOMPARE(preview.ieds.size(), 2);
        QCOMPARE(preview.ieds.first().pointCount, 1);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM project_file").toInt(), 0);
        QVERIFY(QFile::remove(file)); // Commit consumes the copied and parsed data, not the original.
        const auto committed = EngineeringImportTask::commit(preview.prepared, {1}, {});
        QVERIFY2(committed.committed, qPrintable(committed.error));
        QCOMPARE(committed.saved, 1);
        QCOMPARE(fixture.scalar("SELECT name FROM ied").toString(), QStringLiteral("IED2"));
        QCOMPARE(fixture.scalar("SELECT scd_version FROM project_file").toString(), QStringLiteral("v7"));
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM scd_point").toInt(), 1);
        const QString saved = fixture.scalar("SELECT file_path FROM project_file").toString();
        QVERIFY(QFile::exists(saved));
        QVERIFY(!EngineeringImportTask::commit(preview.prepared, {0}, {}).committed);
    }
    void offsetsMappingsAndScdReplacement()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        auto rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY2(rcd.isValid(), qPrintable(rcd.error));
        QCOMPARE(rcd.pointTypes.size(), 4);
        QCOMPARE(rcd.pointTypes[0].minimumPointNo, 3);
        QCOMPARE(rcd.pointTypes[0].pointCount, 2);
        auto result = EngineeringImportTask::commit(rcd.prepared, {}, {10, 20, -5, 30});
        QVERIFY2(result.committed, qPrintable(result.error));
        QCOMPARE(fixture.scalar("SELECT MIN(point_no) FROM rcd_point WHERE point_type=1").toInt(), 13);
        QCOMPARE(fixture.scalar("SELECT point_no FROM rcd_point WHERE point_type=4").toInt(), 70);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM point_mapping WHERE scd_point_id > 0").toInt(), 2);
        const auto order = fixture.rows("SELECT name,order_index FROM rcd_point ORDER BY id");
        auto master = EngineeringImportTask::prepare(fixture.directory.path(), fixture.master(), 4);
        QVERIFY2(master.isValid(), qPrintable(master.error));
        QCOMPARE(master.pointTypes.size(), 3);
        QVERIFY(master.recognitionSummary.contains(QStringLiteral("点号列")));
        result = EngineeringImportTask::commit(master.prepared, {}, {12, 39, 24});
        QVERIFY2(result.committed, qPrintable(result.error));
        QCOMPARE(fixture.scalar("SELECT master_point_no FROM master_point WHERE point_type=1").toInt(), 13);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM point_mapping WHERE master_point_id > 0").toInt(), 3);
        auto again = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QCOMPARE(again.offsets, QVector<int>({10, 20, -5, 30}));
        EngineeringImportTask::discard(again.prepared);
        auto masterAgain = EngineeringImportTask::prepare(fixture.directory.path(), fixture.master(), 4);
        QCOMPARE(masterAgain.offsets, QVector<int>({12, 39, 24}));
        EngineeringImportTask::discard(masterAgain.prepared);
        const auto points = fixture.rows("SELECT * FROM master_point ORDER BY id");
        const auto rcdFiles = fixture.rows("SELECT * FROM project_file WHERE file_type=2 ORDER BY id");
        auto scd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.scd(), 1);
        result = EngineeringImportTask::commit(scd.prepared, {0, 1}, {});
        QVERIFY2(result.committed, qPrintable(result.error));
        QCOMPARE(fixture.rows("SELECT name,order_index FROM rcd_point ORDER BY id"), order);
        QCOMPARE(fixture.rows("SELECT * FROM master_point ORDER BY id"), points);
        QCOMPARE(fixture.rows("SELECT * FROM project_file WHERE file_type=2 ORDER BY id"), rcdFiles);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM point_mapping WHERE scd_point_id>0 AND master_point_id>0").toInt(), 1);
    }
    void cancellationAndErrors_data()
    {
        QTest::addColumn<int>("type");
        for (int type : {1, 2, 4}) QTest::newRow(qPrintable(QString::number(type))) << type;
    }
    void cancellationAndErrors()
    {
        QFETCH(int, type);
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        const auto original = fixture.rows("SELECT * FROM project_file ORDER BY id");
        const QString file = fixture.fileFor(type);
        auto preview = EngineeringImportTask::prepare(fixture.directory.path(), file, type);
        QVERIFY2(preview.isValid(), qPrintable(preview.error));
        QVERIFY(!EngineeringImportTask::prepare(fixture.directory.path(), file, type).isValid());
        EngineeringImportTask::discard(preview.prepared);
        EngineeringImportTask::discard(preview.prepared);
        QVERIFY(!EngineeringImportTask::commit(preview.prepared, {0}, {0,0,0,0}).committed);
        QCOMPARE(fixture.rows("SELECT * FROM project_file ORDER BY id"), original);
        const QString category = type == 1 ? "scd" : type == 2 ? "rcd" : "point";
        QCOMPARE(QDir(fixture.directory.filePath("files/" + category)).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), type == 1 ? 1 : 0);
        const QString invalid = fixture.write(type == 4 ? "invalid.xlsx" : "invalid.txt", "invalid content");
        const auto failed = EngineeringImportTask::prepare(fixture.directory.path(), invalid, type);
        QVERIFY(!failed.isValid());
        QVERIFY(!failed.error.isEmpty());
        QCOMPARE(fixture.rows("SELECT * FROM project_file ORDER BY id"), original);
    }
    void rollback_data()
    {
        QTest::addColumn<int>("type"); QTest::addColumn<QString>("target");
        for (int type : {1, 2, 4}) {
            QTest::newRow(qPrintable(QString::number(type) + "-register")) << type << QStringLiteral("project_file");
            QTest::newRow(qPrintable(QString::number(type) + "-mapping")) << type << QStringLiteral("point_mapping");
            QTest::newRow(qPrintable(QString::number(type) + "-points")) << type << (type == 1 ? QStringLiteral("scd_point") : type == 2 ? QStringLiteral("rcd_point") : QStringLiteral("master_point"));
        }
    }
    void rollback()
    {
        QFETCH(int, type); QFETCH(QString, target);
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        auto rcd = EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2);
        QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {0,0,0,0}).committed);
        auto master = EngineeringImportTask::prepare(fixture.directory.path(), fixture.master(), 4);
        QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {2,19,29}).committed);
        const QStringList tables{"ied", "scd_point", "rcd_point", "master_point", "point_mapping", "project_file", "point_table_import_config"};
        QMap<QString, QVariantList> before;
        for (const auto &table : tables) before[table] = fixture.rows("SELECT * FROM " + table + " ORDER BY rowid");
        QSqlQuery query(fixture.db);
        const QString operation = target == "point_mapping" && type == 4 ? "UPDATE" : "INSERT";
        QVERIFY(query.exec("CREATE TRIGGER fail_import BEFORE " + operation + " ON " + target + " BEGIN SELECT RAISE(ABORT,'injected failure'); END"));
        auto preview = EngineeringImportTask::prepare(fixture.directory.path(), fixture.fileFor(type), type);
        QVERIFY2(preview.isValid(), qPrintable(preview.error));
        const auto result = EngineeringImportTask::commit(preview.prepared, {0,1}, type == 2 ? QVector<int>{0,0,0,0} : QVector<int>{2,19,29});
        QVERIFY(!result.committed); QVERIFY(!result.error.isEmpty());
        for (const auto &table : tables) QCOMPARE(fixture.rows("SELECT * FROM " + table + " ORDER BY rowid"), before[table]);
    }
    void overflowAndSelectionValidation()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        for (int type : {1,2,4}) {
            auto preview = EngineeringImportTask::prepare(fixture.directory.path(), fixture.fileFor(type), type);
            QVERIFY(preview.isValid());
            QVector<int> offsets(type == 2 ? 4 : 3, std::numeric_limits<int>::max());
            const auto result = EngineeringImportTask::commit(preview.prepared, {999}, offsets);
            QVERIFY(!result.committed); QVERIFY(!result.error.isEmpty());
            QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM project_file").toInt(), 1);
        }
    }
    void modeSpecificPointImports_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("type"); QTest::addColumn<bool>("allowed");
        for (const QString &mode : {QString("master_station_simulation"), QString("station_remote_check"), QString("master_station_point_match"), QString("sequence_forwarding"), QString("unknown_mode")})
            for (int type : {2, 4}) QTest::newRow(qPrintable(mode + QString::number(type))) << mode << type << (mode == "master_station_simulation");
    }
    void modeSpecificPointImports()
    {
        QFETCH(QString, mode); QFETCH(int, type); QFETCH(bool, allowed);
        ProjectFixture f; QVERIFY(f.init());
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        const QString file = f.fileFor(type);
        auto preview = EngineeringImportTask::prepare(f.directory.path(), file, type);
        QCOMPARE(preview.isValid(), allowed);
        EngineeringImportTask::discard(preview.prepared);
        ImportPageState state;
        state.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!state.busy());
        QCOMPARE(state.canImportPointTable(), allowed); QVERIFY(!state.canImportCime());
        state.prepareImport(type, QUrl::fromLocalFile(file));
        if (!allowed) {
            QVERIFY(!state.busy()); QVERIFY(state.error().contains("SCD")); return;
        }
        QTRY_VERIFY(state.awaitingConfirmation());
        state.confirmImport({}, type == 2 ? QVariantList{10,20,30,40} : QVariantList{10,20,30});
        QTRY_VERIFY(!state.busy()); QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM project_file").toInt(), 1);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM scd_point").toInt(), 0);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_mapping WHERE scd_point_id>0").toInt(), 0);
        const QString table = type == 2 ? "rcd_point" : "master_point";
        const auto before = f.rows("SELECT * FROM " + table + " ORDER BY id");
        const auto files = f.rows("SELECT * FROM project_file ORDER BY id");
        const auto offsets = f.rows("SELECT * FROM point_table_import_config ORDER BY rowid");
        QVERIFY(query.exec("CREATE TRIGGER fail_registration BEFORE INSERT ON project_file BEGIN SELECT RAISE(ABORT,'injected failure'); END"));
        preview = EngineeringImportTask::prepare(f.directory.path(), file, type); QVERIFY(preview.isValid());
        const auto failed = EngineeringImportTask::commit(preview.prepared, {}, type == 2 ? QVector<int>{1,2,3,4} : QVector<int>{1,2,3});
        QVERIFY(!failed.committed); QVERIFY(!failed.error.isEmpty());
        QCOMPARE(f.rows("SELECT * FROM " + table + " ORDER BY id"), before);
        QCOMPARE(f.rows("SELECT * FROM project_file ORDER BY id"), files);
        QCOMPARE(f.rows("SELECT * FROM point_table_import_config ORDER BY rowid"), offsets);
    }
    void prerequisitesAndUnfinishedPreviewCleanup()
    {
        ProjectFixture fixture; QVERIFY(fixture.init());
        QVERIFY(!EngineeringImportTask::prepare(fixture.directory.path(), fixture.rcd(), 2).isValid());
        QVERIFY(!EngineeringImportTask::prepare(fixture.directory.path(), fixture.master(), 4).isValid());
        QVERIFY(!EngineeringImportTask::prepare(fixture.directory.path(), fixture.scd(), 99).isValid());
        QVERIFY(!EngineeringImportTask::prepare(fixture.directory.path(), fixture.source.filePath("absent.scd"), 1).isValid());
        const QString empty = fixture.write("empty.scd", "<SCL xmlns=\"http://www.iec.ch/61850/2003/SCL\"/>");
        QVERIFY(!EngineeringImportTask::prepare(fixture.directory.path(), empty, 1).isValid());
        const auto connections = QSqlDatabase::connectionNames();
        {
            ImportPageState state;
            state.openProject(QUrl::fromLocalFile(fixture.directory.path()));
            QTRY_VERIFY(!state.busy());
            state.prepareImport(1, QUrl::fromLocalFile(fixture.scd()));
            QVERIFY(state.busy());
        }
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM project_file").toInt(), 0);
        QCOMPARE(QDir(fixture.directory.filePath("files/scd")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 0);
        const auto retry = EngineeringImportTask::prepare(fixture.directory.path(), fixture.scd(), 1);
        QVERIFY2(retry.isValid(), qPrintable(retry.error));
        EngineeringImportTask::discard(retry.prepared);
    }
    void replacementPreviewShowsCurrentAndIncomingCounts()
    {
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        ImportPageState state;
        state.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!state.busy());
        state.prepareImport(1, QUrl::fromLocalFile(fixture.scd()));
        QTRY_VERIFY(state.awaitingConfirmation());
        const auto impact = state.importImpact();
        QVERIFY(impact.value("replacing").toBool());
        QCOMPARE(impact.value("previousFileName").toString(), QString("station.scd"));
        QCOMPARE(impact.value("sourceFileName").toString(), QString("station.scd"));
        QCOMPARE(impact.value("previousCount").toLongLong(), qint64(2));
        QCOMPARE(impact.value("parsedCount").toLongLong(), qint64(2));
        QVERIFY(!impact.value("previousVersion").toString().isEmpty());
        state.cancelImport();
        QVERIFY(!state.awaitingConfirmation());
    }
    void scdLoadingCoversParseAndCommit()
    {
        ProjectFixture fixture; QVERIFY(fixture.init());
        ImportPageState state;
        state.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.scdLoading());

        state.prepareImport(1, QUrl::fromLocalFile(fixture.scd()));
        QVERIFY(state.scdLoading());
        QTRY_VERIFY(state.awaitingConfirmation());
        QVERIFY(!state.scdLoading());
        state.confirmImport({0}, {});
        QVERIFY(state.scdLoading());
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.scdLoading());
        QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));

        state.prepareImport(1, QUrl::fromLocalFile(fixture.source.filePath("missing.scd")));
        QVERIFY(state.scdLoading());
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.scdLoading());
        QVERIFY(!state.error().isEmpty());

        state.prepareImport(2, QUrl::fromLocalFile(fixture.rcd()));
        QVERIFY(!state.scdLoading());
        QTRY_VERIFY(state.awaitingConfirmation());
        state.cancelImport();
        QVERIFY(!state.scdLoading());

        state.importCime(QUrl::fromLocalFile(fixture.source.filePath("missing.cime")));
        QVERIFY(state.importing());
        QVERIFY(!state.scdLoading());
        QTRY_VERIFY(!state.busy());
    }
    void qmlConfirmation_data()
    {
        QTest::addColumn<int>("type"); QTest::addColumn<bool>("masterMode");
        for (bool master : {false, true})
            for (int type : {1, 2, 4}) QTest::newRow(qPrintable(QString::number(type) + (master ? "-master" : "-station"))) << type << master;
    }
    void qmlConfirmation()
    {
        QFETCH(int, type); QFETCH(bool, masterMode);
        ProjectFixture fixture; QVERIFY(fixture.init());
        if (masterMode) {
            QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        } else if (type != 1) QVERIFY(fixture.importScd());
        WorkflowState workflow;
        ImportPageState state;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&state)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        state.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(!state.busy());
        const QString source = fixture.fileFor(type);
        QSignalSpy importSuccess(&state, &ImportPageState::importSucceeded);
        state.prepareImport(type, QUrl::fromLocalFile(source));
        QCOMPARE(state.importFolder(), QUrl::fromLocalFile(QFileInfo(source).absolutePath()));
        QTRY_VERIFY(state.awaitingConfirmation());
        QVERIFY(!state.importImpact().value("replacing").toBool());
        QCOMPARE(state.importImpact().value("sourceFileName").toString(), QFileInfo(source).fileName());
        QVERIFY(state.importImpact().value("parsedCount").toLongLong() > 0);
        auto *dialog = engine.rootObjects().first()->findChild<QObject *>("dlg_import_preparation");
        QVERIFY(dialog); QTRY_VERIFY(dialog->property("visible").toBool());
        if (qEnvironmentVariableIsSet("PMG_QML_IMPORT_CAPTURE_DIR")) {
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            QVERIFY(window);
            window->resize(1920, 1000);
            QTest::qWait(150);
            QVERIFY(window->grabWindow().save(QDir(qEnvironmentVariable("PMG_QML_IMPORT_CAPTURE_DIR"))
                .filePath(QStringLiteral("import-%1.png").arg(type))));
        }
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!state.busy());
        QCOMPARE(importSuccess.size(), 0);
        QVERIFY(!state.awaitingConfirmation());
        state.prepareImport(type, QUrl::fromLocalFile(source));
        QTRY_VERIFY(state.awaitingConfirmation());
        if (type == 1) {
            QCOMPARE(state.iedChoices().size(), 2);
            state.confirmImport({}, {});
            QVERIFY(state.awaitingConfirmation());
            auto *toggle = dialog->findChild<QObject *>("btn_toggle_ieds");
            auto *confirm = dialog->findChild<QObject *>("btn_confirm_import");
            QVERIFY(toggle); QVERIFY(confirm);
            QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
            QVERIFY(!confirm->property("enabled").toBool());
            QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
            QVERIFY(confirm->property("enabled").toBool());
            QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        } else {
            state.confirmImport({}, {QStringLiteral("1.5")});
            QVERIFY(state.awaitingConfirmation());
            auto *confirm = dialog->findChild<QObject *>("btn_confirm_import");
            QVERIFY(confirm);
            QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        }
        QTRY_VERIFY(!state.busy());
        QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));
        QTRY_COMPARE(importSuccess.size(), 1);
        QVERIFY(importSuccess.first().first().toString().contains("导入成功"));
        auto *successDialog = engine.rootObjects().first()->findChild<QObject *>("dlg_workflow_message");
        QVERIFY(successDialog);
        QTRY_VERIFY(successDialog->property("visible").toBool());
        QCOMPARE(successDialog->property("title").toString(), QString("导入成功"));
        QVERIFY(QMetaObject::invokeMethod(successDialog, "close"));
        QVERIFY(!dialog->property("visible").toBool());
        QVERIFY(!state.awaitingConfirmation());
        QCoreApplication::processEvents();
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlEngineeringImportTest)
#include "qmlengineeringimporttest.moc"
