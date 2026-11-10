#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/communicationdiagnosticsstate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "store/configuration/channelconfigstore.h"
#include <powercomm/iec104/iec104server.h>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QTcpServer>
#include <QSignalSpy>
#include <QClipboard>

using namespace PowerComm::Iec104;
class CommunicationDiagnosticsTest : public QObject
{
    Q_OBJECT
    static bool seed(ProjectFixture &f) {
        if (!f.init()) return false;
        ProjectStore store; store.setDatabase(f.db);
        if (store.saveProjectFile(4, "1", "master.xlsx", f.master()) <= 0) return false;
        PointTableStore points; points.setDatabase(f.db);
        for (int type = 1; type <= 4; ++type)
            if (points.saveMasterPoint(1, type, QStringLiteral("point-%1").arg(type), "", type, 7, 1) <= 0) return false;
        ChannelConfigStore channels; channels.setDatabase(f.db); channels.createTables();
        return true;
    }
    static ProtocolDiagnostic tcp(quint64 session) {
        ProtocolDiagnostic d; d.sessionId = session; d.reason = DiagnosticReason::ClientTcpOpened; d.message = "TCP opened"; return d;
    }
    static FrameObservation frame(quint64 session, quint64 request) {
        FrameObservation f; f.sessionId = session; f.requestId = request;
        f.exchangeKind = ExchangeKind::GeneralInterrogation; f.exchangeId = request;
        f.rawBytes = QByteArray::fromHex("680e0000000064010600010000000014"); f.sent = true;
        f.description = describeFrame(f.rawBytes); f.observedAtUtc = QDateTime::currentDateTimeUtc(); return f;
    }
    static QQuickItem *find(QQuickItem *root, const QString &name) {
        if (root->objectName() == name) return root;
        for (auto *child : root->childItems()) if (auto *item = find(child, name)) return item;
        return nullptr;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void repositoryUsesTypedWireAddressesAndRejectsInvalidData() {
        ProjectFixture f; QVERIFY(seed(f));
        auto snapshot = CommunicationPointRepository::read(f.directory.path());
        QVERIFY2(snapshot.error.isEmpty(), qPrintable(snapshot.error)); QCOMPARE(snapshot.points.size(), 2);
        QCOMPARE(snapshot.points[0].ioa, quint32(7)); QCOMPARE(snapshot.points[1].ioa, quint32(7));
        QCOMPARE(snapshot.points[0].type, 1); QCOMPARE(snapshot.points[1].type, 2);
        QSqlQuery q(f.db); QVERIFY(q.exec("UPDATE master_point SET ioa=16777216 WHERE point_type=1"));
        snapshot = CommunicationPointRepository::read(f.directory.path()); QVERIFY(!snapshot.error.isEmpty()); QVERIFY(snapshot.points.isEmpty());
        QVERIFY(!CommunicationPointRepository::read(f.directory.filePath("absent")).error.isEmpty());
    }
    void isolatesChannelsSessionsAndResetsPendingEvidence() {
        ProjectFixture f; QVERIFY(seed(f)); CommunicationDiagnosticsState state;
        state.resetProject(f.directory.path(), "station_remote_check");
        QTRY_VERIFY(state.pointTableStatus().isEmpty());
        for (int channel = 0; channel < 4; ++channel) {
            state.startAttempt(channel, "127.0.0.1:2404"); state.observeDiagnostic(channel, tcp(1));
            state.observeFrame(channel, frame(1, 9));
        }
        auto snapshot = state.logs()->diagnosticSnapshot(); QCOMPARE(snapshot.frames.size(), 4);
        QSet<QString> correlations, sessions, channels;
        for (const auto &f : snapshot.frames) { correlations.insert(f.correlationId); sessions.insert(f.sessionId); channels.insert(f.channelId); }
        QCOMPARE(correlations.size(), 4); QCOMPARE(sessions.size(), 4); QCOMPARE(channels.size(), 4);
        state.setChannel(3); QCOMPARE(state.channel(), 3); state.setChannel(-1); QCOMPARE(state.channel(), 3);
        const auto oldSession = state.triage().value("session").toString();
        state.startAttempt(3, "127.0.0.2:2404"); state.observeFrame(3, frame(1, 9));
        QCOMPARE(state.logs()->diagnosticSnapshot().frames.size(), 4);
        state.observeDiagnostic(3, tcp(2)); state.observeFrame(3, frame(2, 9));
        snapshot = state.logs()->diagnosticSnapshot(); QCOMPARE(snapshot.frames.size(), 5);
        QVERIFY(snapshot.frames.last().sessionId != oldSession);
        state.logs()->setPaused(true); QVERIFY(state.logs()->captureSnapshot());
        state.resetProject({}, {}); QCOMPARE(state.logs()->diagnosticSnapshot().frames.size(), 0);
        QVERIFY(!state.logs()->snapshotAvailable()); QVERIFY(!state.logs()->paused());
        state.observeFrame(3, frame(2, 9)); QCOMPARE(state.logs()->diagnosticSnapshot().frames.size(), 0);
    }
    void totalInterrogationSeparatesTypesAndRetainsEvidence() {
        ProjectFixture f; QVERIFY(seed(f)); CommunicationDiagnosticsState state; Iec104Client client;
        state.resetProject(f.directory.path(), "station_remote_check"); QTRY_VERIFY(state.pointTableStatus().isEmpty());
        state.attachClient(0, &client); state.startAttempt(0, "127.0.0.1:2404");
        state.observeDiagnostic(0, tcp(1)); emit client.stateChanged(Iec104Client::Connected);
        state.interrogationSubmitted(0, 9); state.observeFrame(0, frame(1, 9));
        PointSample point; point.typeId = 1; point.ioa = 7; point.causeOfTransmission = 20;
        emit client.pointSampleReceived(point); emit client.generalInterrogationFinished(9, {});
        auto verdict = state.triage(); QCOMPARE(verdict.value("sceneKey").toString(), QString("gi-partial"));
        QCOMPARE(verdict.value("defined").toInt(), 2); QCOMPARE(verdict.value("missing").toInt(), 1);
        QVERIFY(verdict.value("missingExamples").toStringList().first().contains("遥测"));
        QVERIFY(!verdict.value("excluded").toList().isEmpty());
        QCOMPARE(verdict.value("evidence").toList().size(), 1);
        QVERIFY(state.copyMissingPoints());
        QVERIFY(QGuiApplication::clipboard()->text().contains("遥测"));
        const auto copied = QGuiApplication::clipboard()->text();
        QVERIFY(!state.copyMissingPoints("command-failed"));
        QCOMPARE(QGuiApplication::clipboard()->text(), copied);
        QVERIFY(state.evaluateScene("command-failed").value("evidence").toList().isEmpty());
        QTRY_COMPARE(state.logs()->frameTotalCount(), 1); QVERIFY(state.locateEvidence());
        QVERIFY(!state.locateEvidence("command-failed"));
        // New request does not inherit previous GI completion or received points.
        state.interrogationSubmitted(0, 10); QCOMPARE(state.triage().value("sceneKey").toString(), QString("gi-running"));
        emit client.generalInterrogationFinished(9, {}); QCOMPARE(state.triage().value("sceneKey").toString(), QString("gi-running"));
        state.manualDisconnect(); emit client.stateChanged(Iec104Client::Disconnected);
        QCOMPARE(state.triage().value("sceneKey").toString(), QString("manual-disconnect"));
    }
    void evidenceLimitsAndModeBoundaries() {
        ProjectFixture f; QVERIFY(seed(f)); CommunicationDiagnosticsState state; Iec104Client client;
        state.resetProject(f.directory.path(), "master_station_point_match"); QTRY_VERIFY(state.pointTableStatus().isEmpty());
        QCOMPARE(state.triage().value("steps").toList().size(), 3);
        for (const auto &value : state.scenes()) QVERIFY(!value.toMap().value("key").toString().startsWith("gi-"));
        state.attachClient(0, &client); state.startAttempt(0, "127.0.0.1:2404"); state.observeDiagnostic(0, tcp(1));
        emit client.stateChanged(Iec104Client::Connected);
        QCOMPARE(state.triage().value("sceneKey").toString(), QString("heartbeat"));
        QVERIFY(state.logs()->diagnosticSnapshot().frames.isEmpty()); // Viewing never sends GI.
        state.interrogationSubmitted(0, 1);
        PointSample point; point.typeId = 1; point.ioa = 7; point.test = true;
        emit client.pointSampleReceived(point); point.test = false; point.negative = true;
        emit client.pointSampleReceived(point); point.negative = false; point.typeId = 45;
        emit client.pointSampleReceived(point);
        QCOMPARE(state.triage().value("received").toInt(), 0);
        emit client.generalInterrogationFinished(1, {PowerComm::ErrorDomain::Iec104, PowerComm::ErrorCode::Timeout, "timeout", {}});
        QCOMPARE(state.triage().value("sceneKey").toString(), QString("gi-aborted"));
        auto manual = state.evaluateScene("connection-failed");
        QCOMPARE(manual.value("applicability").toString(), QString("doesNotHold"));
        QVERIFY(manual.value("missingExamples").toStringList().isEmpty());
        state.resetProject({}, {}); QVERIFY(!state.triageSupported());
    }
    void sampleCapacityDoesNotTurnRepeatedPointsIntoMissingEvidence() {
        ProjectFixture f; QVERIFY(seed(f)); CommunicationDiagnosticsState state; Iec104Client client;
        state.resetProject(f.directory.path(), "station_remote_check"); QTRY_VERIFY(state.pointTableStatus().isEmpty());
        state.attachClient(0, &client); state.startAttempt(0, "127.0.0.1:2404"); state.observeDiagnostic(0, tcp(1));
        emit client.stateChanged(Iec104Client::Connected); state.interrogationSubmitted(0, 1);
        PointSample point; point.typeId = 1;
        for (quint32 ioa = 0; ioa < 100000; ++ioa) { point.ioa = ioa; emit client.pointSampleReceived(point); }
        point.ioa = 7; emit client.pointSampleReceived(point);
        QVERIFY(!state.triage().value("boundary").toString().contains("超过诊断缓存上限"));
        QCOMPARE(state.triage().value("received").toInt(), 100000);
        point.ioa = 100000; emit client.pointSampleReceived(point);
        QVERIFY(state.triage().value("boundary").toString().contains("超过诊断缓存上限"));
        emit client.generalInterrogationFinished(1, {});
        QVERIFY(state.triage().value("sceneKey").toString() != "gi-partial");
        QCOMPARE(state.triage().value("defined").toInt(), 0);
    }
    void realClientConnectionAndInterrogation() {
        QTcpServer probe; QVERIFY(probe.listen(QHostAddress::LocalHost)); const auto port = probe.serverPort(); probe.close();
        Iec104Server server; server.setPointValue(7, 1, true, 0.0f); server.start("127.0.0.1", port, 1); QTRY_VERIFY(server.isRunning());
        ProjectFixture f; QVERIFY(seed(f)); CommunicationDiagnosticsState state; Iec104Client client;
        state.resetProject(f.directory.path(), "station_remote_check"); QTRY_VERIFY(state.pointTableStatus().isEmpty());
        state.attachClient(0, &client); client.setAutoReconnect(false); client.setAsduAddr(1);
        state.startAttempt(0, QStringLiteral("127.0.0.1:%1").arg(port)); client.connectTo("127.0.0.1", port); QTRY_VERIFY(client.isConnected());
        const auto request = client.requestGeneralInterrogation(); QVERIFY(request); state.interrogationSubmitted(0, request);
        QTRY_COMPARE(state.triage().value("sceneKey").toString(), QString("gi-partial"));
        QTRY_VERIFY(state.logs()->frameCount() >= 4); QVERIFY(state.locateEvidence());
        const auto snapshot = state.logs()->diagnosticSnapshot();
        bool fields = false; for (const auto &f : snapshot.frames) if (!f.fields.isEmpty()) fields = true; QVERIFY(fields);
        state.manualDisconnect(); client.disconnect(); QTRY_VERIFY(!client.isConnected());
        QCOMPARE(state.triage().value("sceneKey").toString(), QString("manual-disconnect"));
        const auto disconnected = state.logs()->diagnosticSnapshot();
        int disconnectEvents = 0;
        for (const auto &event : disconnected.events) {
            if (event.summary != QStringLiteral("已主动断开连接。")) continue;
            ++disconnectEvents;
            QCOMPARE(event.sessionId, snapshot.frames.last().sessionId);
            QCOMPARE(event.channelId, snapshot.frames.last().channelId);
        }
        QCOMPARE(disconnectEvents, 1);
        server.stop();
    }
    void statusEntryOpensCombinedLogAndTriage() {
        ProjectFixture f; QVERIFY(seed(f)); QVERIFY(f.importScd());
        const auto prepared = EngineeringImportTask::prepare(f.directory.path(), f.rcd(), 2);
        QVERIFY2(prepared.isValid(), qPrintable(prepared.error));
        const auto committed = EngineeringImportTask::commit(prepared.prepared, {}, {0, 0, 0, 0});
        QVERIFY2(committed.committed, qPrintable(committed.error));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network); QTRY_VERIFY(network->ready()); QTRY_VERIFY(!imports.busy());
        WorkflowState workflow; QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *shell = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(shell);
        QTRY_VERIFY(workflow.canEnter(3)); workflow.setCurrentPage(3); QTRY_COMPARE(workflow.currentPage(), 3);
        QPointer<QQuickItem> entry; QTRY_VERIFY((entry = find(shell->contentItem(), "grp_simulation_connection_104")) != nullptr);
        QTRY_VERIFY(entry->isVisible() && entry->width() > 0);
        auto *entry61850 = find(shell->contentItem(), "grp_simulation_connection_61850"); QVERIFY(entry61850);
        QVERIFY(entry->activeFocusOnTab()); QVERIFY(entry61850->activeFocusOnTab());
        auto *state = qobject_cast<CommunicationDiagnosticsState *>(network->communication()); QVERIFY(state);
        QSignalSpy opened(state, &CommunicationDiagnosticsState::openRequested);
        QTest::mouseClick(shell, Qt::LeftButton, Qt::NoModifier, entry61850->mapToScene(QPointF(entry61850->width()/2, entry61850->height()/2)).toPoint());
        auto *mmsLoader = shell->findChild<QObject *>("loader_mms_diagnostics"); QVERIFY(mmsLoader);
        QQuickWindow *mms = nullptr;
        QTRY_VERIFY((mms = qobject_cast<QQuickWindow *>(mmsLoader->property("item").value<QObject *>())) != nullptr);
        QTRY_VERIFY(mms->isVisible());
        QCOMPARE(mms->title(), QString("IEC 61850 通信诊断"));
        QCOMPARE(mms->modality(), Qt::NonModal);
        QCOMPARE(opened.count(), 0);
        QVERIFY(find(mms->contentItem(), "cmb_mms_ied"));
        QVERIFY(find(mms->contentItem(), "cmb_mms_leg"));
        QVERIFY(find(mms->contentItem(), "cmb_mms_session"));
        QVERIFY(find(mms->contentItem(), "cmb_mms_scene"));
        QVERIFY(find(mms->contentItem(), "lbl_mms_triage_headline"));
        QVERIFY(find(mms->contentItem(), "btn_mms_copy_conclusion"));
        mms->showMinimized(); QTRY_COMPARE(mms->visibility(), QWindow::Minimized);
        shell->requestActivate(); QTRY_VERIFY(shell->isActive());
        QTest::mouseClick(shell, Qt::LeftButton, Qt::NoModifier, entry61850->mapToScene(QPointF(entry61850->width()/2, entry61850->height()/2)).toPoint());
        QTRY_COMPARE(mms->visibility(), QWindow::Windowed);
        mms->close(); shell->requestActivate(); QTRY_VERIFY(shell->isActive());
        auto *sessions = find(mms->contentItem(), "pnl_network_sessions"); QVERIFY(sessions);
        QSignalSpy hiddenIeds(mms, SIGNAL(iedsChanged()));
        QSignalSpy hiddenVerdict(mms, SIGNAL(verdictChanged()));
        QSignalSpy hiddenSessionIeds(sessions, SIGNAL(iedsChanged()));
        QVERIFY(hiddenIeds.isValid()); QVERIFY(hiddenVerdict.isValid()); QVERIFY(hiddenSessionIeds.isValid());
        const auto ieds = network->ieds(); QCOMPARE(ieds.size(), 2);
        network->selectIed(ieds.first().toMap().value("name").toString(), false);
        QCoreApplication::processEvents();
        QCOMPARE(hiddenIeds.size(), 0); QCOMPARE(hiddenVerdict.size(), 0); QCOMPARE(hiddenSessionIeds.size(), 0);
        entry61850->forceActiveFocus(); QTRY_VERIFY(entry61850->hasActiveFocus());
        QTest::keyClick(shell, Qt::Key_Return); QTRY_VERIFY(mms->isVisible());
        QTRY_COMPARE(mms->property("selectedIed").toString(), ieds.last().toMap().value("name").toString());
        mms->close(); shell->requestActivate(); QTRY_VERIFY(shell->isActive());
        entry61850->forceActiveFocus(); QTest::keyClick(shell, Qt::Key_Space); QTRY_VERIFY(mms->isVisible());
        mms->close(); shell->requestActivate(); QTRY_VERIFY(shell->isActive());
        QTest::mouseClick(shell, Qt::LeftButton, Qt::NoModifier, entry->mapToScene(QPointF(entry->width()/2, entry->height()/2)).toPoint());
        QTRY_COMPARE(opened.count(), 1);
        auto *loader = shell->findChild<QObject *>("loader_communication"); QVERIFY(loader);
        QQuickWindow *logs = nullptr;
        QTRY_VERIFY((logs = qobject_cast<QQuickWindow *>(loader->property("item").value<QObject *>())) != nullptr);
        QTRY_VERIFY(logs->isVisible()); QCOMPARE(logs->title(), QString("通信日志"));
        auto *logPanel = find(logs->contentItem(), "pnl_communication_logs"); QVERIFY(logPanel);
        auto *triagePanel = find(logs->contentItem(), "pnl_communication_triage"); QVERIFY(triagePanel);
        auto *triage = find(logs->contentItem(), "pnl_104_triage"); QVERIFY(triage);
        QTRY_VERIFY(logPanel->isVisible() && triagePanel->isVisible());
        // Both imported panels and their controls must use the host palette on every theme change.
        auto *channelSelector = find(logs->contentItem(), "cmb_triage_channel"); QVERIFY(channelSelector);
        auto *selectorBackground = channelSelector->property("background").value<QQuickItem *>(); QVERIFY(selectorBackground);
        auto *surface = find(logs->contentItem(), "frm_communication_surface"); QVERIFY(surface);
        for (const int theme : {0, 1, 2, 0}) {
            workflow.setTheme(theme);
            QTRY_COMPARE(surface->property("color").value<QColor>(), shell->property("surface").value<QColor>());
            QTRY_COMPARE(logPanel->property("color").value<QColor>(), surface->property("color").value<QColor>());
            QTRY_COMPARE(triagePanel->property("color").value<QColor>(), surface->property("color").value<QColor>());
            QTRY_COMPARE(selectorBackground->property("color").value<QColor>(), surface->property("color").value<QColor>());
            QTRY_COMPARE(logPanel->property("ink").value<QColor>(), shell->property("ink").value<QColor>());
            QTRY_COMPARE(logPanel->property("ruleColor").value<QColor>(), shell->property("edge").value<QColor>());
        }
        workflow.setTheme(1);
        if (logs->property("customChrome").toBool()) {
            QVERIFY(logs->flags().testFlag(Qt::FramelessWindowHint));
            auto *titleBar = find(logs->contentItem(), "frm_window_titlebar"); QVERIFY(titleBar);
            QVERIFY(titleBar->isVisible());
            QVERIFY(logPanel->mapToScene(QPointF()).y() >= titleBar->height());
        }
        QCOMPARE(triage->window(), logs);
        QVERIFY(logPanel->mapToScene(QPointF(0, logPanel->height())).y() <= triagePanel->mapToScene(QPointF()).y());
        QVERIFY(logPanel->height() >= 250); QVERIFY(triagePanel->height() >= 300);
        QCOMPARE(logs->modality(), Qt::NonModal);
        auto *group = find(logs->contentItem(), "cmb_104_triage_group"); QVERIFY(group);
        QVERIFY(group->setProperty("currentIndex", 1));
        QVERIFY(QMetaObject::invokeMethod(group, "activated", Q_ARG(int, 1)));
        QTRY_VERIFY(triage->property("manualMode").toBool());
        auto *autoButton = find(logs->contentItem(), "btn_104_triage_auto"); QVERIFY(autoButton);
        QVERIFY(QMetaObject::invokeMethod(autoButton, "clicked"));
        QTRY_VERIFY(!triage->property("manualMode").toBool());
        state->startAttempt(0, "127.0.0.1:2404"); state->observeDiagnostic(0, tcp(1)); state->observeFrame(0, frame(1, 9));
        QTRY_VERIFY(state->logs()->eventCount() > 0); QTRY_COMPARE(state->logs()->frameCount(), 1);
        state->logs()->selectEventRow(0); state->logs()->selectFrameRow(0);
        auto *eventList = find(logs->contentItem(), "lsv_communicationlog_events"); QVERIFY(eventList);
        QTest::mouseClick(logs, Qt::LeftButton, Qt::NoModifier, eventList->mapToScene(QPointF(20, 15)).toPoint());
        QTRY_VERIFY(logPanel->property("detailsExpanded").toBool());
        QVERIFY(find(logs->contentItem(), "lsv_communicationlog_frames"));
        Iec104Client observations;
        state->attachClient(0, &observations);
        emit observations.stateChanged(Iec104Client::Connected);
        QTRY_COMPARE(triage->property("currentKey").toString(), QString("gi-running"));
        QQuickItem *evidence = nullptr;
        QTRY_VERIFY((evidence = find(logs->contentItem(), "btn_104_triage_evidence")) != nullptr);
        QVERIFY(QMetaObject::invokeMethod(evidence, "locate"));
        QTRY_COMPARE(state->logs()->selectedFrameCount(), 1);
        QCOMPARE(state->logs()->frameViewScope(), QString("related"));
        QVERIFY(triagePanel->isVisible());
        const auto oldHeight = logPanel->height();
        const QPoint handle = logPanel->mapToScene(QPointF(logPanel->width()/2, oldHeight + 5)).toPoint();
        QTest::mousePress(logs, Qt::LeftButton, Qt::NoModifier, handle);
        QTest::mouseMove(logs, handle - QPoint(0, 70), 30);
        QTest::mouseRelease(logs, Qt::LeftButton, Qt::NoModifier, handle - QPoint(0, 70));
        QTRY_VERIFY(logPanel->height() < oldHeight - 30);
        QVERIFY(triagePanel->isVisible());
        const auto capture = qEnvironmentVariable("PMG_COMMUNICATION_CAPTURE");
        const auto active = network->fields().value("activeChannel"); state->setChannel(2); QCOMPARE(network->fields().value("activeChannel"), active);
        state->setChannel(0);
        if (logs->property("customChrome").toBool()) {
            auto *closeButton = find(logs->contentItem(), "btn_window_close"); QVERIFY(closeButton);
            QTest::mouseClick(logs, Qt::LeftButton, Qt::NoModifier, closeButton->mapToScene(QPointF(closeButton->width()/2, closeButton->height()/2)).toPoint());
            QTRY_VERIFY(!logs->isVisible());
        } else logs->close();
        QVERIFY(shell->isVisible());
        workflow.setTheme(2);
        shell->requestActivate(); QTRY_VERIFY(shell->isActive());
        QVERIFY(entry);
        entry->forceActiveFocus(); QTRY_VERIFY(entry->hasActiveFocus()); QTest::keyClick(shell, Qt::Key_Return); QTRY_COMPARE(opened.count(), 2); QTRY_VERIFY(logs->isVisible());
        QTRY_COMPARE(surface->property("color").value<QColor>(), shell->property("surface").value<QColor>());
        logs->close(); shell->requestActivate(); QTRY_VERIFY(shell->isActive());
        entry->forceActiveFocus(); QTest::keyClick(shell, Qt::Key_Space); QTRY_COMPARE(opened.count(), 3); QTRY_VERIFY(logs->isVisible());
        if (!capture.isEmpty()) { QTest::qWait(150); QVERIFY(logs->grabWindow().save(capture)); }
        logs->resize(1000, 700);
        QTRY_VERIFY(!logPanel->property("sideBySide").toBool());
        QVERIFY(logPanel->isVisible() && triagePanel->isVisible());
        QVERIFY(logPanel->height() >= 250); QVERIFY(triagePanel->height() >= 300);
        auto *moreButton = find(logs->contentItem(), "btn_communicationlog_more"); QVERIFY(moreButton);
        QTRY_VERIFY(moreButton->mapToScene(QPointF(moreButton->width(), 0)).x() <= logs->width());
        QVERIFY(workflow.setProperty("theme", 2));
        if (!capture.isEmpty()) { QTest::qWait(150); QVERIFY(logs->grabWindow().save(capture + ".compact.png")); }
        mms->show(); QTRY_VERIFY(mms->isVisible());
        imports.closeProject(); QTRY_VERIFY(!logs->isVisible()); QTRY_VERIFY(!mms->isVisible());
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
    }
};
QTEST_MAIN(CommunicationDiagnosticsTest)
#include "communicationdiagnosticstest.moc"
