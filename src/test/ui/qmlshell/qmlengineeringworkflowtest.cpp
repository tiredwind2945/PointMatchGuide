#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/preacceptancestate.h"
#include "ui/qml/mappingpagestate.h"
#include "ui/qml/filecomparisonstate.h"
#include "ui/qml/validationpagestate.h"
#include "pointmatch/masterstationsimulation/core/preacceptancepolicy.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/masterstationsimulation/report/preacceptancereportbuilder.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "projectdata/mapping/mappingmaintenance.h"
#include "projectdata/compare/filedifference.h"
#include "projectdata/validate/validationtask.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "report/tablereportwriter.h"
#include "report/reportexcelwriter.h"
#include "report/reportpdfwriter.h"
#include "ui/qml/workflowstate.h"
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <xlsxcell.h>

class AcceptanceTransport final : public PointMatchTransport
{
public:
    bool connected = true;
    bool is104Connected() const override { return connected; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return false; }
    int clientCount() const override { return 0; }
    bool hasRequiredReportReceivers() const override { return false; }
    bool is61850PointReady(const QString&, int) const override { return false; }
    bool readYXValue(const QString&, bool&) const override { return false; }
    bool simulateYX(const QString&, bool, quint8, const QDateTime&) override { return false; }
    bool simulateYC(const QString&, double, quint8, const QDateTime&) override { return false; }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
};

class QmlEngineeringWorkflowTest final : public QObject
{
    Q_OBJECT
    static bool prepare(ProjectFixture& f, bool rcd = false)
    {
        if (!f.init())
            return false;
        QSqlQuery q(f.db);
        if (!q.exec("PRAGMA foreign_keys=ON")
            || !q.exec("UPDATE project SET point_match_mode='master_station_simulation'"))
            return false;
        ChannelConfigStore channel;
        channel.setDatabase(f.db);
        channel.createTables();
        PointMatchConfigStore config;
        config.setDatabase(f.db);
        config.createTables();
        MasterStationPointMatchStore master;
        master.setDatabase(f.db);
        master.createTables();
        BackendVerificationStore backend;
        backend.setDatabase(f.db);
        backend.createTables();
        SequenceForwardingStore sequence;
        sequence.setDatabase(f.db);
        sequence.createTables();
        PreAcceptanceStore pre;
        pre.setDatabase(f.db);
        if (!pre.createTables())
            return false;
        ProjectStore project;
        project.setDatabase(f.db);
        const auto path = f.master();
        if (project.saveProjectFile(4, "v1", "master.xlsx", path, 0, "master-hash") <= 0)
            return false;
        PointTableStore points;
        points.setDatabase(f.db);
        for (int t = 1; t <= 4; ++t)
            if (points.saveMasterPoint(1, t, "点" + QString::number(t), "", t, 7, 1, t == 2 ? 2 : 1) <= 0)
                return false;
        if (rcd)
        {
            if (project.saveProjectFile(2, "v1", "points.rcd", f.rcd(), 0, "rcd-hash") <= 0)
                return false;
            for (int t = 1; t <= 4; ++t)
                if (points.saveRcdPoint(
                        1, 1, 7, t, "点" + QString::number(t), "点" + QString::number(t), "", "", 0, true, "")
                    <= 0)
                    return false;
        }
        return true;
    }
    static PreAcceptanceWrite beginRequest()
    {
        PreAcceptanceWrite r;
        r.begin = true;
        r.run.startedAt = QDateTime::currentDateTimeUtc();
        r.run.operatorName = "测试员";
        r.run.endpoint = "127.0.0.1:2404/1";
        r.run.validationSummary = { "静态校验已跳过可选 RCD" };
        return r;
    }
    static PreAcceptanceEvent sample(int n = 1, int t = 1, int ioa = 7)
    {
        PreAcceptanceEvent e;
        e.sequence = n;
        e.type = t;
        e.ioa = ioa;
        e.value = "1";
        e.receivedAt = QDateTime::currentDateTimeUtc();
        return e;
    }
    static PreAcceptanceConfirmation verdict(const QString& status = "PASS")
    {
        PreAcceptanceConfirmation c;
        c.type = 1;
        c.ioa = 7;
        c.sampleSequence = 1;
        c.status = status;
        c.note = "现场核对";
        c.operatorName = "测试员";
        c.acceptedAt = QDateTime::currentDateTimeUtc();
        return c;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }
    void basisAndConfirmationBoundaries()
    {
        MasterPointRecord p;
        p.pointType = 1;
        p.ioa = 7;
        p.name = "信号";
        QVariantList files { QVariantMap { { "file_type", 4 } } };
        QVERIFY(PreAcceptancePolicy::validateBasis({ p }, files).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateBasis({ }, files).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateBasis({ p }, { }).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateBasis({ p, p }, files).isEmpty());
        auto bad = p;
        bad.ioa = 0;
        QVERIFY(!PreAcceptancePolicy::validateBasis({ bad }, files).isEmpty());
        bad = p;
        bad.pointType = 2;
        bad.ratio = 0;
        QVERIFY(!PreAcceptancePolicy::validateBasis({ bad }, files).isEmpty());
        PreAcceptanceRun run;
        run.points = { p };
        auto c = verdict();
        auto e = sample();
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run, { e }, c).isEmpty());
        e.quality = 0x80;
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { e }, c).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
        c.note.clear();
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { sample() }, c).isEmpty());
        c = verdict("FAIL");
        c.sampleSequence = 0;
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
        c.ioa = 99;
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
        c = verdict("UNTESTED");
        c.note.clear();
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
    }
    void repositoryAtomicityAuditAndFrozenReport()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        auto out = PreAcceptanceRepository::write(f.directory.path(), beginRequest());
        QVERIFY2(out.error.isEmpty(), qPrintable(out.error));
        QVERIFY(out.runId > 0);
        const int id = out.runId;
        QSqlQuery q(f.db);
        QVERIFY(q.exec("UPDATE master_point SET name='已修改'"));
        QVERIFY(!q.exec("UPDATE master_simulation_run SET points_json='[]'"));
        PreAcceptanceWrite r;
        r.runId = id;
        r.events = { sample() };
        r.confirmations = { verdict() };
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
        QVERIFY(!q.exec("DELETE FROM master_simulation_event"));
        QVERIFY(!q.exec("UPDATE master_simulation_confirmation SET status='FAIL'"));
        r.events = { sample(2) };
        auto invalid = verdict();
        invalid.ioa = 99;
        r.confirmations = { invalid };
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event").toInt(), 1);
        auto later = sample(2);
        later.value = "0";
        later.quality = 0x80;
        const auto frozen
            = PreAcceptanceReportBuilder::build("工程", out.run, { sample(), later }, { verdict() });
        QCOMPARE(frozen.rows[0].recv, QString("1"));
        QCOMPARE(frozen.rows[0].status, QString("PASS"));
        r.events = { sample(2, 1, 99) };
        r.confirmations = { };
        r.finishState = "INCOMPLETE";
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
        const auto report = PointMatchReportReader::read(f.directory.path());
        QVERIFY2(report.error.isEmpty(), qPrintable(report.error));
        QCOMPARE(report.data.total, 4);
        QCOMPARE(report.data.pass, 1);
        QCOMPARE(report.data.unexecuted, 3);
        QCOMPARE(report.data.rows[0].name, QString("点1"));
        QCOMPARE(report.data.auditRows.size(), 2);
        QVERIFY(report.data.contextNotes.contains("静态校验已跳过可选 RCD"));
        QString error;
        const auto xlsx = f.source.filePath("acceptance.xlsx");
        QVERIFY2(ReportExcelWriter::write(report.data, xlsx, &error), qPrintable(error));
        QXlsx::Document workbook(xlsx);
        QVERIFY(workbook.load());
        QVERIFY(workbook.selectSheet("人工预验收明细"));
        QCOMPARE(workbook.read(2, 1).toString(), QString("PASS"));
        QCOMPARE(workbook.read(2, 2).toString(), QString("点1"));
        QVERIFY(workbook.selectSheet("接收与命令记录"));
        QCOMPARE(workbook.dimension().lastRow(), 3);
        const auto pdf = f.source.filePath("acceptance.pdf");
        QVERIFY2(ReportPdfWriter::write(report.data, pdf, &error), qPrintable(error));
        QFile pdfFile(pdf);
        QVERIFY(pdfFile.open(QIODevice::ReadOnly));
        QVERIFY(pdfFile.read(5) == "%PDF-");
        r.events = { sample(3) };
        r.finishState.clear();
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
    }
    void incompleteRecoveryAndOptionalRcd()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        auto out = PreAcceptanceRepository::write(f.directory.path(), beginRequest());
        QVERIFY(out.error.isEmpty());
        const auto second = PreAcceptanceRepository::write(f.directory.path(), beginRequest());
        QVERIFY(second.error.isEmpty());
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run WHERE id=1").toString(),
            QString("INTERRUPTED"));
        const auto validation = ValidationTask::run(f.directory.path());
        QVERIFY2(validation.completed, qPrintable(validation.error));
        QCOMPARE(validation.snapshot.coherence.coherenceScope, CoherenceCheckScope::MasterToRcd);
        QVERIFY(validation.coherence.isEmpty());
        QVERIFY(!validation.snapshot.categories.contains("SCD"));
    }
    void masterRcdTypeAndIoaScope()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        const auto validation = ValidationTask::run(f.directory.path());
        QVERIFY2(validation.completed, qPrintable(validation.error));
        QCOMPARE(validation.coherence.size(), 4);
        for (const auto& v : validation.coherence)
            QCOMPARE(v.role, CoherenceRowResult::Status::Pass);
        QSqlQuery q(f.db);
        QVERIFY(q.exec("UPDATE rcd_point SET point_no=8 WHERE point_type=1"));
        const auto failed = ValidationTask::run(f.directory.path());
        QVERIFY2(failed.completed, qPrintable(failed.error));
        QVERIFY(failed.coherence[0].role == CoherenceRowResult::Status::Different);
        MappingStore maps;
        maps.setDatabase(f.db);
        const int mid = maps.savePointMapping(1, 0, 1, 1, 0, 0, "MANUAL");
        QVERIFY(mid > 0);
        QVERIFY(maps.setMappingManualConfirmed(mid, true, "测试员"));
        const auto confirmed = ValidationTask::run(f.directory.path());
        QVERIFY(confirmed.completed);
        QCOMPARE(confirmed.coherence[0].role, CoherenceRowResult::Status::Manual);
    }
    void mappingCreateEditResetAndRollback()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        MappingMaintenanceWrite r;
        r.rcdId = 1;
        r.masterId = 1;
        r.notes = "原备注";
        r.operatorName = "测试员";
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        auto snapshot = MappingMaintenance::read(f.directory.path());
        QVERIFY(snapshot.error.isEmpty());
        QCOMPARE(snapshot.mappings.size(), 1);
        r.expected = snapshot.mappings.first();
        r.kind = MappingMaintenanceWrite::Confirm;
        r.confirmed = true;
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r)
                .isEmpty()); // stale operator / confirmation snapshot
        r.expected = MappingMaintenance::read(f.directory.path()).mappings.first();
        r.kind = MappingMaintenanceWrite::Save;
        r.masterId = 2;
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r).isEmpty()); // type mismatch
        QSqlQuery q(f.db);
        QVERIFY(q.exec(
            "INSERT INTO point_acceptance_record(project_id,mapping_id,status,acceptance_time,acceptor_name) "
            "VALUES(1,1,'PASS','2026-10-02','测试员')"));
        QVERIFY(q.exec("UPDATE point_mapping SET check_status='PASS',test_value_recv='1'"));
        r.expected = MappingMaintenance::read(f.directory.path()).mappings.first();
        r.masterId = 0;
        r.notes = "解绑";
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QCOMPARE(f.scalar("SELECT check_status FROM point_mapping").toString(), QString("UNTESTED"));
        QCOMPARE(f.scalar("SELECT manual_confirmed FROM point_mapping").toInt(), 0);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(), 1);
        r.expected = MappingMaintenance::read(f.directory.path()).mappings.first();
        r.kind = MappingMaintenanceWrite::Reset;
        QVERIFY(q.exec("CREATE TRIGGER injected_mapping BEFORE UPDATE OF notes ON point_mapping BEGIN SELECT "
                       "RAISE(ABORT,'injected'); END"));
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QCOMPARE(f.scalar("SELECT notes FROM point_mapping").toString(), QString("解绑"));
        QVERIFY(q.exec("DROP TRIGGER injected_mapping"));
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QCOMPARE(f.scalar("SELECT mapping_status FROM point_mapping").toString(), QString("UNMAPPED"));
        r = { };
        r.rcdId = 999;
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r).isEmpty());
    }
    void fileDifferenceAndLiteralWorkbook()
    {
        FileDifference::RecordMap a { { "same", { { "类型", "点" }, { "描述", "旧" } } },
            { "deleted", { { "类型", "点" } } } };
        FileDifference::RecordMap b { { "same", { { "类型", "点" }, { "描述", "新" } } },
            { "added", { { "类型", "点" } } } };
        QVector<FileDifferenceRow> rows;
        FileDifference::computeDiff(a, b, &rows);
        QCOMPARE(rows.size(), 3);
        QVector<FileDifferenceRow> identical;
        FileDifference::computeDiff(a, a, &identical);
        QVERIFY(identical.isEmpty());
        QString error;
        FileDifference::RecordMap parsed;
        QVERIFY(!FileDifference::collectRcd("/nonexistent.rcd", &parsed, &error));
        QVERIFY(!error.isEmpty());
        ProjectFixture f;
        QVERIFY(f.init());
        QVERIFY(FileDifference::collectScd(f.scd(), &parsed, &error));
        QVERIFY(!parsed.isEmpty());
        TableReport r;
        r.title = "报表";
        r.headers = { "输入" };
        r.rows = { { "=1+1" }, { "完整隐藏行" } };
        const auto path = f.source.filePath("literal.xlsx");
        QVERIFY(TableReportWriter::write(r, path).isEmpty());
        QXlsx::Document workbook(path);
        QVERIFY(workbook.load());
        QCOMPARE(workbook.read(4, 1).toString(), QString("=1+1"));
        QVERIFY(!workbook.cellAt(4, 1)->hasFormula());
        QCOMPARE(workbook.read(5, 1).toString(), QString("完整隐藏行"));
        QFile existing(path);
        QVERIFY(existing.open(QIODevice::ReadOnly));
        const auto bytes = existing.readAll();
        existing.close();
        QVERIFY(!TableReportWriter::write(r, path).isEmpty());
        QVERIFY(existing.open(QIODevice::ReadOnly));
        QCOMPARE(existing.readAll(), bytes);
        QVERIFY(!TableReportWriter::write(r, f.source.filePath("bad.pdf")).isEmpty());
        r.headers.clear();
        QVERIFY(!TableReportWriter::write(r, f.source.filePath("empty.xlsx")).isEmpty());
    }
    void qmlPreAcceptanceConnectionPersistenceAndCloseGuard()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        AcceptanceTransport transport;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        QVERIFY(state);
        QTRY_VERIFY(state->canStart());
        QAbstractItemModelTester tester(
            state->table(), QAbstractItemModelTester::FailureReportingMode::QtTest);
        emit transport.yxReceived(7, true, 0, { });
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event").toInt(), 0);
        state->start();
        QTRY_VERIFY(state->active());
        QVERIFY(imports.pointMatchBusy());
        imports.closeProject();
        QVERIFY(imports.hasProject());
        state->select(0);
        state->confirm("PASS", "现场核对");
        QVERIFY(state->message().contains("有效接收"));
        emit transport.yxReceived(7, true, 0x80, { });
        state->confirm("PASS", "现场核对");
        QVERIFY(state->message().contains("有效接收"));
        emit transport.yxReceived(7, true, 0, { });
        QTRY_VERIFY(state->canConfirm());
        state->confirm("PASS", "现场核对");
        QTRY_COMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(), 1);
        emit transport.yxReceived(99, true, 0, { });
        transport.connected = false;
        emit transport.channelStateChanged();
        QTRY_VERIFY(!state->active());
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run").toString(), QString("INTERRUPTED"));
        const auto report = PointMatchReportReader::read(f.directory.path());
        QVERIFY2(report.error.isEmpty(), qPrintable(report.error));
        QCOMPARE(report.data.pass, 1);
        QCOMPARE(report.data.auditRows.size(), 3);
    }
    void qmlPersistenceFailureRetainsRecordsAndRetry()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        AcceptanceTransport transport;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->active());
        QSqlQuery q(f.db);
        QVERIFY(q.exec("CREATE TRIGGER fail_event BEFORE INSERT ON master_simulation_event BEGIN SELECT "
                       "RAISE(ABORT,'injected'); END"));
        emit transport.yxReceived(7, true, 0, { });
        QTRY_VERIFY(state->persistenceFailed());
        QVERIFY(state->active());
        QVERIFY(!state->canConfirm());
        QVERIFY(q.exec("DROP TRIGGER fail_event"));
        state->retrySave();
        QTRY_VERIFY(!state->active());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event").toInt(), 1);
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run").toString(), QString("INTERRUPTED"));
    }
    void qmlManualCompletionAndValidationExport()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        AcceptanceTransport transport;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        auto* validation = qobject_cast<ValidationPageState*>(imports.validation());
        QTRY_VERIFY(state->canStart());
        QTRY_VERIFY(validation->canStart());
        validation->start();
        QTRY_VERIFY(!validation->running());
        QVERIFY(validation->completed());
        validation->setTab(2);
        validation->setSearch("no rows");
        QVERIFY(validation->rows().isEmpty());
        const auto exportPath = f.source.filePath("coherence.xlsx");
        validation->exportReport(1, QUrl::fromLocalFile(exportPath));
        QTRY_VERIFY(!validation->exporting());
        QXlsx::Document workbook(exportPath);
        QVERIFY(workbook.load());
        QCOMPARE(workbook.dimension().lastRow(), 11);
        QCOMPARE(workbook.read(8, 9).toString(), QString("一致"));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->active());
        emit transport.yxReceived(7, true, 0, { });
        emit transport.ycReceived(0x4007, 2.5f, 0, { });
        state->commandObserved(3, 7, "1", true, "肯定执行确认");
        state->commandObserved(4, 7, "2", false, "执行失败");
        for (int row = 0; row < 4; ++row)
        {
            state->select(row);
            QTRY_VERIFY(state->canConfirm());
            state->confirm(row == 3 ? "FAIL" : "PASS", "现场核对");
            if (row < 3)
                QTRY_VERIFY(state->canConfirm());
        }
        state->finish();
        QTRY_VERIFY(!state->active());
        const auto report = PointMatchReportReader::read(f.directory.path());
        QVERIFY(report.error.isEmpty());
        QCOMPARE(report.data.runState, QString("COMPLETED"));
        QCOMPARE(report.data.pass, 3);
        QCOMPARE(report.data.fail, 1);
        QCOMPARE(report.data.rows[1].converted, QString("5"));
        QVERIFY(report.data.contextNotes.join("\n").contains("静态校验"));
    }
    void mappingPageRefreshAndFailedEditPreservation()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* mapping = qobject_cast<MappingPageState*>(imports.mappings());
        auto* validation = qobject_cast<ValidationPageState*>(imports.validation());
        QTRY_VERIFY(mapping->editable());
        QTRY_VERIFY(validation->canStart());
        validation->start();
        QTRY_VERIFY(!validation->running());
        QVERIFY(validation->completed());
        mapping->save(1, 0, 1, "人工维护");
        QTRY_VERIFY(!mapping->busy());
        QVERIFY(!validation->completed());
        QCOMPARE(mapping->table()->rowCount(), 1);
        mapping->select(0);
        QCOMPARE(mapping->selection().value("notes").toString(), QString("人工维护"));
        mapping->save(1, 0, 2, "错误类型");
        QTRY_VERIFY(!mapping->busy());
        QCOMPARE(mapping->selection().value("masterId").toInt(), 1);
        QVERIFY(mapping->message().contains("类型"));
        QCOMPARE(f.scalar("SELECT master_point_id FROM point_mapping").toInt(), 1);
        mapping->confirm(true);
        QTRY_VERIFY(!mapping->busy());
        QCOMPARE(f.scalar("SELECT manual_confirmed FROM point_mapping").toInt(), 1);
        mapping->select(0);
        mapping->confirm(false);
        QTRY_VERIFY(!mapping->busy());
        QCOMPARE(f.scalar("SELECT manual_confirmed FROM point_mapping").toInt(), 0);
    }
    void embeddedPanelsAndNarrowWindow()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        AcceptanceTransport transport;
        WorkflowState workflow;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties(
            { { "workflow", QVariant::fromValue(&workflow) }, { "imports", QVariant::fromValue(&imports) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* root = engine.rootObjects().first();
        auto* window = qobject_cast<QQuickWindow*>(root);
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject());
        QTRY_VERIFY(!imports.busy());
        QTRY_VERIFY(workflow.canEnter(3));
        workflow.setCurrentPage(3);
        QVERIFY(!root->findChild<QObject*>("btn_master_import"));
        QVERIFY(!root->findChild<QObject*>("btn_master_project_points"));
        auto* importButton = root->findChild<QObject*>("btn_master_data_import");
        QVERIFY(importButton);
        QVERIFY(QMetaObject::invokeMethod(importButton, "clicked"));
        QCOMPARE(workflow.currentPage(), 0);
        workflow.setCurrentPage(3);
        auto* tab = root->findChild<QObject*>("btn_master_preacceptance");
        QVERIFY(tab);
        QVERIFY(QMetaObject::invokeMethod(tab, "clicked"));
        auto* start = root->findChild<QQuickItem*>("btn_preacceptance_start");
        QVERIFY(start);
        QTRY_VERIFY(start->isVisible());
        const auto capture = qEnvironmentVariable("PMG_QML_ENGINEERING_CAPTURE");
        for (int width : { 1280, 820 })
        {
            window->resize(width, 760);
            workflow.setCurrentPage(3);
            QTest::qWait(50);
            QVERIFY(start->isVisible());
            if (!capture.isEmpty())
                QVERIFY(window->grabWindow().save(capture + QString("-pre-%1.png").arg(width)));
            workflow.setCurrentPage(1);
            QTest::qWait(30);
            for (const auto& pair :
                QVector<QPair<QString, QString>> { { "btn_mapping_maintenance", "dlg_mapping_maintenance" },
                    { "btn_file_comparison", "dlg_file_comparison" } })
            {
                auto* button = root->findChild<QObject*>(pair.first);
                auto* dialog = root->findChild<QObject*>(pair.second);
                QVERIFY(button);
                QVERIFY(dialog);
                QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
                QTRY_VERIFY(dialog->property("visible").toBool());
                QTest::qWait(50);
                QVERIFY(dialog->property("width").toReal() <= window->width());
                if (!capture.isEmpty())
                    QVERIFY(window->grabWindow().save(
                        capture + QString("-%1-%2.png").arg(pair.second).arg(width)));
                QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
            }
        }
        QCOMPARE(warnings.size(),0);
    }
    void qmlFileComparisonPathFailuresAndFullExport()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject());
        auto* state = qobject_cast<FileComparisonState*>(imports.fileComparison());
        QVERIFY(state);
        QTRY_VERIFY(!state->busy());
        const QString a = f.scd();
        QFile file(a);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto contents = file.readAll();
        file.close();
        contents.replace("IED1", "Changed");
        const QString b = f.write("版本 #2?.scd", contents);
        state->comparePaths(1, a, b);
        QTRY_VERIFY(!state->busy());
        QVERIFY2(state->canExport(), qPrintable(state->message()));
        const int count = state->table()->rowCount();
        QVERIFY(count > 0);
        state->filter("no rows");
        QCOMPARE(state->table()->rowCount(), 0);
        const QString report = f.source.filePath("difference.xlsx");
        state->exportReport(QUrl::fromLocalFile(report));
        QTRY_VERIFY(!state->busy());
        QVERIFY(QFileInfo::exists(report));
        QXlsx::Document book(report);
        QVERIFY(book.load());
        QCOMPARE(book.dimension().lastRow(), count + 7);
        state->comparePaths(1, a, "/nonexistent.scd");
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->canExport());
        QVERIFY(state->message().contains("不存在"));
        state->filter("");
        QCOMPARE(state->table()->rowCount(), count);
    }
};
QTEST_MAIN(QmlEngineeringWorkflowTest)
#include "qmlengineeringworkflowtest.moc"
