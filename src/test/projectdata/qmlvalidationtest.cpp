#include <QStandardPaths>
#include "qmlimportfixture.h"
#include "projectdata/validate/validationtask.h"
#include "ui/qml/validationpagestate.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/workflowstate.h"
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QLockFile>
#include <QSignalSpy>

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
        QVERIFY(!validation->canStart());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!imports.busy());
        QVERIFY(validation->canStart()); validation->start();
        QVERIFY(validation->running()); QVERIFY(!validation->canStart());
        validation->start(); // Duplicate request cannot replace a running job.
        QTRY_VERIFY(!validation->running()); QVERIFY(validation->completed());
        QVERIFY(validation->conclusion().contains("存在错误"));
        const auto stats = validation->stats();
        validation->setTab(2); QCOMPARE(validation->totalRows(), 3);
        validation->setOnlyIssues(true); QCOMPARE(validation->rows().size(), 1);
        validation->setSearch("not-a-reference"); QVERIFY(validation->rows().isEmpty());
        QCOMPARE(validation->stats(), stats);
        validation->setSearch("电流"); QCOMPARE(validation->rows().size(), 1);
        QVERIFY(!validation->checkedAt().isEmpty());
        imports.refresh(); QTRY_VERIFY(!imports.busy());
        QVERIFY(!validation->completed()); QVERIFY(validation->checkedAt().isEmpty());
        validation->start(); imports.closeProject();
        QTRY_VERIFY(!validation->running());
        QVERIFY(!validation->completed()); QVERIFY(validation->rows().isEmpty());
        QVERIFY(!validation->conclusion().contains("可进入"));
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
    void qmlPageInteractions()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd()); QVERIFY(importRcd(f));
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(!imports.busy());
        workflow.setCurrentPage(1);
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings.append(items); });
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *root = engine.rootObjects().first();
        auto *button = root->findChild<QObject *>("btn_validate"); QVERIFY(button);
        QVERIFY(button->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QVERIFY(!qobject_cast<QQuickWindow *>(root)->close());
        auto *exitMessage = root->findChild<QObject *>("dlg_workflow_message"); QVERIFY(exitMessage);
        QVERIFY(exitMessage->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(exitMessage, "close"));
        QTRY_VERIFY(!state(imports)->running()); QVERIFY(state(imports)->completed());
        auto *issues = root->findChild<QObject *>("btn_validation_issues"); QVERIFY(issues);
        QVERIFY(QMetaObject::invokeMethod(issues, "clicked")); QVERIFY(state(imports)->onlyIssues());
        auto *tab = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(), "btn_validation_tab_2"); QVERIFY(tab);
        QVERIFY(QMetaObject::invokeMethod(tab, "clicked")); QCOMPARE(state(imports)->tab(), 2);
        QCoreApplication::processEvents();
        auto *list = root->findChild<QObject *>("lsv_validation_results"); QVERIFY(list);
        QCOMPARE(list->property("count").toInt(), 1);
        auto *details = findItem(qobject_cast<QQuickWindow *>(root)->contentItem(), "btn_validation_detail");
        QVERIFY(details); QVERIFY(QMetaObject::invokeMethod(details, "clicked"));
        auto *dialog = root->findChild<QObject *>("dlg_validation_detail"); QVERIFY(dialog);
        QVERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        workflow.setTheme(2); QCoreApplication::processEvents();
        workflow.setTheme(0);
        const auto capture = qEnvironmentVariable("PMG_QML_VALIDATION_CAPTURE");
        if (!capture.isEmpty()) {
            auto *window = qobject_cast<QQuickWindow *>(root); QVERIFY(window);
            window->resize(1920, 1000); state(imports)->setOnlyIssues(false); state(imports)->setTab(0);
            QTest::qWait(150); QVERIFY(window->grabWindow().save(capture));
        }
        for (const auto &warning : warnings) qWarning() << warning;
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlValidationTest)
#include "qmlvalidationtest.moc"
