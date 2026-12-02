#include "test/projectdata/qmlimportfixture.h"
#include "test/ui/networktestfixture.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/masterstationpointmatchstate.h"
#include "ui/qml/states/networkpagestate.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"

#include <QStandardPaths>
#include <QTimer>
#include <QQuickStyle>
#include <QQmlApplicationEngine>
#include <QSignalSpy>
#include "ui/qml/states/workflowstate.h"

class TaskTransport final : public PointMatchTransport
{
public:
    bool connected = true;
    bool receiver = true, gatewayDisabled = false, accept = true;
    int writes = 0;
    QStringList updatedReferences;
    QVariantList updatedValues;
    quint64 nextRequest = 1;
    bool is104Connected() const override { return connected; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return true; }
    int clientCount() const override { return receiver ? 1 : 0; }
    bool hasRequiredReportReceivers() const override { return receiver; }
    bool is61850PointReady(const QString&, int) const override { return receiver; }
    bool readYXValue(const QString& ref, bool& value) const override
    { value = ref.startsWith("Gate.LD0.") && gatewayDisabled; return true; }
    PointMatchReadiness asyncPointReadiness(const QString& ref, int) const override
    { return ref.startsWith("Gate.LD0.") || receiver ? PointMatchReadiness::Ready : PointMatchReadiness::IedDisconnected; }
    bool simulateYX(const QString&, bool, quint8, const QDateTime&) override { return false; }
    bool simulateYC(const QString&, double, quint8, const QDateTime&) override { return false; }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
    quint64 requestUpdate(const QString& ref, int, const QVariant& value, const QDateTime&, quint8) override
    {
        ++writes;
        updatedReferences.append(ref);
        updatedValues.append(value);
        const auto request = nextRequest++;
        QTimer::singleShot(0, this, [this, request, ref, value] {
            if (ref.startsWith("Gate.LD0.")) {
                gatewayDisabled = value.toBool(); receiver = !gatewayDisabled;
                emit channelStateChanged();
            }
            emit updateFinished(request, accept ? UpdateResult::Updated : UpdateResult::Rejected);
        });
        return request;
    }
};

class QmlMasterStationTaskTest final : public QObject
{
    Q_OBJECT
    static bool configure(ProjectFixture& fixture)
    {
        if (!fixture.init() || !fixture.importScd())
            return false;
        ChannelConfigStore channels; channels.setDatabase(fixture.db); channels.createTables();
        PointMatchConfigStore config; config.setDatabase(fixture.db); config.createTables();
        BackendVerificationStore backend; backend.setDatabase(fixture.db); backend.createTables();
        SequenceForwardingStore sequence; sequence.setDatabase(fixture.db); sequence.createTables();
        MasterStationPointMatchStore tasks; tasks.setDatabase(fixture.db);
        if (!tasks.createTables())
            return false;
        QSqlQuery query(fixture.db);
        if (!query.exec("UPDATE project SET point_match_mode='master_station_point_match'"))
            return false;
        IedStore ieds; ieds.setDatabase(fixture.db);
        const auto scd = ieds.loadAllScdPoints();
        if (scd.size() < 2)
            return false;
        PointTableStore points; points.setDatabase(fixture.db);
        MappingStore maps; maps.setDatabase(fixture.db);
        for (int index = 0; index < 2; ++index) {
            const int type = index + 1;
            query.prepare("UPDATE scd_point SET point_type=? WHERE id=?");
            query.addBindValue(type); query.addBindValue(scd[index].id);
            if (!query.exec())
                return false;
            const int rcd = points.saveRcdPoint(1, 1, 7 + index, type,
                QStringLiteral("RCD%1").arg(type), "", "", scd[index].reference, 0, true, "");
            const int master = points.saveMasterPoint(1, 101 + index, QStringLiteral("主站%1").arg(type),
                "", type, 500 + index, 1);
            if (rcd <= 0 || master <= 0 || maps.savePointMapping(1, scd[index].id, rcd, master, 0, 1, "AUTO") <= 0)
                return false;
        }
        ProjectStore files; files.setDatabase(fixture.db);
        return files.saveProjectFile(2, "1", "points.rcd", fixture.rcd()) > 0
            && files.saveProjectFile(4, "1", "master.xlsx", fixture.master()) > 0;
    }
    static MasterStationPointMatchState* state(ImportPageState& imports)
    { return qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch()); }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
    }
    void scopeIsFrozenAndSearchDoesNotChangeExecution()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport;
        ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* task = state(imports);
        QTRY_VERIFY(task->canStart());
        task->configureTask(PointType::YX, 500, 500);
        task->filter(PointType::YC, "主站2", false);
        task->start();
        QTRY_VERIFY(task->running());
        task->configureTask(PointType::YC, 0, 0);
        QCOMPARE(task->taskType(), PointType::YX);
        emit transport.ycReceived(0x4000 + 501, 7, 0, {});
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 1);
        QCOMPARE(transport.writes, 0);
        QCOMPARE(fixture.scalar("SELECT status FROM master_station_point_match_result").toString(), QString("OUT_OF_SCOPE"));
        task->filter(PointType::YC, "", true);
        QCOMPARE(task->table()->rowCount(), 0);
        emit transport.yxReceived(500, true, 0, {});
        QTRY_COMPARE(transport.writes, 1);
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 2);
        task->stop(); QTRY_VERIFY(!task->busy());
        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto run = store.loadLatestRun(1);
        QCOMPARE(run.points.size(), 1);
        QCOMPARE(run.state, QString("COMPLETED"));
        QVERIFY(!run.taskId.isEmpty()); QVERIFY(!run.basis.isEmpty());
        QVERIFY(task->resumableRuns().isEmpty());
        const auto report = PointMatchReportReader::read(fixture.directory.path());
        QVERIFY2(report.error.isEmpty(), qPrintable(report.error));
        QCOMPARE(report.data.total, 1); QCOMPARE(report.data.pass, 1);
        QCOMPARE(report.data.rows.size(), 1);
    }
    void interruptedTaskContinuesOriginalRunWithoutReplay()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport;
        ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* task = state(imports); QTRY_VERIFY(task->canStart());
        task->start(); QTRY_VERIFY(task->running());
        emit transport.yxReceived(500, true, 0, {});
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 1);
        transport.connected = false; emit transport.channelStateChanged();
        QTRY_VERIFY(!task->busy());
        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto original = store.loadLatestRun(1);
        QCOMPARE(original.state, QString("INTERRUPTED"));
        QCOMPARE(original.lastSequence, quint64(1));
        const auto firstReport = PointMatchReportReader::read(fixture.directory.path());
        QCOMPARE(firstReport.data.total, 2); QCOMPARE(firstReport.data.unexecuted, 1);
        transport.connected = true; emit transport.channelStateChanged();
        QVERIFY(!task->running());
        QVERIFY(task->message().contains(QStringLiteral("104 已恢复")));
        QVERIFY(task->message().contains(QStringLiteral("与主站确认")));
        QCOMPARE(transport.writes, 1);
        QTRY_VERIFY(task->canResume());
        task->resumeTask(original.id); QTRY_VERIFY(task->running());
        QCOMPARE(transport.writes, 1);
        QCOMPARE(task->counts(), QStringLiteral("已收到点数 1/2 · 点值接收 1 次"));
        emit transport.ycReceived(0x4000 + 501, 9.99f, 0, {});
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 2);
        task->stop(); QTRY_VERIFY(!task->busy());
        const auto resumed = store.loadLatestRun(1);
        QCOMPARE(task->counts(), QStringLiteral("已收到点数 2/2 · 点值接收 2 次"));
        QCOMPARE(resumed.id, original.id); QCOMPARE(resumed.taskId, original.taskId);
        QCOMPARE(resumed.operatorName, original.operatorName);
        QCOMPARE(resumed.lastSequence, quint64(2)); QCOMPARE(resumed.state, QString("COMPLETED"));
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_run").toInt(), 1);
        const auto results = store.loadResults(original.id);
        QCOMPARE(results.size(), 2); QCOMPARE(results[0].sequence, quint64(1)); QCOMPARE(results[1].sequence, quint64(2));
        bool resumedEvent = false;
        for (const auto& event : store.loadEvents(original.id)) resumedEvent |= event.action == "RESUME";
        QVERIFY(resumedEvent);
    }
    void pausedSampleRequiresExplicitReliableRetry()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport; ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* task = state(imports); QTRY_VERIFY(task->canStart());
        task->configureTask(PointType::YX, 0, 0); task->filter(PointType::YX, "", false);
        task->start(); QTRY_VERIFY(task->running()); task->pause();
        emit transport.yxReceived(500, true, 0, {});
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 1);
        QCOMPARE(transport.writes, 0); QVERIFY(!task->canRetryPoint(0));
        task->pause(); QTRY_VERIFY(task->canRetryPoint(0));
        QCOMPARE(transport.writes, 0);
        task->retryPoint(0);
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 2);
        QCOMPARE(transport.writes, 1);
        task->stop(); QTRY_VERIFY(!task->busy());
        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto run = store.loadLatestRun(1);
        const auto results = store.loadResults(run.id);
        QCOMPARE(results[0].status, QString("PAUSED")); QCOMPARE(results[1].status, QString("UPDATED"));
        QCOMPARE(results[1].retryOfSequence, results[0].sequence);
        QCOMPARE(run.state, QString("COMPLETED"));
        QSet<QString> actions;
        for (const auto& event : store.loadEvents(run.id)) actions.insert(event.action);
        QVERIFY(actions.contains("PAUSE")); QVERIFY(actions.contains("CONTINUE")); QVERIFY(actions.contains("RETRY"));
    }
    void engineeringChangeRejectsOriginalTaskResume()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport; ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* task = state(imports); QTRY_VERIFY(task->canStart());
        task->start(); QTRY_VERIFY(task->running());
        task->stop(); QTRY_VERIFY(!task->busy());
        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto run = store.loadLatestRun(1); QCOMPARE(run.state, QString("INCOMPLETE"));
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE master_point SET name='新版本点名' WHERE point_type=1"));
        task->reload(); QTRY_VERIFY(task->canResume());
        task->resumeTask(run.id); QTRY_VERIFY(!task->busy());
        QVERIFY(!task->persistenceFailed()); QCOMPARE(transport.writes, 0);
        QVERIFY(task->message().contains(QStringLiteral("依据")));
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_run").toInt(), 1);
        const auto report = PointMatchReportReader::read(fixture.directory.path(), run.id);
        QVERIFY2(report.error.isEmpty(), qPrintable(report.error));
        QCOMPARE(report.data.total, 2); QCOMPARE(report.data.unexecuted, 2);
        QVERIFY(report.data.rows[0].name != QString("新版本点名"));
    }
    void channelSaveRefreshesNewTaskBasis_data()
    {
        QTest::addColumn<bool>("serverSection");
        QTest::newRow("104") << false;
        QTest::newRow("61850") << true;
    }
    void channelSaveRefreshesNewTaskBasis()
    {
        QFETCH(bool, serverSection);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10),ip_b='198.51.100.'||(id+10)"));
        TaskTransport transport;
        ImportPageState imports(nullptr, &transport, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *task = state(imports);
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        QTRY_VERIFY(task->canStart()); QTRY_VERIFY(network->ready());
        if (serverSection) {
            network->setField("netcard", "test61850");
            for (const auto &entry : network->devices()) {
                const auto row = entry.toMap();
                if (row.value("role") == "remote")
                    network->setDeviceField(row.value("id").toString(), "ip", "192.0.2.21");
            }
            network->startServer();
        } else {
            network->setField("netcard", "test104");
            network->setDeviceField(network->devices().first().toMap().value("id").toString(), "ip104", "127.0.0.1");
            network->setField("port104", 25004);
            network->connect104();
        }
        QVERIFY2(network->busy(), qPrintable(network->message()));
        QTRY_VERIFY(!network->busy());
        if (serverSection) {
            QVERIFY2(!network->preview().isEmpty(), qPrintable(network->message()));
            network->confirmNetwork(false);
        }
        QTRY_VERIFY(task->canStart());
        task->start();
        QTRY_VERIFY2(task->running(), qPrintable(task->message()));
        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto run = store.loadLatestRun(1);
        if (serverSection)
            QCOMPARE(run.basis.value("61850").toObject().value("ipA").toString(), QString("192.0.2.10"));
        else
            QCOMPARE(run.basis.value("104").toObject().value("port").toInt(), 25004);
        task->stop(); QTRY_VERIFY(!task->busy());
    }
    void savedReceiveOffsetIsUsedByTask()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport;
        ImportPageState imports(nullptr, &transport, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *task = state(imports);
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        QTRY_VERIFY(task->canStart()); QTRY_VERIFY(network->ready());

        QSignalSpy saved(network, &NetworkPageState::configurationSaved);
        network->setField("netcard", "test104");
        network->setDeviceField(network->devices().first().toMap().value("id").toString(), "ip104", "127.0.0.1");
        network->setField("receiveIoaOffset", 1);
        network->connect104();
        QTRY_COMPARE(saved.size(), 1);
        QTRY_VERIFY(!network->busy());
        QTRY_VERIFY(task->canStart());
        ChannelConfigStore channels; channels.setDatabase(fixture.db);
        QCOMPARE(channels.loadIec104Config(1).receiveIoaOffset, 1);

        task->start(); QTRY_VERIFY2(task->running(), qPrintable(task->message()));
        emit transport.masterStationYxReceived(499, true, 0, {}, {});
        emit transport.masterStationYcReceived(0x4000 + 500, 8.5f, 0, {}, {});
        QTRY_COMPARE(transport.writes, 2);
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result WHERE status='UPDATED'").toInt(), 2);
        task->stop(); QTRY_VERIFY(!task->busy());

        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto run = store.loadLatestRun(1);
        QCOMPARE(run.basis.value("104").toObject().value("receiveIoaOffset").toInt(), 1);
        const auto results = store.loadResults(run.id);
        QCOMPARE(results.size(), 2);
        QCOMPARE(results[0].ioa, quint32(500));
        QCOMPARE(results[1].ioa, quint32(0x4000 + 501));
        QCOMPARE(results[0].status, QString("UPDATED"));
        QCOMPARE(results[1].status, QString("UPDATED"));
        QCOMPARE(transport.updatedReferences, QStringList({results[0].reference, results[1].reference}));
        QCOMPARE(transport.updatedValues[0].toBool(), true);
        QCOMPARE(transport.updatedValues[1].toDouble(), 8.5);
    }
    void unrelatedExternalChangeStillRejectsNewTask()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport; ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *task = state(imports); QTRY_VERIFY(task->canStart());
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE master_point SET name='外部变更点名' WHERE point_type=1"));
        task->start(); QTRY_VERIFY(!task->busy());
        QVERIFY(!task->running()); QVERIFY(task->message().contains(QStringLiteral("依据")));
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_run").toInt(), 0);
    }
    void importedGateMappingCanExecute()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        PointTableStore points; points.setDatabase(fixture.db);
        MappingStore maps; maps.setDatabase(fixture.db);
        const auto rcd = points.saveRcdPoint(1, 3, 55, PointType::YX, "IED1通信", "", "",
            "Gate.LD0.IED1.netErr", 0, true, "");
        const auto master = points.saveMasterPoint(1, 55, "IED1通信", "", PointType::YX, 550, 1);
        QVERIFY(rcd > 0 && master > 0);
        QVERIFY(maps.savePointMapping(1, 0, rcd, master, 0, 0, "UNMAPPED") > 0);
        const auto missingRcd = points.saveRcdPoint(1, 4, 56, PointType::YX, "未知通信", "", "",
            "Gate.LD0.MISSING.netErr", 0, true, "");
        const auto missingMaster = points.saveMasterPoint(1, 56, "未知通信", "", PointType::YX, 551, 1);
        QVERIFY(missingRcd > 0 && missingMaster > 0);
        QVERIFY(maps.savePointMapping(1, 0, missingRcd, missingMaster, 0, 0, "UNMAPPED") > 0);
        TaskTransport transport; ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *task = state(imports); QTRY_VERIFY(task->canStart());
        task->filter(PointType::YX, "未知通信", false);
        QCOMPARE(task->table()->rowCount(), 1);
        const auto blockedExplanation = task->table()->data(task->table()->index(0, 11)).toString();
        QVERIFY(blockedExplanation.contains("MISSING A网"));
        QVERIFY(blockedExplanation.contains("缺少 SCD 关联"));
        task->filter(PointType::YX, "IED1通信", false);
        QCOMPARE(task->table()->rowCount(), 1);
        const auto explanation = task->table()->data(task->table()->index(0, 11)).toString();
        QVERIFY(explanation.contains("IED1 A网"));
        QVERIFY(explanation.contains("合位中断，分位恢复"));
        task->configureTask(PointType::YX, 550, 550);
        task->start(); QTRY_VERIFY(task->running());
        emit transport.yxReceived(550, true, 0, {});
        QTRY_COMPARE(transport.writes, 1);
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result WHERE status='UPDATED'").toInt(), 1);
        QVERIFY(task->table()->data(task->table()->index(0, 11)).toString().contains("合位中断，分位恢复"));
        QVERIFY(transport.gatewayDisabled);
        task->stop(); QTRY_VERIFY(!task->busy());
    }
    void completedGateTaskCanStartExplicitRecoveryTask()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        PointTableStore points; points.setDatabase(fixture.db);
        QVERIFY(points.saveRcdPoint(1, 3, 55, PointType::YX, "IED1 A网中断", "", "",
            "Gate.LD0.IED1.netAErr", 0, true, "") > 0);
        QVERIFY(points.saveMasterPoint(1, 55, "IED1 A网中断", "", PointType::YX, 550, 1) > 0);
        TaskTransport transport; ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* task = state(imports); QTRY_VERIFY(task->canStart());
        task->configureTask(PointType::YX, 550, 550);
        task->start(); QTRY_VERIFY(task->running());
        emit transport.yxReceived(550, true, 0, {});
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 1);
        QVERIFY(!transport.receiver); QVERIFY(task->running());
        task->stop(); QTRY_VERIFY(!task->busy());
        QCOMPARE(fixture.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("COMPLETED"));
        task->configureTask(PointType::YC, 0, 0);
        QVERIFY(!task->canStart());
        task->configureTask(PointType::YX, 550, 550);
        QTRY_VERIFY(task->canStart());
        task->start(); QTRY_VERIFY(task->running());
        emit transport.yxReceived(550, false, 0, {});
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 2);
        QVERIFY(transport.receiver); QVERIFY(!transport.gatewayDisabled);
        task->stop(); QTRY_VERIFY(!task->busy());
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_run").toInt(), 2);
    }
    void workbenchStartsFullScopeWithoutTaskManagement()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport; ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* task = state(imports); QTRY_VERIFY(task->canStart());
        WorkflowState workflow;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
                                    {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        workflow.setCurrentPage(3);
        auto* window = engine.rootObjects().first();
        QTRY_VERIFY(window->findChild<QObject*>("page_master_station_point_match"));
        QVERIFY(!window->findChild<QObject*>("btn_master_station_tasks"));
        QVERIFY(!window->findChild<QObject*>("dlg_master_station_tasks"));
        QVERIFY(!window->findChild<QObject*>("dlg_master_station_resume_confirm"));
        QCOMPARE(task->taskType(), 0); QCOMPARE(task->firstIoa(), 0); QCOMPARE(task->lastIoa(), 0);
        QCOMPARE(task->table()->rowCount(), 1); // Only YX is displayed; both types remain in execution scope.
        auto* start = window->findChild<QObject*>("btn_master_station_start");
        auto* stop = window->findChild<QObject*>("btn_master_station_stop");
        QVERIFY(start && stop); QVERIFY(start->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(start, "clicked")); QTRY_VERIFY(task->running());
        emit transport.yxReceived(500, true, 0, {});
        emit transport.ycReceived(0x4000 + 501, 8.5f, 0, {});
        QTRY_COMPARE(transport.writes, 2);
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 2);
        QVERIFY(QMetaObject::invokeMethod(stop, "clicked")); QTRY_VERIFY(!task->busy());
        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto run = store.loadLatestRun(1);
        QCOMPARE(run.points.size(), 2); QCOMPARE(run.state, QString("COMPLETED"));
        const auto report = PointMatchReportReader::read(fixture.directory.path());
        QVERIFY2(report.error.isEmpty(), qPrintable(report.error));
        QCOMPARE(report.data.total, 2); QCOMPARE(report.data.pass, 2);
        QCOMPARE(warnings.size(), 0);
    }
    void retryIdentitySurvivesLiveFilterRowRemoval()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        TaskTransport transport; transport.accept = false;
        ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* task = state(imports); QTRY_VERIFY(task->canStart());
        task->filter(0, "", true); task->start(); QTRY_VERIFY(task->running());
        emit transport.yxReceived(500, true, 0, {});
        emit transport.ycReceived(0x4000 + 501, 8.5f, 0, {});
        QTRY_COMPARE(task->table()->rowCount(), 2);
        const int selected = task->masterPointIdAtRow(0);
        QTRY_VERIFY(task->canRetryMasterPoint(selected));
        transport.accept = true;
        emit transport.yxReceived(500, false, 0, {});
        QTRY_COMPARE(task->table()->rowCount(), 1);
        const int remaining = task->masterPointIdAtRow(0);
        QVERIFY(remaining != selected);
        QTRY_VERIFY(task->canRetryMasterPoint(remaining));
        QVERIFY(!task->canRetryMasterPoint(selected));
        task->retryMasterPoint(selected);
        QCOMPARE(transport.writes, 3);
        task->retryMasterPoint(remaining);
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 4);
        QCOMPARE(transport.writes, 4);
        task->stop(); QTRY_VERIFY(!task->busy());
    }
};

QTEST_MAIN(QmlMasterStationTaskTest)
#include "qmlmasterstationtasktest.moc"
