#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/workflowstate.h"
#include "ui/qml/reportpagestate.h"
#include "ui/qml/preacceptancestate.h"
#include "ui/context/workflowprerequisites.h"
#include "pointmatch/common/core/projectmode.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QQmlApplicationEngine>
#include <QSignalSpy>
#include <QStandardPaths>

class QmlWorkflowNavigationTest final : public QObject
{
    Q_OBJECT
    static bool initialize(ProjectFixture &f, const QString &mode)
    {
        if (!f.init()) return false;
        ChannelConfigStore channels; channels.setDatabase(f.db); channels.createTables();
        PointMatchConfigStore config; config.setDatabase(f.db); config.createTables();
        BackendVerificationStore backend; backend.setDatabase(f.db); backend.createTables();
        MasterStationPointMatchStore master; master.setDatabase(f.db); master.createTables();
        SequenceForwardingStore sequence; sequence.setDatabase(f.db); sequence.createTables();
        PreAcceptanceStore pre; pre.setDatabase(f.db); if (!pre.createTables()) return false;
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode);
        return query.exec();
    }
    static QQuickItem *find(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name) return root;
        for (auto *child : root->childItems()) if (auto *result = find(child, name)) return result;
        return nullptr;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void invalidProjectCannotUnlockExecution()
    {
        WorkflowPrerequisites prerequisites;
        prerequisites.mode = "unsupported";
        prerequisites.fileTypes = {1, 2, 4};
        prerequisites.simulationAvailable = prerequisites.reportAvailable = true;
        prerequisites.validationCompleted = prerequisites.executionCompleted = prerequisites.reportExported = true;
        auto navigation = prerequisites.navigation();
        QVERIFY(navigation.at(0).toMap().value("available").toBool());
        for (int page = 1; page < 5; ++page) {
            QVERIFY(!navigation.at(page).toMap().value("available").toBool());
            QVERIFY(!navigation.at(page).toMap().value("complete").toBool());
        }
        prerequisites.hasProject = true;
        navigation = prerequisites.navigation();
        for (int page : {2, 3}) {
            QVERIFY(!navigation.at(page).toMap().value("available").toBool());
            QVERIFY(!navigation.at(page).toMap().value("reason").toString().isEmpty());
        }
        QVERIFY(!navigation.at(0).toMap().value("complete").toBool());
    }
    void modePrerequisites_data()
    {
        QTest::addColumn<QString>("mode");
        for (const auto &mode : {ProjectMode::kStationRemoteCheck, ProjectMode::kMasterStationSimulation,
                                ProjectMode::kMasterStationPointMatch, ProjectMode::kSequenceForwarding})
            QTest::newRow(mode) << QString::fromLatin1(mode);
    }
    void modePrerequisites()
    {
        QFETCH(QString, mode);
        ProjectFixture f; QVERIFY(initialize(f, mode));
        ImportPageState imports; WorkflowState workflow;
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(imports.hasProject());
        QTRY_VERIFY(!imports.busy());
        QVERIFY(workflow.canEnter(0)); QVERIFY(workflow.canEnter(2));
        for (int page : {1, 3, 4}) {
            QVERIFY(!workflow.canEnter(page));
            auto *button = find(window->contentItem(), "btn_page_" + QString::number(page)); QVERIFY(button);
            QVERIFY(!button->isEnabled());
            // A signal invocation must not bypass the state-layer guard.
            QVERIFY(QMetaObject::invokeMethod(button, "clicked")); QCOMPARE(workflow.currentPage(), 0);
        }
        auto *hint = find(window->contentItem(), "lbl_workflow_blocked"); QVERIFY(hint);
        QVERIFY(hint->property("text").toString().contains("暂无报告"));
        QCOMPARE(hint->property("details").toString(), workflow.navigationHint());
        QVERIFY(hint->property("details").toString().contains("导入"));
        auto *status = find(window->contentItem(), "bar_workflow_status"); QVERIFY(status);
        QCOMPARE(hint->parentItem()->parentItem(), status);
        const QString captures = qEnvironmentVariable("PMG_QML_WORKFLOW_CAPTURE_DIR");
        if (!captures.isEmpty()) {
            window->resize(820, 600); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captures + "/" + mode + "-empty.png"));
        }
        workflow.setCurrentPage(2); QCOMPARE(workflow.currentPage(), 2);
        workflow.setCurrentPage(-1); workflow.setCurrentPage(5); QCOMPARE(workflow.currentPage(), 2);
        auto *returnToImport = find(window->contentItem(), "btn_workflow_import"); QVERIFY(returnToImport);
        QVERIFY(returnToImport->isVisible());
        QCOMPARE(returnToImport->parentItem()->parentItem(), status);
        QVERIFY(QMetaObject::invokeMethod(returnToImport, "clicked"));
        QCOMPARE(workflow.currentPage(), 0); QVERIFY(!returnToImport->isVisible());
        const auto preview = EngineeringImportTask::prepare(f.directory.path(), f.scd(), 1);
        QVERIFY2(preview.isValid(), qPrintable(preview.error));
        const auto imported = EngineeringImportTask::commit(preview.prepared, {0, 1}, {});
        QVERIFY2(imported.committed, qPrintable(imported.error));
        imports.refresh(); QTRY_VERIFY(!imports.busy());
        QTRY_VERIFY(workflow.canEnter(1)); QVERIFY(!workflow.canEnter(3));
        ProjectStore files; files.setDatabase(f.db);
        PointTableStore points; points.setDatabase(f.db);
        IedStore ieds; ieds.setDatabase(f.db); const auto scd = ieds.loadAllScdPoints(); QVERIFY(!scd.isEmpty());
        const int rcd = points.saveRcdPoint(1, 1, 7, 1, "信号A", "", "", scd.first().reference, 0, true, "");
        const int master = points.saveMasterPoint(1, 1, "信号A", "", 1, 7, 1);
        QVERIFY(rcd > 0); QVERIFY(master > 0);
        QVERIFY(files.saveProjectFile(2, "1", "points.rcd", f.rcd()) > 0);
        QVERIFY(files.saveProjectFile(4, "1", "master.xlsx", f.master()) > 0);
        imports.refresh(); QTRY_VERIFY(!imports.busy());
        if (mode == ProjectMode::kMasterStationSimulation) QTRY_VERIFY(workflow.canEnter(3));
        else QVERIFY(!workflow.canEnter(3));
        MappingStore mappings; mappings.setDatabase(f.db);
        QVERIFY(mappings.savePointMapping(1, scd.first().id, rcd, master, 0, 1, "AUTO") > 0);
        imports.refresh(); QTRY_VERIFY(!imports.busy()); QTRY_VERIFY(workflow.canEnter(3));
        auto *simulationButton = find(window->contentItem(), "btn_page_3"); QVERIFY(simulationButton);
        simulationButton->forceActiveFocus(); QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(workflow.currentPage(), 3);
        if (!captures.isEmpty()) {
            window->resize(1440, 900); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captures + "/" + mode + "-available.png"));
        }
        // Visiting a later step cannot mark earlier steps complete.
        QVERIFY(!workflow.navigation().at(1).toMap().value("complete").toBool());
        QVERIFY(!workflow.navigation().at(2).toMap().value("complete").toBool());
        QVERIFY(!workflow.navigation().at(3).toMap().value("complete").toBool());
        if (mode != ProjectMode::kMasterStationSimulation) {
            QVERIFY(mappings.deletePointMappings(1)); imports.refresh(); QTRY_VERIFY(!imports.busy());
            QTRY_VERIFY(!workflow.canEnter(3)); QCOMPARE(workflow.currentPage(), 0);
        }
        imports.closeProject(); QTRY_VERIFY(!imports.hasProject()); QCOMPARE(workflow.currentPage(), 0);
        for (int page = 1; page < 5; ++page) QVERIFY(!workflow.canEnter(page));
        QCOMPARE(warnings.size(), 0);
    }
    void historicalReportWithoutCurrentInputs()
    {
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kMasterStationSimulation));
        PreAcceptanceStore store; store.setDatabase(f.db);
        PreAcceptanceRun run; run.startedAt = QDateTime::currentDateTime(); run.operatorName = "tester"; run.endpoint = "127.0.0.1:2404";
        MasterPointRecord point; point.id = 1; point.name = "历史点"; point.pointType = 1; point.ioa = 7;
        run.points = {point}; run.files = {QVariantMap{{"file_type", 4}, {"file_name", "old.xlsx"}}};
        const int id = store.begin(run); QVERIFY(id > 0); QVERIFY(store.finish(id, "COMPLETED"));
        ImportPageState imports; WorkflowState workflow;
        connect(&imports, &ImportPageState::workflowNavigationChanged, &workflow, [&]{workflow.setNavigation(imports.workflowNavigation());});
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(imports.hasProject());
        QTRY_VERIFY(workflow.canEnter(4)); QVERIFY(!workflow.canEnter(1)); QVERIFY(!workflow.canEnter(3));
        workflow.setCurrentPage(4); QCOMPARE(workflow.currentPage(), 4);
        imports.closeProject(); QTRY_VERIFY(!imports.hasProject()); QCOMPARE(workflow.currentPage(), 0);
    }
};
QTEST_MAIN(QmlWorkflowNavigationTest)
#include "qmlworkflownavigationtest.moc"
