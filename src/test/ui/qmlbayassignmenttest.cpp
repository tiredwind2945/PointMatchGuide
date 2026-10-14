#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/bayassignmentstate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/masterstationpointmatchstate.h"
#include "ui/qml/states/preacceptancestate.h"
#include "ui/qml/states/simulationpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/stationremotecheck/store/yxbatchstore.h"
#include "pointmatch/stationremotecheck/store/yxstrategystore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/pointdata/bayrepository.h"
#include <QQmlApplicationEngine>
#include <QJsonArray>
#include <QQuickStyle>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

class BayTransport final : public PointMatchTransport
{
public:
    int writes = 0;
    quint64 next = 0;
    bool is104Connected() const override { return true; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return true; }
    int clientCount() const override { return 1; }
    bool hasRequiredReportReceivers() const override { return true; }
    bool is61850PointReady(const QString &, int) const override { return true; }
    bool readYXValue(const QString &, bool &value) const override { value = false; return true; }
    bool simulateYX(const QString &, bool, quint8, const QDateTime &) override { ++writes; return true; }
    bool simulateYC(const QString &, double, quint8, const QDateTime &) override { ++writes; return true; }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
    quint64 requestUpdate(const QString &, int, const QVariant &, const QDateTime &, quint8) override
    {
        ++writes; const auto id = ++next;
        QTimer::singleShot(0, this, [this, id] { emit updateFinished(id, UpdateResult::Updated); });
        return id;
    }
};

class QmlBayAssignmentTest final : public QObject
{
    Q_OBJECT
    template<class Store> static bool tables(const QSqlDatabase &db)
    { Store store; store.setDatabase(db); return store.createTables(); }
    static bool configure(ProjectFixture &fixture, const QString &mode)
    {
        if (!fixture.init() || !fixture.importScd()) return false;
        PointMatchConfigStore config; config.setDatabase(fixture.db); config.createTables();
        QString configError; config.load(1, &configError);
        if (!configError.isEmpty() || !fixture.db.tables().contains("point_match_config")) return false;
        if (!tables<ChannelConfigStore>(fixture.db)
            || !tables<BackendVerificationStore>(fixture.db) || !tables<YxBatchStore>(fixture.db)
            || !tables<YxStrategyStore>(fixture.db) || !tables<MasterStationPointMatchStore>(fixture.db)
            || !tables<PreAcceptanceStore>(fixture.db) || !tables<SequenceForwardingStore>(fixture.db)) return false;
        QSqlQuery query(fixture.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode);
        if (!query.exec()) return false;
        IedStore ieds; ieds.setDatabase(fixture.db); const auto scd = ieds.loadAllScdPoints();
        if (scd.size() < 2) return false;
        PointTableStore points; points.setDatabase(fixture.db);
        MappingStore maps; maps.setDatabase(fixture.db);
        for (int i = 0; i < 3; ++i) {
            const int rcd = points.saveRcdPoint(1, i + 1, 7 + i, PointType::YX,
                "RCD" + QString::number(i + 1), "", "", i < 2 ? scd[i].reference : QString("UNMAPPED"), 0, true, "");
            const int master = points.saveMasterPoint(1, 101 + i, "主站" + QString::number(i + 1), "", PointType::YX, 500 + i, 1);
            if (rcd <= 0 || master <= 0 || (i < 2 && maps.savePointMapping(1, scd[i].id, rcd, master, 0, 1, "AUTO") <= 0)) return false;
        }
        ProjectStore files; files.setDatabase(fixture.db);
        return files.saveProjectFile(2, "1", "points.rcd", fixture.rcd()) > 0
            && files.saveProjectFile(4, "1", "master.xlsx", fixture.master()) > 0;
    }
    static QVector<int> assignBays(ProjectFixture &fixture)
    {
        const auto first = BayRepository::create(fixture.directory.path(), "110kV 甲线");
        const auto second = BayRepository::create(fixture.directory.path(), "220kV 甲线");
        const auto snapshot = BayRepository::read(fixture.directory.path(), BayPointSource::Master);
        if (!first.error.isEmpty() || !second.error.isEmpty() || !snapshot.error.isEmpty() || snapshot.points.size() != 3) return {};
        if (!BayRepository::assign(fixture.directory.path(), BayPointSource::Master, {snapshot.points[0].pointId}, first.bayId).isEmpty()
            || !BayRepository::assign(fixture.directory.path(), BayPointSource::Master, {snapshot.points[1].pointId}, second.bayId).isEmpty()) return {};
        return {first.bayId, second.bayId};
    }
    static bool rowContains(QAbstractItemModel *table, const QString &text)
    {
        for (int column = 0; column < table->columnCount(); ++column)
            if (table->index(0, column).data().toString() == text) return true;
        return false;
    }
    static void modes()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("station") << QString("station_remote_check");
        QTest::newRow("master-executor") << QString("master_station_point_match");
        QTest::newRow("manual-preacceptance") << QString("master_station_simulation");
    }
private slots:
    void initTestCase()
    { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void filtersOnlyAffectDisplay_data() { modes(); }
    void filtersOnlyAffectDisplay()
    {
        QFETCH(QString, mode); ProjectFixture fixture; QVERIFY(configure(fixture, mode));
        const auto bays = assignBays(fixture); QCOMPARE(bays.size(), 2);
        BayTransport transport; ImportPageState imports(nullptr, &transport, &transport, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QObject *state = mode == "station_remote_check" ? imports.simulation()
            : mode == "master_station_point_match" ? imports.masterPointMatch() : imports.preAcceptance();
        auto *table = state->property("table").value<QAbstractItemModel *>(); QVERIFY(table);
        QTRY_COMPARE(table->rowCount(), 3);
        const auto counts = state->property("counts").toString();
        const auto statistics = state->property("statistics").toMap();
        if(mode=="station_remote_check") {
            QCOMPARE(statistics.value("total").toInt(),3);
            QCOMPARE(statistics.value("selected").toInt(),2);
        }
        QCOMPARE(state->property("bayOptions").toList().size(), 4);
        const auto name = [&](int index) { return (mode == "station_remote_check" ? QString("RCD") : QString("主站")) + QString::number(index); };
        for (int index = 0; index < 2; ++index) {
            QVERIFY(QMetaObject::invokeMethod(state, "setBayFilter", Q_ARG(int, bays[index])));
            QCOMPARE(table->rowCount(), 1); QVERIFY(rowContains(table, name(index + 1)));
            if(mode=="station_remote_check") {
                // Visible rows change; execution selection and all-point statistics remain frozen.
                QCOMPARE(state->property("statistics").toMap(),statistics);
                QVERIFY(state->property("counts").toString().startsWith(QStringLiteral("显示 1 / 3 点")));
                QCOMPARE(state->property("counts").toString().section(QStringLiteral(" · "),1),
                    counts.section(QStringLiteral(" · "),1));
            } else QCOMPARE(state->property("counts").toString(), counts);
        }
        QVERIFY(QMetaObject::invokeMethod(state, "setBayFilter", Q_ARG(int, -1)));
        QCOMPARE(table->rowCount(), 1); QVERIFY(rowContains(table, name(3))); // Includes unmapped baseline points.
        if(mode=="station_remote_check")QCOMPARE(state->property("statistics").toMap(),statistics);
        QVERIFY(QMetaObject::invokeMethod(state, "setBayFilter", Q_ARG(int, 999999)));
        QCOMPARE(state->property("selectedBay").toInt(), -1);
        QVERIFY(QMetaObject::invokeMethod(state, "setBayFilter", Q_ARG(int, 0)));
        QCOMPARE(table->rowCount(), 3); QCOMPARE(state->property("counts").toString(), counts);
    }
    void filteredMasterTaskStillFreezesFullRange()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_point_match"));
        const auto bays = assignBays(fixture); QCOMPARE(bays.size(), 2);
        BayTransport transport; ImportPageState imports(nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *task = qobject_cast<MasterStationPointMatchState *>(imports.masterPointMatch());
        auto *editor = qobject_cast<BayAssignmentState *>(imports.bays());
        QTRY_VERIFY(task->canStart() && editor->editable());
        task->setBayFilter(bays[0]); QCOMPARE(task->table()->rowCount(), 1);
        task->start(); QTRY_VERIFY(task->running()); QVERIFY(!editor->editable());
        editor->create("禁止新增"); QVERIFY(!editor->busy());
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM project_bay").toInt(), 2);
        emit transport.yxReceived(501, true, 0, {}); // Hidden point remains inside the frozen task.
        QTRY_COMPARE(transport.writes, 1);
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_station_point_match_result").toInt(), 1);
        task->stop(); QTRY_VERIFY(!task->busy());
        MasterStationPointMatchStore store; store.setDatabase(fixture.db);
        const auto run = store.loadLatestRun(1); QCOMPARE(run.points.size(), 3);
        QCOMPARE(run.basis.value("master").toArray().size(), 3);
        QCOMPARE(run.basis.value("master").toArray()[0].toObject().value("bayId").toInt(), bays[0]);
        QCOMPARE(run.basis.value("master").toArray()[1].toObject().value("bayId").toInt(), bays[1]);
    }
    void filteredManualTaskKeepsFullBasisAndCounters()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_simulation"));
        const auto bays = assignBays(fixture); QCOMPARE(bays.size(), 2);
        BayTransport transport; ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *task = qobject_cast<PreAcceptanceState *>(imports.preAcceptance()); QTRY_VERIFY(task->canStart());
        const auto counts = task->counts(); task->setBayFilter(bays[0]); QCOMPARE(task->table()->rowCount(), 1);
        QCOMPARE(task->counts(), counts); task->start(); QTRY_VERIFY(task->active());
        emit transport.yxReceived(501, true, 0, QDateTime::currentDateTimeUtc());
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM master_simulation_event WHERE kind='RECEIVE'").toInt(), 1);
        task->finish(); QTRY_VERIFY(!task->executing());
        PreAcceptanceStore store; store.setDatabase(fixture.db);
        QString error; const auto runs = store.runs(false, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error)); QCOMPARE(runs.size(), 1); QCOMPARE(runs[0].points.size(), 3);
        QCOMPARE(runs[0].points[0].bayId, bays[0]); QCOMPARE(runs[0].points[1].bayId, bays[1]);
        QCOMPARE(runs[0].points[2].bayId, 0);
    }
    void editorPreservesHiddenSelectionAndClearsOnSourceChange()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "station_remote_check"));
        const auto bays = assignBays(fixture); QCOMPARE(bays.size(), 2);
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *editor = qobject_cast<BayAssignmentState *>(imports.bays()); QTRY_VERIFY(editor->editable());
        editor->filter("RCD1"); QCOMPARE(editor->visibleCount(), 1); editor->selectVisible(true);
        QCOMPARE(editor->selectedCount(), 1);
        editor->filter("RCD2"); QCOMPARE(editor->visibleCount(), 1); editor->selectVisible(true);
        QCOMPARE(editor->selectedCount(), 2);
        QSignalSpy changed(&imports, &ImportPageState::projectChanged);
        editor->assign(bays[1]); QTRY_VERIFY(editor->editable()); QVERIFY(changed.size() > 0);
        QCOMPARE(editor->selectedCount(), 0);
        const auto snapshot = BayRepository::read(fixture.directory.path(), BayPointSource::Rcd);
        QVERIFY2(snapshot.error.isEmpty(), qPrintable(snapshot.error)); QCOMPARE(snapshot.points.size(), 3);
        QCOMPARE(snapshot.points[0].bayId, bays[1]); QCOMPARE(snapshot.points[1].bayId, bays[1]);
        QCOMPARE(snapshot.points[0].baySource, QString("RCD_EXPLICIT"));
        editor->filter(""); editor->selectVisible(true); QCOMPARE(editor->selectedCount(), 3);
        editor->setSource(2); QTRY_VERIFY(editor->editable()); QCOMPARE(editor->source(), 2);
        QCOMPARE(editor->selectedCount(), 0); QCOMPARE(editor->visibleCount(), 3);
    }
    void editorRefusesWritesWhile104IsConnected()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "station_remote_check"));
        const auto bays = assignBays(fixture); QCOMPARE(bays.size(), 2);
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *editor = qobject_cast<BayAssignmentState *>(imports.bays());
        auto *network = qobject_cast<NetworkPageState *>(imports.network());
        QTRY_VERIFY(editor->editable() && network->ready());
        editor->selectVisible(true); QCOMPARE(editor->selectedCount(), 3);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        network->setField("port104", server.serverPort()); network->setChannel(0, true, "127.0.0.1");
        network->connect104(); QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(network->channelDiagnostics().value(0).toMap().value("connected").toBool());
        QVERIFY(!editor->editable()); editor->assign(bays[1]); editor->create("禁止新增");
        QVERIFY(!editor->busy()); QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM project_bay").toInt(), 2);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM point_bay_binding WHERE rcd_point_id IS NOT NULL").toInt(), 0);
        network->disconnect104(); QTRY_VERIFY(!network->active104()); QTRY_VERIFY(editor->editable());
    }
    void stationClearSelectionIncludesHiddenTypes()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "station_remote_check"));
        const auto bays = assignBays(fixture); QCOMPARE(bays.size(), 2);
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("INSERT INTO scd_point(project_id,name,point_type,fc,reference,ied_name) VALUES(1,'电流',2,'MX','IED1LD0/MMXU1$MX$A$mag$f','IED1')"));
        const int scdId = query.lastInsertId().toInt();
        PointTableStore points; points.setDatabase(fixture.db);
        const int rcdId = points.saveRcdPoint(1, 1, 20, PointType::YC, "电流", "", "", "IED1LD0/MMXU1$MX$A$mag$f", 0, true, "");
        MappingStore maps; maps.setDatabase(fixture.db); QVERIFY(maps.savePointMapping(1, scdId, rcdId, 0, 0, 1, "AUTO") > 0);
        BayTransport transport; ImportPageState imports;
        SimulationPageState state(&imports, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(state.ready());
        state.setBayFilter(bays[0]); QCOMPARE(state.table()->rowCount(), 1);
        state.clearSelection(); QCOMPARE(state.visibleSelectionState(), int(Qt::Unchecked));
        state.setBayFilter(0); state.filter(PointType::YC, "ALL", "", false);
        QCOMPARE(state.table()->rowCount(), 1); QCOMPARE(state.visibleSelectionState(), int(Qt::Unchecked));
        state.filter(PointType::YX, "ALL", "", false); QCOMPARE(state.table()->rowCount(), 3);
        for (int row = 0; row < 3; ++row) QVERIFY(!state.table()->index(row, 0).data(Qt::UserRole).toBool());
        state.setBayFilter(bays[0]); state.selectVisible(true); QCOMPARE(state.visibleSelectionState(), int(Qt::Checked));
        state.setBayFilter(bays[1]); QCOMPARE(state.visibleSelectionState(), int(Qt::Unchecked));
        state.setBayFilter(bays[0]); QSignalSpy started(&state, &SimulationPageState::pointStarted);
        QTRY_VERIFY(state.canStart());
        state.start("", 10); QTRY_COMPARE(transport.writes, 1); QCOMPARE(started.size(), 1);
        QCOMPARE(started.first().first().toInt(), fixture.scalar("SELECT id FROM point_mapping ORDER BY id LIMIT 1").toInt());
        state.stop(); QTRY_VERIFY(!state.busy());
    }
    void bayControlsMatchMode_data() { modes(); }
    void bayControlsMatchMode()
    {
        QFETCH(QString, mode); ProjectFixture fixture; QVERIFY(configure(fixture, mode));
        BayTransport transport; ImportPageState imports(nullptr, &transport, &transport, &transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *editor = qobject_cast<BayAssignmentState *>(imports.bays()); QTRY_VERIFY(editor->editable());
        WorkflowState workflow; QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        workflow.setCurrentPage(3);
        auto *window = engine.rootObjects().first();
        if (mode == "master_station_point_match") {
            QTRY_VERIFY(window->findChild<QObject *>("page_master_station_point_match"));
            QVERIFY(!window->findChild<QObject *>("cmb_master_station_bay"));
            QVERIFY(!window->findChild<QObject *>("btn_master_station_bays"));
            QVERIFY(!window->findChild<QObject *>("dlg_master_station_bays"));
            QVERIFY(!window->findChild<QObject *>("btn_master_station_tasks"));
            QVERIFY(!window->findChild<QObject *>("dlg_master_station_tasks"));
            QVERIFY2(warnings.isEmpty(), "Master workbench emitted QML warnings; see QQmlEngine diagnostics.");
            return;
        }
        const QString name = mode == "station_remote_check" ? "dlg_simulation_bays"
            : "dlg_preacceptance_bays";
        auto *dialog = window->findChild<QObject *>(name); QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open")); QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(window->findChild<QObject *>("cmb_bay_source"));
        QVERIFY(window->findChild<QObject *>("tbv_bay_points"));
        QVERIFY(window->findChild<QObject *>("btn_bay_assign"));
        QVERIFY2(warnings.isEmpty(), "Bay dialog emitted QML warnings; see QQmlEngine diagnostics.");
        QVERIFY(QMetaObject::invokeMethod(dialog, "close")); QTRY_VERIFY(!dialog->property("visible").toBool());
    }
};

QTEST_MAIN(QmlBayAssignmentTest)
#include "qmlbayassignmenttest.moc"
