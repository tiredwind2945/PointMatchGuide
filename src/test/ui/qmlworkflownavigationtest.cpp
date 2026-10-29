#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/reportpagestate.h"
#include "ui/qml/states/preacceptancestate.h"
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
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QScopeGuard>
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
    static QVariant attachedValue(QQuickItem *item, const QString &expressionText)
    {
        QQmlExpression expression(QQmlEngine::contextForObject(item), item, expressionText);
        const QVariant value = expression.evaluate();
        if (expression.hasError()) qWarning("%s", qPrintable(expression.error().toString()));
        return value;
    }
    static QObject *tooltipFor(QQuickItem *button)
    {
        const QVariant value = attachedValue(button, "navigationTip");
        if (auto *tip = value.value<QObject *>()) return tip;
        return value.value<QJSValue>().toQObject();
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void invalidProjectCannotUnlockExecution()
    {
        WorkflowPrerequisites prerequisites;
        prerequisites.mode = "unsupported";
        prerequisites.fileTypes = {1, 2, 4};
        prerequisites.reportAvailable = true;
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
    void requiredFilesGateAllLaterPages()
    {
        for (const auto &mode : {ProjectMode::kStationRemoteCheck, ProjectMode::kMasterStationSimulation,
                                 ProjectMode::kMasterStationPointMatch, ProjectMode::kSequenceForwarding}) {
            WorkflowPrerequisites state; state.hasProject = true; state.mode = mode;
            state.reportAvailable = true;
            const QSet<int> required = state.mode == QLatin1String(ProjectMode::kMasterStationSimulation)
                ? QSet<int>{4} : QSet<int>{1, 2, 4};
            for (int missing : required) {
                state.fileTypes = required; state.fileTypes.remove(missing);
                const auto navigation = state.navigation();
                for (int page = 1; page < 5; ++page)
                    QVERIFY(!navigation.at(page).toMap().value("available").toBool());
                QVERIFY(!navigation.at(1).toMap().value("reason").toString().isEmpty());
            }
            state.fileTypes = required;
            const auto navigation = state.navigation();
            for (int page = 1; page < 5; ++page)
                QVERIFY(navigation.at(page).toMap().value("available").toBool());
        }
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
        const int originalTheme = workflow.theme();
        const auto restoreTheme = qScopeGuard([&] { workflow.setTheme(originalTheme); });
        const QString simulationHelp = QStringLiteral("数据流向：主站侧 104 Server → 本工具 104 Client → 三表映射 → 61850 模型。\n开始后逐条转发收到的初始化和测试点值，本工具不发送总召。");
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(imports.hasProject());
        QTRY_VERIFY(!imports.busy());
        QVERIFY(!find(window->contentItem(), "btn_workflow_import"));
        auto *footerReport = find(window->contentItem(), "btn_workflow_report"); QVERIFY(footerReport);
        QVERIFY(!footerReport->isVisible());
        QVERIFY(workflow.canEnter(0));
        for (int page : {1, 2, 3, 4}) {
            QVERIFY(!workflow.canEnter(page));
            auto *button = find(window->contentItem(), "btn_page_" + QString::number(page)); QVERIFY(button);
            QVERIFY(!button->isEnabled());
            const QString reason = workflow.navigation().at(page).toMap().value("reason").toString();
            QVERIFY(!reason.isEmpty());
            QCOMPARE(button->property("toolTipText").toString(), reason);
            auto *tip = tooltipFor(button); QVERIFY(tip);
            QCOMPARE(tip->property("text").toString(), reason);
            QCOMPARE(attachedValue(button, "Accessible.description").toString(), reason);
            // A signal invocation must not bypass the state-layer guard.
            QVERIFY(QMetaObject::invokeMethod(button, "clicked")); QCOMPARE(workflow.currentPage(), 0);
        }
        auto *hint = find(window->contentItem(), "lbl_workflow_blocked"); QVERIFY(hint);
        QVERIFY(hint->property("text").toString().contains("待准备"));
        QCOMPARE(hint->property("details").toString(), workflow.navigationHint());
        QVERIFY(hint->property("details").toString().contains("导入"));
        auto *status = find(window->contentItem(), "bar_workflow_status"); QVERIFY(status);
        QCOMPARE(hint->parentItem()->parentItem(), status);
        const QString captures = qEnvironmentVariable("PMG_QML_WORKFLOW_CAPTURE_DIR");
        if (!captures.isEmpty()) {
            window->resize(820, 600); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captures + "/" + mode + "-empty.png"));
        }
        workflow.setCurrentPage(2); QCOMPARE(workflow.currentPage(), 0);
        workflow.setCurrentPage(-1); workflow.setCurrentPage(5); QCOMPARE(workflow.currentPage(), 0);
        QVERIFY(!footerReport->isVisible());
        auto *importButton = find(window->contentItem(), "btn_page_0"); QVERIFY(importButton);
        QTRY_VERIFY(importButton->isVisible() && importButton->isEnabled() && importButton->width() > 0);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          importButton->mapToScene(QPointF(importButton->width() / 2, importButton->height() / 2)).toPoint());
        QTRY_COMPARE(workflow.currentPage(), 0);
        QVERIFY(!footerReport->isVisible());
        const auto preview = EngineeringImportTask::prepare(f.directory.path(), f.scd(), 1);
        QVERIFY2(preview.isValid(), qPrintable(preview.error));
        const auto imported = EngineeringImportTask::commit(preview.prepared, {0, 1}, {});
        QVERIFY2(imported.committed, qPrintable(imported.error));
        imports.refresh(); QTRY_VERIFY(!imports.busy());
        if (mode != ProjectMode::kMasterStationSimulation) QVERIFY(!workflow.canEnter(1));
        QVERIFY(!workflow.canEnter(3));
        ProjectStore files; files.setDatabase(f.db);
        PointTableStore points; points.setDatabase(f.db);
        IedStore ieds; ieds.setDatabase(f.db); const auto scd = ieds.loadAllScdPoints(); QVERIFY(!scd.isEmpty());
        const int rcd = points.saveRcdPoint(1, 1, 7, 1, "信号A", "", "", scd.first().reference, 0, true, "");
        QVERIFY(rcd > 0);
        QVERIFY(files.saveProjectFile(2, "1", "points.rcd", f.rcd()) > 0);
        QVERIFY(files.saveProjectFile(4, "1", "master.xlsx", f.master()) > 0);
        imports.refresh(); QTRY_VERIFY(!imports.busy()); QTRY_VERIFY(workflow.canEnter(3));
        auto *simulationEntry = find(window->contentItem(), "btn_page_3"); QVERIFY(simulationEntry);
        QTRY_VERIFY(simulationEntry->isEnabled());
        workflow.setCurrentPage(3); QCOMPARE(workflow.currentPage(), 3);
        if (mode == ProjectMode::kMasterStationPointMatch)
            QVERIFY(!imports.masterPointMatch()->property("canStart").toBool());
        if (mode == ProjectMode::kMasterStationSimulation)
            QVERIFY(!imports.preAcceptance()->property("canStart").toBool());
        workflow.setCurrentPage(0);
        const int master = points.saveMasterPoint(1, 1, "信号A", "", 1, 7, 1);
        QVERIFY(master > 0);
        imports.refresh(); QTRY_VERIFY(!imports.busy()); QTRY_VERIFY(workflow.canEnter(3));
        MappingStore mappings; mappings.setDatabase(f.db);
        QVERIFY(mappings.savePointMapping(1, scd.first().id, rcd, master, 0, 1, "AUTO") > 0);
        imports.refresh(); QTRY_VERIFY(!imports.busy()); QTRY_VERIFY(workflow.canEnter(3));
        auto *simulationButton = find(window->contentItem(), "btn_page_3"); QVERIFY(simulationButton);
        auto *simulationTip = tooltipFor(simulationButton); QVERIFY(simulationTip);
        for (int page = 0; page < 5; ++page) {
            auto *button = find(window->contentItem(), "btn_page_" + QString::number(page)); QVERIFY(button);
            const QString help = mode == ProjectMode::kMasterStationPointMatch && page == 3 ? simulationHelp : QString();
            QCOMPARE(button->property("modeHelp").toString(), help);
            const QString reason = workflow.navigation().at(page).toMap().value("reason").toString();
            auto *tip = tooltipFor(button); QVERIFY(tip);
            QCOMPARE(tip->property("text").toString(), reason.isEmpty() ? help : reason);
            const QString description = attachedValue(button, "Accessible.description").toString();
            if (!reason.isEmpty()) QCOMPARE(description, reason);
            else if (!help.isEmpty()) QVERIFY(description.contains(help));
            else QVERIFY(!description.contains(simulationHelp));
        }
        const bool hasSimulationHelp = mode == ProjectMode::kMasterStationPointMatch;
        importButton->forceActiveFocus();
        QTest::mouseMove(window, QPoint(1, 1));
        QTRY_VERIFY(!simulationTip->property("visible").toBool());
        QTest::mouseMove(window, simulationButton->mapToScene(QPointF(simulationButton->width() / 2,
                                                                    simulationButton->height() / 2)).toPoint());
        QTRY_VERIFY(simulationButton->property("hovered").toBool());
        QTRY_COMPARE(simulationTip->property("visible").toBool(), hasSimulationHelp);
        if (hasSimulationHelp) {
            QCOMPARE(simulationTip->property("text").toString(), simulationHelp);
        }
        QTest::mouseMove(window, QPoint(1, 1));
        QTRY_VERIFY(!simulationTip->property("visible").toBool());
        auto *networkButton = find(window->contentItem(), "btn_page_2"); QVERIFY(networkButton);
        networkButton->forceActiveFocus(); QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(simulationButton->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(workflow.currentPage(), 3);
        QTRY_VERIFY(simulationButton->hasActiveFocus());
        QTRY_COMPARE(simulationTip->property("visible").toBool(), hasSimulationHelp);
        if (hasSimulationHelp) {
            QCOMPARE(simulationTip->property("text").toString(), simulationHelp);
            QTest::keyClick(window, Qt::Key_Tab);
            QTRY_VERIFY(!simulationButton->hasActiveFocus());
            QTRY_VERIFY(!simulationTip->property("visible").toBool());
            QTest::keyClick(window, Qt::Key_Backtab);
            QTRY_VERIFY(simulationButton->hasActiveFocus());
            QTRY_VERIFY(simulationTip->property("visible").toBool());
            const auto verifyTooltipBounds = [&] {
                auto *content = simulationTip->property("contentItem").value<QQuickItem *>(); QVERIFY(content);
                auto *popupItem = content->parentItem(); QVERIFY(popupItem);
                QVERIFY(content->isVisible());
                QCOMPARE(content->property("text").toString(), simulationHelp);
                QVERIFY(content->width() > 0 && content->height() > 0);
                QVERIFY(content->property("contentWidth").isValid());
                QVERIFY(content->property("contentHeight").isValid());
                QVERIFY(content->property("contentWidth").toReal() <= content->width() + 1);
                QVERIFY(content->property("contentHeight").toReal() <= content->height() + 1);
                const QRectF contentBounds(content->mapToScene(QPointF()), QSizeF(content->width(), content->height()));
                const QRectF popupBounds(popupItem->mapToScene(QPointF()), QSizeF(popupItem->width(), popupItem->height()));
                QVERIFY(contentBounds.left() >= 0 && contentBounds.right() <= window->width());
                QVERIFY(contentBounds.top() >= 0 && contentBounds.bottom() <= window->height());
                QVERIFY(popupBounds.left() >= 0 && popupBounds.right() <= window->width());
                QVERIFY(popupBounds.top() >= 0 && popupBounds.bottom() <= window->height());
                const qreal buttonBottom = simulationButton->mapToScene(QPointF(0, simulationButton->height())).y();
                QVERIFY(popupBounds.top() >= buttonBottom);
            };
            const QString helpCaptures = qEnvironmentVariable("PMG_QML_NAVIGATION_CAPTURE_DIR");
            workflow.setTheme(0);
            window->resize(1440, 900); QTest::qWait(100);
            verifyTooltipBounds();
            if (!helpCaptures.isEmpty())
                QVERIFY(window->grabWindow().save(helpCaptures + "/master-data-simulation-tooltip-wide.png"));
            window->resize(820, 600); QTest::qWait(100);
            verifyTooltipBounds();
            if (!helpCaptures.isEmpty())
                QVERIFY(window->grabWindow().save(helpCaptures + "/master-data-simulation-tooltip-narrow.png"));
            workflow.setTheme(1); QTest::qWait(100);
            verifyTooltipBounds();
            if (!helpCaptures.isEmpty())
                QVERIFY(window->grabWindow().save(helpCaptures + "/master-data-simulation-tooltip-light.png"));
            workflow.setTheme(originalTheme);
        }
        importButton->forceActiveFocus();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          simulationButton->mapToScene(QPointF(simulationButton->width() / 2,
                                                               simulationButton->height() / 2)).toPoint());
        QTRY_COMPARE(workflow.currentPage(), 3);
        QTest::mouseMove(window, QPoint(1, 1));
        QTRY_VERIFY(!simulationTip->property("visible").toBool());
        QVERIFY(footerReport->isVisible());
        QCOMPARE(footerReport->isEnabled(), workflow.canEnter(4));
        if (mode == ProjectMode::kStationRemoteCheck) {
            // Existing point results cannot bypass the new task's mandatory backend-log step.
            QVERIFY(!workflow.canEnter(4));
            auto *report = qobject_cast<ReportPageState *>(imports.report()); QVERIFY(report);
            QCOMPARE(report->summary().value("total").toInt(), 1);
            QCOMPARE(report->summary().value("unexecuted").toInt(), 1);
            QVERIFY(!footerReport->isEnabled());
        }
        if (mode == ProjectMode::kMasterStationPointMatch) {
            QVERIFY(!workflow.canEnter(4));
            QVERIFY(!footerReport->isEnabled());
            QCOMPARE(footerReport->parentItem()->parentItem(), status);
            QCOMPARE(footerReport->property("text").toString(), QStringLiteral("查看执行报告"));
            // The visible report entry must not bypass the navigation prerequisite.
            QVERIFY(QMetaObject::invokeMethod(footerReport, "clicked"));
            QCOMPARE(workflow.currentPage(), 3);
        }
        if (!captures.isEmpty()) {
            window->resize(1440, 900); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captures + "/" + mode + "-available.png"));
        }
        // Visiting a later step cannot mark earlier steps complete.
        QVERIFY(!workflow.navigation().at(1).toMap().value("complete").toBool());
        QVERIFY(!workflow.navigation().at(2).toMap().value("complete").toBool());
        QVERIFY(!workflow.navigation().at(3).toMap().value("complete").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          importButton->mapToScene(QPointF(importButton->width() / 2, importButton->height() / 2)).toPoint());
        QTRY_COMPARE(workflow.currentPage(), 0);
        QVERIFY(!footerReport->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          simulationButton->mapToScene(QPointF(simulationButton->width() / 2, simulationButton->height() / 2)).toPoint());
        QTRY_COMPARE(workflow.currentPage(), 3);
        if (mode != ProjectMode::kMasterStationSimulation) {
            QVERIFY(mappings.deletePointMappings(1)); imports.refresh(); QTRY_VERIFY(!imports.busy());
            QTRY_VERIFY(workflow.canEnter(3));
            QCOMPARE(workflow.currentPage(), 3);
            if (mode == ProjectMode::kMasterStationPointMatch)
                QVERIFY(!imports.masterPointMatch()->property("canStart").toBool());
        }
        imports.closeProject(); QTRY_VERIFY(!imports.hasProject()); QCOMPARE(workflow.currentPage(), 0);
        QVERIFY(!footerReport->isVisible());
        const QString closedReason = workflow.navigation().at(3).toMap().value("reason").toString();
        QVERIFY(!closedReason.isEmpty());
        QCOMPARE(simulationTip->property("text").toString(), closedReason);
        QCOMPARE(attachedValue(simulationButton, "Accessible.description").toString(), closedReason);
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
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(imports.hasProject());
        QTRY_VERIFY(qobject_cast<ReportPageState *>(imports.report())->hasData());
        QVERIFY(!workflow.canEnter(4)); QVERIFY(!workflow.canEnter(1)); QVERIFY(!workflow.canEnter(3));
        auto *footerReport = find(window->contentItem(), "btn_workflow_report"); QVERIFY(footerReport);
        QVERIFY(!find(window->contentItem(), "btn_workflow_import"));
        QVERIFY(!footerReport->isVisible());
        workflow.setCurrentPage(4); QCOMPARE(workflow.currentPage(), 0);
        QVERIFY(!footerReport->isVisible());
        auto *importButton = find(window->contentItem(), "btn_page_0"); QVERIFY(importButton);
        QTRY_VERIFY(importButton->isVisible() && importButton->isEnabled() && importButton->width() > 0);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          importButton->mapToScene(QPointF(importButton->width() / 2, importButton->height() / 2)).toPoint());
        QTRY_COMPARE(workflow.currentPage(), 0);
        imports.closeProject(); QTRY_VERIFY(!imports.hasProject()); QCOMPARE(workflow.currentPage(), 0);
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlWorkflowNavigationTest)
#include "qmlworkflownavigationtest.moc"
