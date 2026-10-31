#include <QStandardPaths>
#include "qmlimportfixture.h"
#include "projectdata/validate/validationtask.h"
#include "ui/qml/states/validationpagestate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QJSValue>
#include <QLockFile>
#include <QSignalSpy>
#include <QClipboard>
#include <QGuiApplication>

class QmlValidationTest : public QObject
{
    Q_OBJECT
    static QQuickItem *findItem(QQuickItem *parent, const QString &name)
    {
        if (parent->objectName() == name) return parent;
        for (auto *child : parent->childItems())
            if (auto *found = findItem(child, name)) return found;
        return nullptr;
    }
    static bool importRcd(ProjectFixture &f)
    {
        auto preview = EngineeringImportTask::prepare(f.directory.path(), f.rcd(), 2);
        return preview.isValid() && EngineeringImportTask::commit(preview.prepared, {}, {0, 0, 0, 0}).committed;
    }
    static bool exec(ProjectFixture &f, const QString &sql)
    { QSqlQuery q(f.db); return q.exec(sql); }
    static ValidationPageState *state(ImportPageState &imports)
    { return qobject_cast<ValidationPageState *>(imports.validation()); }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void fileWorkerEmptyAndParserFailures()
    {
        FileValidationWorker empty(ValidationDataSnapshot{});
        QSignalSpy emptyFinished(&empty, &FileValidationWorker::finished);
        QSignalSpy emptyProgress(&empty, &FileValidationWorker::progress);
        empty.process();
        QCOMPARE(emptyFinished.size(), 1);
        QVERIFY(qvariant_cast<ValidateResult>(emptyFinished.first().first()).items.isEmpty());
        QVERIFY(emptyProgress.isEmpty());

        ValidationDataSnapshot snapshot;
        snapshot.categories = {"SCD", "RCD", "CIME", "PointTable"};
        FileValidationWorker failed(snapshot);
        QSignalSpy finished(&failed, &FileValidationWorker::finished);
        QSignalSpy progress(&failed, &FileValidationWorker::progress);
        failed.process();
        QCOMPARE(finished.size(), 1);
        const auto result = qvariant_cast<ValidateResult>(finished.first().first());
        QCOMPARE(result.errorCount, 3);
        QStringList codes;
        for (const auto &item : result.items)
            if (item.severity == ValidationSeverity::Error) codes.append(item.code);
        QCOMPARE(codes, (QStringList{"RCD000", "CIME000", "PT001"}));
        QCOMPARE(progress.size(), 3); // 无 IED 时 SCD 校验由任务入口诊断。
        QCOMPARE(progress.last(), (QList<QVariant>{3, 4}));
    }
    void validatesImportedFilesAndOptionalMaster()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd());
        const auto before = QSqlDatabase::connectionNames();
        auto result = ValidationTask::run(f.directory.path());
        QVERIFY2(result.completed, qPrintable(result.error));
        QCOMPARE(result.snapshot.categories, QStringList{"SCD"});
        QCOMPARE(result.files.errorCount, 0);
        QVERIFY(result.files.infoCount > 0);
        QVERIFY(result.coherence.isEmpty());
        QCOMPARE(QSqlDatabase::connectionNames(), before);
        QVERIFY(importRcd(f));
        result = ValidationTask::run(f.directory.path());
        QVERIFY2(result.completed, qPrintable(result.error));
        QCOMPARE(result.snapshot.coherence.coherenceScope, CoherenceCheckScope::RcdToScd);
        QCOMPARE(result.coherence.size(), 3); // No YK/YT in cross-file coherence.
        int matched = 0, failed = 0;
        for (const auto &r : result.coherence) {
            matched += r.role == CoherenceRowResult::Status::Pass;
            failed += r.role == CoherenceRowResult::Status::Suspect;
        }
        QCOMPARE(matched, 2); QCOMPARE(failed, 1);
        auto master = EngineeringImportTask::prepare(f.directory.path(), f.master(), 4);
        QVERIFY(master.isValid()); QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {0, 0, 0}).committed);
        result = ValidationTask::run(f.directory.path());
        QVERIFY(result.completed);
        QCOMPARE(result.snapshot.coherence.coherenceScope, CoherenceCheckScope::RcdToScdToMaster);
        QCOMPARE(result.coherence.size(), 3);
        QVERIFY(result.coherence.first().role != CoherenceRowResult::Status::Pass);
    }
    void gatewayIdentifierWithMasterDescription()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        auto masterFile = EngineeringImportTask::prepare(f.directory.path(), f.master(), 4);
        QVERIFY(masterFile.isValid());
        QVERIFY(EngineeringImportTask::commit(masterFile.prepared, {}, {0, 0, 0}).committed);
        PointTableStore points; points.setDatabase(f.db);
        MappingStore maps; maps.setDatabase(f.db);
        const int rcd = points.saveRcdPoint(1, 9, 60, PointType::YX, "IED1-8", "IED1-8", "",
                                           "Gate.LD0.IED1.netErr", 0, true, "");
        const int master = points.saveMasterPoint(1, 60, "1号主变测控微机装置通讯异常", "",
                                                  PointType::YX, 60, 1);
        QVERIFY(rcd > 0 && master > 0);
        QVERIFY(maps.savePointMapping(1, 0, rcd, master, 0, 0, "UNMAPPED") > 0);
        const auto result = ValidationTask::run(f.directory.path());
        QVERIFY2(result.completed, qPrintable(result.error));
        bool found = false;
        for (const auto &item : result.coherence) {
            const auto &input = result.snapshot.coherence.coherenceRows[item.rowIndex];
            if (input.rcdRef != "Gate.LD0.IED1.netErr") continue;
            found = true;
            QCOMPARE(item.role, CoherenceRowResult::Status::Gateway);
            QVERIFY(item.reason.contains("未校验主站名称"));
        }
        QVERIFY(found);
    }
    void fourFilesAndSnapshotIsolation()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        auto master = EngineeringImportTask::prepare(f.directory.path(), f.master(), 4);
        QVERIFY(master.isValid()); QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {0, 0, 0}).committed);
        const auto cime = f.write("station.cime", "<Substation::SB>\n# 1 station Station /Station\n</Substation::SB>\n"
            "<FesYX::SB>\n# 1 signal unused station unused Alarm 1 0\n</FesYX::SB>\n");
        QVERIFY(CimeImportTask::run(f.directory.path(), cime).committed);
        QFile database(f.directory.filePath("project.db")); QVERIFY(database.open(QIODevice::ReadOnly));
        const auto before = database.readAll(); database.close();
        auto result = ValidationTask::run(f.directory.path());
        QVERIFY2(result.completed, qPrintable(result.error)); QCOMPARE(result.snapshot.categories.size(), 4);
        QVERIFY(database.open(QIODevice::ReadOnly)); QCOMPARE(database.readAll(), before); database.close();
        bool frozen = false, locked = false;
        result = ValidationTask::run(f.directory.path(), [&](const QString &text) {
            if (text.startsWith("SCD 校验") && !frozen) {
                locked = !EngineeringImportTask::prepare(f.directory.path(), f.rcd(), 2).isValid();
                frozen = exec(f, "DELETE FROM point_mapping");
            }
        });
        QVERIFY(frozen); QVERIFY(locked); QVERIFY(result.completed);
        QCOMPARE(result.coherence.size(), 3);
        for (const auto &row : result.snapshot.coherence.coherenceRows) QVERIFY(row.mappingId > 0);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_mapping").toInt(), 0);
    }
    void duplicateMappingAndMalformedFile()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        // Simulate a damaged database whose uniqueness constraint was removed.
        QVERIFY(exec(f, "DROP INDEX idx_map_project_rcd_unique"));
        QVERIFY(exec(f, "INSERT INTO point_mapping(project_id,rcd_point_id) SELECT 1,id FROM rcd_point WHERE point_no=7"));
        auto result = ValidationTask::run(f.directory.path());
        QVERIFY(!result.completed); QVERIFY(result.error.contains("多条映射"));
        QVERIFY(exec(f, "DELETE FROM point_mapping WHERE id=(SELECT MAX(id) FROM point_mapping)"));
        const auto path = f.scalar("SELECT file_path FROM project_file WHERE file_type=2 AND is_current=1").toString();
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("not an RCD file"); file.close();
        result = ValidationTask::run(f.directory.path());
        QVERIFY(result.completed); QVERIFY(result.files.errorCount > 0);
    }
    void missingMappingAndManualRoles()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        QVERIFY(exec(f, "DELETE FROM point_mapping WHERE rcd_point_id IN (SELECT id FROM rcd_point WHERE point_no=7)"));
        auto result = ValidationTask::run(f.directory.path());
        QVERIFY(result.completed); QCOMPARE(result.coherence.size(), 3);
        bool missing = false;
        for (const auto &r : result.coherence) {
            const auto &input = result.snapshot.coherence.coherenceRows[r.rowIndex];
            if (input.rcdPointNo == "7") { missing = true; QCOMPARE(r.role, CoherenceRowResult::Status::Suspect); }
        }
        QVERIFY(missing);
        QVERIFY(exec(f, "UPDATE point_mapping SET manual_confirmed=1 WHERE rcd_point_id IN (SELECT id FROM rcd_point WHERE point_no=20)"));
        result = ValidationTask::run(f.directory.path());
        bool manual = false;
        for (const auto &r : result.coherence) manual |= r.role == CoherenceRowResult::Status::Manual;
        QVERIFY(manual);
    }
    void refusesInvalidAndBusyProjects()
    {
        QVERIFY(!ValidationTask::run(QString()).completed);
        ProjectFixture f; QVERIFY(f.init());
        QVERIFY(!ValidationTask::run(f.directory.path()).completed);
        QVERIFY(f.importScd());
        QLockFile lock(f.directory.filePath(".qmlimport.lock")); QVERIFY(lock.tryLock());
        QVERIFY(!ValidationTask::run(f.directory.path()).error.isEmpty()); lock.unlock();
        QVERIFY(exec(f, "DELETE FROM ied"));
        auto result = ValidationTask::run(f.directory.path());
        QVERIFY(result.completed); QVERIFY(result.files.errorCount > 0);
        bool emptyScd = false;
        for (const auto &i : result.files.items) emptyScd |= i.code == "SCD901";
        QVERIFY(emptyScd);
        const QString path = f.scalar("SELECT file_path FROM project_file WHERE file_type=1 AND is_current=1").toString();
        QVERIFY(QFile::remove(path));
        result = ValidationTask::run(f.directory.path());
        QVERIFY(!result.completed); QVERIFY(!result.error.isEmpty());
    }
    void brokenSchemaDoesNotPass_data()
    {
        QTest::addColumn<QString>("table");
        for (const auto &name : {"ied", "scd_point", "point_mapping", "rcd_point", "rcd_merged_member"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void brokenSchemaDoesNotPass()
    {
        QFETCH(QString, table);
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        QVERIFY(exec(f, "DROP TABLE " + table));
        const auto result = ValidationTask::run(f.directory.path());
        QVERIFY(!result.completed); QVERIFY(!result.error.isEmpty());
    }
    void stateFiltersInvalidationAndLateResults()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        ImportPageState imports; auto *validation = state(imports); QVERIFY(validation);
        QCOMPARE(validation->stats().value("fileErrors").toInt(), 0);
        QCOMPARE(validation->stats().value("problemPoints").toInt(), 0);
        QVERIFY(!validation->canStart());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!imports.busy());
        QVERIFY(validation->canStart()); validation->start();
        QVERIFY(validation->running()); QVERIFY(!validation->canStart());
        validation->start(); // Duplicate request cannot replace a running job.
        QTRY_VERIFY(!validation->running()); QVERIFY(validation->completed());
        QVERIFY(validation->conclusion().contains("存在错误"));
        const auto stats = validation->stats();
        const auto checks = validation->property("fileChecks").toList();
        QVERIFY(!checks.isEmpty());
        int fileErrors = 0;
        for (const auto &value : checks) {
            const auto check = value.toMap();
            QVERIFY(!check.value("title").toString().startsWith("开始"));
            QVERIFY(!check.value("code").toString().isEmpty());
            QVERIFY(!check.value("location").toString().isEmpty());
            fileErrors += check.value("level").toString() == "错误";
        }
        QCOMPARE(fileErrors, stats.value("fileErrors").toInt());

        QCOMPARE(stats.value("fileErrors").toInt(), 1);
        QCOMPARE(stats.value("problemPoints").toInt(), 1);
        QCOMPARE(stats.value("errors").toInt(), 2);
        validation->setTab(2); QCOMPARE(validation->totalRows(), 3);
        const auto projected = validation->property("coherencePoints").toList();
        QCOMPARE(projected.size(), 3);
        for (const auto &value : projected) {
            const auto point = value.toMap();
            QVERIFY(!point.value("point").toString().isEmpty());
            QVERIFY(!point.value("rcd").toString().isEmpty());
            QVERIFY(!point.value("masterApplicable").toBool());
            QVERIFY(point.contains("reasons"));
            if (!point.value("scd").toString().isEmpty())
                QVERIFY((QStringList{"IED1", "IED2"}.contains(point.value("ied").toString())));
        }

        validation->setOnlyIssues(true); QCOMPARE(validation->rows().size(), 1);
        validation->setSearch("not-a-reference"); QVERIFY(validation->rows().isEmpty());
        QCOMPARE(validation->stats(), stats);
        validation->setSearch("电流"); QCOMPARE(validation->rows().size(), 1);
        QVERIFY(!validation->checkedAt().isEmpty());
        imports.refresh(); QTRY_VERIFY(!imports.busy());
        QVERIFY(!validation->completed()); QVERIFY(validation->checkedAt().isEmpty());
        QCOMPARE(validation->stats().value("fileErrors").toInt(), 0);
        QCOMPARE(validation->stats().value("problemPoints").toInt(), 0);
        validation->start(); imports.closeProject();
        QTRY_VERIFY(!validation->running());
        QVERIFY(!validation->completed()); QVERIFY(validation->rows().isEmpty());
        QVERIFY(!validation->conclusion().contains("可进入"));
    }
    void pointProjectionKeepsScopeAndManualRole()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        auto master = EngineeringImportTask::prepare(f.directory.path(), f.master(), 4);
        QVERIFY(master.isValid()); QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {0, 0, 0}).committed);
        QVERIFY(exec(f, "UPDATE point_mapping SET manual_confirmed=1 WHERE rcd_point_id IN (SELECT id FROM rcd_point WHERE point_no=20)"));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!imports.busy());
        auto *validation = state(imports); validation->start();
        QTRY_VERIFY(!validation->running()); QVERIFY(validation->completed());
        bool manual = false;
        for (const auto &value : validation->property("coherencePoints").toList()) {
            const auto row = value.toMap();
            QVERIFY(row.value("masterApplicable").toBool());
            if (row.value("point").toString() == "20") {
                manual = true;
                QCOMPARE(row.value("role").toString(), QString("manual"));
                QVERIFY(!row.value("issue").toBool());
            }
        }
        QVERIFY(manual);
        imports.closeProject();
        QVERIFY(validation->property("coherencePoints").toList().isEmpty());
    }
    void destructionReleasesWorkerResources()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        const auto connections = QSqlDatabase::connectionNames();
        {
            ImportPageState imports;
            imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!imports.busy());
            state(imports)->start(); QVERIFY(state(imports)->running());
        }
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        QLockFile lock(f.directory.filePath(".qmlimport.lock")); QVERIFY(lock.tryLock());
    }
    void compactValidationSummary()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        const auto master = EngineeringImportTask::prepare(f.directory.path(), f.master(), 4);
        QVERIFY(master.isValid()); QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {0, 0, 0}).committed);
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!imports.busy());
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(1);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        window->resize(1600, 900);
        auto *validation = state(imports);
        validation->start(); QTRY_VERIFY(!validation->running()); QVERIFY(validation->completed());
        workflow.setNavigation(imports.workflowNavigation());
        workflow.setCurrentPage(1);
        for (int width : {1600, 1400, 900}) {
            window->resize(width, 900);
            QTest::qWait(100);
            QTRY_VERIFY(window->findChild<QQuickItem *>("panel_validation_summary"));
            auto *summary = window->findChild<QQuickItem *>("panel_validation_summary");
            auto *time = window->findChild<QQuickItem *>("lbl_validation_checked_at");
            auto *errors = window->findChild<QQuickItem *>("lbl_validation_error_count");
            auto *problems = window->findChild<QQuickItem *>("lbl_validation_point_count");
            auto *warnings = window->findChild<QQuickItem *>("lbl_validation_warning_count");
            auto *scopeTitle = window->findChild<QQuickItem *>("lbl_validation_scope_title");
            auto *scopeFiles = window->findChild<QQuickItem *>("lbl_validation_scope_files");
            auto *bar = window->findChild<QQuickItem *>("bar_validation_summary");
            QVERIFY(summary && time && errors && problems && warnings && scopeTitle && scopeFiles);
            QVERIFY(bar);
            for (const auto &name : {"btn_validation_scope", "btn_mapping_maintenance", "btn_file_comparison", "btn_validate", "btn_validation_export"}) {
                auto *button = window->findChild<QQuickItem *>(name); QVERIFY(button);
                QCOMPARE(button->height(), 36.0);
            }
            if (width >= 1400) QCOMPARE(bar->height(), 64.0);
            QTRY_VERIFY(summary->isVisible() && time->isVisible() && warnings->isVisible());
            QCOMPARE(scopeTitle->property("text").toString(), QString("本次校验范围"));
            QCOMPARE(scopeFiles->property("text").toString(), QString("SCD、RCD、主站点表"));
            QVERIFY(scopeTitle->mapToScene(QPointF()).y() < scopeFiles->mapToScene(QPointF()).y());
            QVERIFY(time->property("text").toString().startsWith("最近校验：20"));
            QCOMPARE(errors->property("text").toString(), QString("文件错误  %1").arg(validation->stats().value("fileErrors").toInt()));
            QCOMPARE(problems->property("text").toString(), QString("问题点  %1").arg(validation->stats().value("problemPoints").toInt()));
            QCOMPARE(warnings->property("text").toString(), QString("警告  %1").arg(validation->stats().value("warnings").toInt()));
            QVERIFY(time->mapToScene(QPointF()).y() < errors->mapToScene(QPointF()).y());
            QVERIFY(warnings->mapToScene(QPointF(warnings->width(), 0)).x() <= window->width());
            if (width >= 1400) {
                auto *scopeButton = window->findChild<QQuickItem *>("btn_validation_scope");
                QVERIFY(scopeButton);
                const auto left = scopeFiles->parentItem()->mapToScene(QPointF(scopeFiles->parentItem()->width(), 0)).x();
                const auto right = scopeButton->mapToScene(QPointF()).x();
                const auto center = summary->mapToScene(QPointF(summary->width() / 2, 0)).x();
                QVERIFY(qAbs(center - (left + right) / 2.0) < 2);
            }
            const auto capture = qEnvironmentVariable("PMG_VALIDATION_SUMMARY_CAPTURE");
            if (!capture.isEmpty()) QVERIFY(window->grabWindow().save(capture + QString::number(width) + ".png"));
        }
        imports.closeProject();
    }
    void qmlPageInteractions()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!imports.busy());
        workflow.setNavigation(imports.workflowNavigation());
        workflow.setCurrentPage(1);
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings.append(items); });
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().first();
        auto *exportButton = root->findChild<QObject *>("btn_validation_export"); QVERIFY(exportButton);
        auto *exportDialog = root->findChild<QObject *>("dlg_validation_export"); QVERIFY(exportDialog);
        QCOMPARE(exportButton->property("text").toString(), QString("导出文件校验"));
        QCOMPARE(exportDialog->property("title").toString(), QString("导出文件校验"));
        auto *scope = root->findChild<QObject *>("btn_validation_scope"); QVERIFY(scope);
        auto *scopeDetails = root->findChild<QObject *>("panel_validation_scope_details"); QVERIFY(scopeDetails);
        QVERIFY(!scope->property("checked").toBool());
        QVERIFY(!scopeDetails->property("visible").toBool());
        auto *scopeItem = qobject_cast<QQuickItem *>(scope); QVERIFY(scopeItem);
        QTest::qWait(30);
        QTest::mouseClick(qobject_cast<QQuickWindow *>(root), Qt::LeftButton, Qt::NoModifier,
                          scopeItem->mapToScene(QPointF(scopeItem->width() / 2, scopeItem->height() / 2)).toPoint());
        QTRY_VERIFY(scopeDetails->property("visible").toBool());
        QTest::mouseClick(qobject_cast<QQuickWindow *>(root), Qt::LeftButton, Qt::NoModifier,
                          scopeItem->mapToScene(QPointF(scopeItem->width() / 2, scopeItem->height() / 2)).toPoint());
        QTRY_VERIFY(!scopeDetails->property("visible").toBool());
        auto *button = root->findChild<QObject *>("btn_validate"); QVERIFY(button);
        QVERIFY(button->property("enabled").toBool());
        QCOMPARE(scope->property("height").toReal(), button->property("height").toReal());
        QVERIFY(scope->property("x").toReal() < button->property("x").toReal());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QVERIFY(!qobject_cast<QQuickWindow *>(root)->close());
        auto *exitMessage = root->findChild<QObject *>("dlg_workflow_message"); QVERIFY(exitMessage);
        QVERIFY(exitMessage->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(exitMessage, "close"));
        QTRY_VERIFY(!state(imports)->running()); QVERIFY(state(imports)->completed());
        for (int index : {1, 0}) {
            auto *fileTab = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(),
                                     "btn_validation_tab_" + QString::number(index)); QVERIFY(fileTab);
            QVERIFY(QMetaObject::invokeMethod(fileTab, "clicked"));
            QCOMPARE(state(imports)->tab(), index);
            QCOMPARE(exportButton->property("text").toString(), QString("导出文件校验"));
            QCOMPARE(exportDialog->property("title").toString(), QString("导出文件校验"));
        }
        auto *errorCount = root->findChild<QObject *>("lbl_validation_error_count"); QVERIFY(errorCount);
        auto *warningCount = root->findChild<QObject *>("lbl_validation_warning_count"); QVERIFY(warningCount);
        QCOMPARE(errorCount->property("text").toString(), QString("文件错误  %1").arg(state(imports)->stats().value("fileErrors").toInt()));
        QCOMPARE(warningCount->property("text").toString(), QString("警告  %1").arg(state(imports)->stats().value("warnings").toInt()));
        auto *pointCount = root->findChild<QObject *>("lbl_validation_point_count"); QVERIFY(pointCount);
        QCOMPARE(pointCount->property("text").toString(), QString("问题点  1"));
        QVERIFY(!root->findChild<QObject *>("btn_validation_issues"));
        auto *issues = qobject_cast<QQuickItem *>(root->findChild<QObject *>("chk_validation_issues")); QVERIFY(issues);
        QTest::mouseClick(qobject_cast<QQuickWindow *>(root), Qt::LeftButton, Qt::NoModifier,
                          issues->mapToScene(QPointF(issues->width() / 2, issues->height() / 2)).toPoint());
        QTRY_VERIFY(state(imports)->onlyIssues());
        auto *tab = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(), "btn_validation_tab_2"); QVERIFY(tab);
        QVERIFY(QMetaObject::invokeMethod(tab, "clicked")); QCOMPARE(state(imports)->tab(), 2);
        QCOMPARE(exportButton->property("text").toString(), QString("导出一致性校验"));
        QCOMPARE(exportDialog->property("title").toString(), QString("导出一致性校验"));
        // The tab switch schedules a layout polish before scene coordinates are ready for pointer input.
        QTest::qWait(50);

        auto *coherence = root->findChild<QObject *>("panel_coherence"); QVERIFY(coherence);
        auto *pointList = root->findChild<QObject *>("lsv_coherence_results"); QVERIFY(pointList);
        QVERIFY(!root->findChild<QObject *>("cmb_coherence_reason"));
        const auto columnNames = coherence->property("columns").value<QJSValue>().toVariant().toStringList();
        QCOMPARE(columnNames, (QStringList{"RCD 点号", "RCD 点名", "类型", "RCD Reference", "SCD Reference", "IED 名称", "主站点号", "主站点名", "IOA", "结果", "原因 / 说明"}));
        auto *header = qobject_cast<QQuickItem *>(root->findChild<QObject *>("header_coherence")); QVERIFY(header);
        auto *headerWindow = qobject_cast<QQuickWindow *>(root); QVERIFY(headerWindow);
        QTRY_VERIFY(header->isVisible() && header->width() > 40 && header->height() > 18);
        QTRY_VERIFY(QRectF(QPointF(), QSizeF(headerWindow->size())).contains(header->mapToScene(QPointF(40, 18))));
        QTest::mouseClick(qobject_cast<QQuickWindow *>(root), Qt::RightButton, Qt::NoModifier,
                          header->mapToScene(QPointF(40, 18)).toPoint());
        auto *columnMenu = root->findChild<QObject *>("menu_coherence_columns"); QVERIFY(columnMenu);
        QTRY_VERIFY(columnMenu->property("visible").toBool());
        const auto menuCapture = qEnvironmentVariable("PMG_QML_VALIDATION_CAPTURE");
        if (!menuCapture.isEmpty()) {
            auto *menuWindow = qobject_cast<QQuickWindow *>(root);
            QTest::qWait(100); QVERIFY(menuWindow->grabWindow().save(menuCapture + ".menu.png"));
            workflow.setTheme(2); QTest::qWait(100);
            QVERIFY(menuWindow->grabWindow().save(menuCapture + ".menu.dark.png"));
            workflow.setTheme(0);
        }

        auto *firstColumn = root->findChild<QObject *>("menu_coherence_column_0"); QVERIFY(firstColumn);
        const qreal fullWidth = coherence->property("tableWidth").toReal();
        const qreal frozenWidth = coherence->property("fixedWidth").toReal();
        QVERIFY(coherence->setProperty("columnFilters", QVariantMap{{"0", "not-a-point"}}));
        QTRY_COMPARE(pointList->property("count").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(firstColumn, "triggered"));
        QTRY_COMPARE(coherence->property("tableWidth").toReal(), fullWidth - 100);
        QCOMPARE(coherence->property("fixedWidth").toReal(), frozenWidth - 100);
        QTRY_COMPARE(pointList->property("count").toInt(), 3);
        QVERIFY(!firstColumn->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(firstColumn, "triggered"));
        QTRY_COMPARE(coherence->property("tableWidth").toReal(), fullWidth);
        for (int i = 0; i < columnNames.size(); ++i)
            QVERIFY(QMetaObject::invokeMethod(coherence, "toggleColumn", Q_ARG(QVariant, i)));
        // Always retain one visible column so the menu remains reachable.
        QCOMPARE(coherence->property("tableWidth").toReal(), 230.0);
        auto *showAll = root->findChild<QObject *>("menu_coherence_columns_all"); QVERIFY(showAll);
        QVERIFY(QMetaObject::invokeMethod(showAll, "triggered"));
        QCOMPARE(coherence->property("tableWidth").toReal(), fullWidth);
        QVERIFY(QMetaObject::invokeMethod(columnMenu, "close"));
        // The detailed workspace has independent filters; overview filtering must not hide points.
        QTRY_COMPARE(pointList->property("count").toInt(), 3);
        const auto beforeStats = state(imports)->stats();
        QVERIFY(coherence->setProperty("roleFilter", "failed"));
        QTRY_COMPARE(pointList->property("count").toInt(), 1);
        QVERIFY(coherence->setProperty("search", "no-such-point"));
        QTRY_COMPARE(pointList->property("count").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(coherence, "clearFilters"));
        QTRY_COMPARE(pointList->property("count").toInt(), 3);
        QVERIFY(coherence->setProperty("roleFilter", "pass"));
        QTRY_COMPARE(pointList->property("count").toInt(), 2);
        QCOMPARE(state(imports)->stats(), beforeStats);
        QVERIFY(QMetaObject::invokeMethod(coherence, "clearFilters"));
        QVERIFY(coherence->setProperty("typeFilter", "遥测"));
        QTRY_COMPARE(pointList->property("count").toInt(), 1);
        QVERIFY(coherence->setProperty("roleFilter", "pass"));
        QTRY_COMPARE(pointList->property("count").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(coherence, "clearFilters"));
        QVERIFY(coherence->setProperty("columnFilters", QVariantMap{{"0", "7"}}));
        QTRY_COMPARE(pointList->property("count").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(coherence, "clearFilters"));
        QVERIFY(coherence->setProperty("ascending", true));
        auto visiblePoints = coherence->property("filteredRows").value<QJSValue>().toVariant().toList();
        QCOMPARE(visiblePoints.first().toMap().value("point").toString(), QString("3"));
        QVERIFY(coherence->setProperty("ascending", false));
        visiblePoints = coherence->property("filteredRows").value<QJSValue>().toVariant().toList();
        QCOMPARE(visiblePoints.first().toMap().value("point").toString(), QString("20"));

        QVERIFY(QMetaObject::invokeMethod(coherence, "clearFilters"));
        QCoreApplication::processEvents();
        auto *pointDetail = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(), "btn_coherence_detail");
        QVERIFY(pointDetail); QVERIFY(QMetaObject::invokeMethod(pointDetail, "clicked"));
        auto *pointDialog = root->findChild<QObject *>("dlg_coherence_detail"); QVERIFY(pointDialog);
        QTRY_VERIFY(pointDialog->property("visible").toBool());
        const auto detailCapture = qEnvironmentVariable("PMG_QML_VALIDATION_CAPTURE");
        if (!detailCapture.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(qobject_cast<QQuickWindow *>(root)->grabWindow().save(detailCapture + ".detail.png"));
        }

        auto *pointCopy = root->findChild<QObject *>("btn_coherence_copy"); QVERIFY(pointCopy);
        QVERIFY(QMetaObject::invokeMethod(pointCopy, "clicked"));
        QVERIFY(QGuiApplication::clipboard()->text().contains("RCD Reference"));
        QVERIFY(QMetaObject::invokeMethod(pointDialog, "close"));
        auto *coherenceGrip = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(), "drag_coherence_column_0");
        QVERIFY(coherenceGrip);
        const QPoint startGrip = coherenceGrip->mapToScene(QPointF(coherenceGrip->width() / 2, coherenceGrip->height() / 2)).toPoint();
        auto *coherenceWindow = qobject_cast<QQuickWindow *>(root);
        QTest::mousePress(coherenceWindow, Qt::LeftButton, Qt::NoModifier, startGrip);
        QTest::mouseMove(coherenceWindow, startGrip + QPoint(50, 0), 30);
        QTest::mouseRelease(coherenceWindow, Qt::LeftButton, Qt::NoModifier, startGrip + QPoint(50, 0));
        QTRY_VERIFY(qAbs(coherenceGrip->parentItem()->width() - 150) < 2);
        // An invalidated batch must also dismiss any detail from that batch.
        QVERIFY(QMetaObject::invokeMethod(pointDetail, "clicked"));
        QVERIFY(pointDialog->property("visible").toBool());
        imports.refresh(); QTRY_VERIFY(!imports.busy());
        QTRY_VERIFY(!pointDialog->property("visible").toBool());
        QTRY_COMPARE(pointList->property("count").toInt(), 0);
        state(imports)->start(); QTRY_VERIFY(!state(imports)->running());
        QVERIFY(state(imports)->completed());
        state(imports)->setTab(1);
        QCoreApplication::processEvents();
        auto *filePanel = root->findChild<QObject *>("panel_filecheck"); QVERIFY(filePanel);
        auto *fileList = root->findChild<QObject *>("lsv_filecheck_results"); QVERIFY(fileList);
        const auto allChecks = state(imports)->property("fileChecks").toList();
        QTRY_COMPARE(fileList->property("count").toInt(), allChecks.size());
        auto fileRows = filePanel->property("filteredRows").value<QJSValue>().toVariant().toList();
        QCOMPARE(fileRows.first().toMap().value("level").toString(), QString("错误"));
        QVERIFY(filePanel->setProperty("sourceFilter", "引用关联"));
        QVERIFY(filePanel->setProperty("levelFilter", "错误"));
        QTRY_COMPARE(fileList->property("count").toInt(), 1);
        QVERIFY(filePanel->setProperty("search", "not-a-rule"));
        QTRY_COMPARE(fileList->property("count").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(filePanel, "clearFilters"));
        QTRY_COMPARE(fileList->property("count").toInt(), allChecks.size());
        auto *fileHeader = qobject_cast<QQuickItem *>(root->findChild<QObject *>("header_filecheck")); QVERIFY(fileHeader);
        QTest::mouseClick(qobject_cast<QQuickWindow *>(root), Qt::RightButton, Qt::NoModifier,
                          fileHeader->mapToScene(QPointF(40, 18)).toPoint());
        auto *fileMenu = root->findChild<QObject *>("menu_filecheck_columns"); QVERIFY(fileMenu);
        QTRY_VERIFY(fileMenu->property("visible").toBool());
        const auto fileWidth = filePanel->property("tableWidth").toReal();
        auto *fileColumn = root->findChild<QObject *>("menu_filecheck_column_4"); QVERIFY(fileColumn);
        QVERIFY(QMetaObject::invokeMethod(fileColumn, "triggered"));
        QCOMPARE(filePanel->property("tableWidth").toReal(), fileWidth - 155);
        QVERIFY(QMetaObject::invokeMethod(fileColumn, "triggered"));
        QCOMPARE(filePanel->property("tableWidth").toReal(), fileWidth);
        QVERIFY(QMetaObject::invokeMethod(fileMenu, "close"));
        auto *fileDetailButton = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(), "btn_filecheck_detail");
        QVERIFY(fileDetailButton); QVERIFY(QMetaObject::invokeMethod(fileDetailButton, "clicked"));
        auto *fileDialog = root->findChild<QObject *>("dlg_filecheck_detail"); QVERIFY(fileDialog);
        QTRY_VERIFY(fileDialog->property("visible").toBool());
        auto *fileCopy = root->findChild<QObject *>("btn_filecheck_copy"); QVERIFY(fileCopy);
        QVERIFY(QMetaObject::invokeMethod(fileCopy, "clicked"));
        QCOMPARE(QGuiApplication::clipboard()->text(), root->findChild<QObject *>("txt_filecheck_detail")->property("text").toString());
        QVERIFY(QMetaObject::invokeMethod(fileDialog, "close"));
        // Retain summary-table detail, copy and resize regression coverage.
        state(imports)->setTab(0);
        state(imports)->setSearch("引用关联校验");
        QCoreApplication::processEvents();
        auto *list = root->findChild<QObject *>("lsv_validation_results"); QVERIFY(list);
        QCOMPARE(list->property("count").toInt(), 1);
        auto *details = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(), "btn_validation_detail");
        QVERIFY(details); QVERIFY(QMetaObject::invokeMethod(details, "clicked"));
        auto *dialog = root->findChild<QObject *>("dlg_validation_detail"); QVERIFY(dialog);
        QVERIFY(dialog->property("visible").toBool());
        auto *copy = root->findChild<QObject *>("btn_validation_copy_detail"); QVERIFY(copy);
        auto *detailText = root->findChild<QObject *>("txt_validation_detail"); QVERIFY(detailText);
        QVERIFY(QMetaObject::invokeMethod(copy, "clicked"));
        QCOMPARE(QGuiApplication::clipboard()->text(), detailText->property("text").toString());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        auto *testWindow = qobject_cast<QQuickWindow *>(root); QVERIFY(testWindow);
        testWindow->resize(820, 600);
        auto *resultView = qobject_cast<QQuickItem *>(list); QVERIFY(resultView);
        QTRY_VERIFY(resultView->height() >= 46);
        QTRY_VERIFY(resultView->mapToScene(QPointF(0, resultView->height())).y() <= testWindow->height());
        auto *handle = findItem(testWindow->contentItem(), "drag_validation_column_0"); QVERIFY(handle);
        auto *cell = findItem(testWindow->contentItem(), "cell_validation_title"); QVERIFY(cell);
        const qreal originalWidth = cell->width();
        const QPoint grip = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2)).toPoint();
        QTest::mousePress(testWindow, Qt::LeftButton, Qt::NoModifier, grip);
        QTest::mouseMove(testWindow, grip + QPoint(60, 0), 30);
        QTest::mouseRelease(testWindow, Qt::LeftButton, Qt::NoModifier, grip + QPoint(60, 0));
        QTRY_VERIFY(qAbs(cell->width() - originalWidth - 60) < 2);
        QCOMPARE(handle->parentItem()->width(), cell->width());
        const QPoint resizedGrip = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2)).toPoint();
        QTest::mousePress(testWindow, Qt::LeftButton, Qt::NoModifier, resizedGrip);
        QTest::mouseMove(testWindow, resizedGrip - QPoint(500, 0), 30);
        QTest::mouseRelease(testWindow, Qt::LeftButton, Qt::NoModifier, resizedGrip - QPoint(500, 0));
        QTRY_COMPARE(cell->width(), 64.0);
        const QPoint resetGrip = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2)).toPoint();
        QTest::mouseDClick(testWindow, Qt::LeftButton, Qt::NoModifier, resetGrip);
        QTRY_VERIFY(qAbs(cell->width() - originalWidth) < 2);
        workflow.setTheme(2); QCoreApplication::processEvents();
        workflow.setTheme(0);
        const auto capture = qEnvironmentVariable("PMG_QML_VALIDATION_CAPTURE");
        if (!capture.isEmpty()) {
            auto *window = qobject_cast<QQuickWindow *>(root); QVERIFY(window);
            window->resize(1920, 1000); state(imports)->setOnlyIssues(false); state(imports)->setSearch(""); state(imports)->setTab(1);
            QTest::qWait(150); QVERIFY(window->grabWindow().save(capture + ".files.png"));
            state(imports)->setTab(2);
            QTest::qWait(150); QVERIFY(window->grabWindow().save(capture + ".coherence.png"));
            window->resize(820, 600); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + ".coherence.narrow.png"));
            workflow.setTheme(2); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + ".coherence.dark.png"));
            workflow.setTheme(0);
            window->resize(1920, 1000); state(imports)->setTab(0);
            QTest::qWait(150); QVERIFY(window->grabWindow().save(capture));
            window->resize(820, 600); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + ".narrow.png"));
            workflow.setTheme(2); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + ".dark.png"));
        }
        for (const auto &warning : warnings) qWarning() << warning;
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlValidationTest)
#include "qmlvalidationtest.moc"
