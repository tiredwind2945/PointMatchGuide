#include "test/projectdata/qmlimportfixture.h"
#include "test/ui/networktestfixture.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/context/workflowprerequisites.h"
#include "pointmatch/common/core/projectmode.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/channelconfigrepository.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QStyleHints>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QThread>
#include <cstdio>

class QmlServiceStartupNavigationTest final : public QObject
{
    Q_OBJECT
    static QString peerAddress(int host)
    {
        const auto address = QHostAddress(NetworkTestFixture::localAddress()).toIPv4Address();
        quint32 candidate = (address & 0xffff0000u) | (0xe000u + quint32(host));
        if (candidate == address) candidate += 16;
        return QHostAddress(candidate).toString();
    }
    static QVector<NetworkInterfaceInfo> interfaces()
    {
        NetworkInterfaceInfo card;
        card.name = "test104"; card.ip = NetworkTestFixture::localAddress(); card.netmask = "255.255.0.0";
        return {card};
    }
    static void configureCard(NetworkPageState *network)
    {
        if (network->serverSupported()) network->setField("netcard", "test104");
        else if (network->channel104Supported()) network->setField("clientCard", "test104");
    }
    static void setChannel(NetworkPageState *network, int index, bool enabled, const QString &ip)
    {
        for (const auto &entry : network->devices()) {
            const auto row = entry.toMap();
            if (row.value("channelIndex").toInt() != index) continue;
            const auto id = row.value("id").toString();
            network->setDeviceField(id, "ip104", ip);
            network->setDeviceField(id, "enabled", enabled);
            return;
        }
    }
    static void setReceiver(NetworkPageState *network, int index, const QString &ip)
    {
        for (const auto &entry : network->devices()) {
            const auto row = entry.toMap();
            if (row.value("receiverIndex").toInt() == index) {
                network->setDeviceField(row.value("id").toString(), "ip", ip); return;
            }
        }
    }
    static ImportPageState::NetworkFactory factory()
    {
        return [](ImportPageState *imports) {
            return new NetworkPageState(imports, [] { return ManagedNetworkRecoverySnapshot{}; },
                [](QProcess *process, const QString &) { process->start("/bin/true", {}); }, interfaces);
        };
    }
    static bool initialize(ProjectFixture &f, const QString &mode, bool withPoints = true)
    {
        if (!f.init()) return false;
        ChannelConfigStore channels; channels.setDatabase(f.db); channels.createTables();
        PointMatchConfigStore config; config.setDatabase(f.db); config.createTables();
        BackendVerificationStore backend; backend.setDatabase(f.db); backend.createTables();
        MasterStationPointMatchStore master; master.setDatabase(f.db); master.createTables();
        SequenceForwardingStore sequence; sequence.setDatabase(f.db); sequence.createTables();
        PreAcceptanceStore pre; pre.setDatabase(f.db); if (!pre.createTables()) return false;
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); if (!query.exec()) return false;
        const auto scd = f.write("startup.scd", R"(<SCL><IED name="IED1"><AccessPoint name="S1"><Server>
<LDevice inst="LD0"><LN0 lnClass="LLN0" inst="" lnType="ln0">
<DataSet name="ds"><FCDA ldInst="LD0" lnClass="LLN0" doName="Ind" daName="stVal" fc="ST"/></DataSet>
<ReportControl name="report" buffered="false" datSet="ds" confRev="1" bufTime="0" intgPd="0">
<TrgOps dchg="true" gi="true"/><OptFields seqNum="true" reasonCode="true" dataSet="true" dataRef="true"/>
<RptEnabled max="1"/></ReportControl></LN0></LDevice></Server></AccessPoint></IED>
<DataTypeTemplates><LNodeType id="ln0" lnClass="LLN0"><DO name="Ind" type="sps"/></LNodeType>
<DOType id="sps" cdc="SPS"><DA name="stVal" bType="BOOLEAN" fc="ST" dchg="true"/>
<DA name="q" bType="Quality" fc="ST"/><DA name="t" bType="Timestamp" fc="ST"/>
</DOType></DataTypeTemplates></SCL>)");
        const auto preview = EngineeringImportTask::prepare(f.directory.path(), scd, 1);
        if (!preview.isValid() || !EngineeringImportTask::commit(preview.prepared, {0}, {}).committed
            || !query.exec(QString("UPDATE ied SET ip='%1'").arg(peerAddress(1)))) return false;
        ProjectStore files; files.setDatabase(f.db);
        if (!withPoints) return files.saveProjectFile(4, "1", "master.xlsx", f.master()) > 0;
        PointTableStore points; points.setDatabase(f.db);
        IedStore ieds; ieds.setDatabase(f.db);
        MappingStore mappings; mappings.setDatabase(f.db);
        const auto scdPoints = ieds.loadAllScdPoints();
        if (scdPoints.isEmpty()) return false;
        const auto point = scdPoints.first();
        const int rcd = points.saveRcdPoint(1, 1, 7, 1, "signal", "", "", point.reference, 0, true, "");
        const int masterPoint = points.saveMasterPoint(1, 1, "signal", "", 1, 7, 1);
        return rcd > 0 && masterPoint > 0
            && files.saveProjectFile(2, "1", "points.rcd", f.rcd()) > 0
            && files.saveProjectFile(4, "1", "master.xlsx", f.master()) > 0
            && mappings.savePointMapping(1, point.id, rcd, masterPoint, 0, 1, "AUTO") > 0;
    }
    static QQuickItem *find(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name) return root;
        for (auto *child : root->childItems()) if (auto *item = find(child, name)) return item;
        return nullptr;
    }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
    }
    void singleStartupNavigation()
    {
        WorkflowPrerequisites prerequisites;
        prerequisites.hasProject = true;
        prerequisites.mode = ProjectMode::kStationRemoteCheck;
        prerequisites.fileTypes = {1, 2, 4};
        WorkflowState workflow; workflow.setNavigation(prerequisites.navigation());
        QSignalSpy completed(&workflow, &WorkflowState::simulationNavigationCompleted);
        QSignalSpy blocked(&workflow, &WorkflowState::simulationNavigationBlocked);
        workflow.setCurrentPage(2);
        workflow.completeServiceStartup(); QCOMPARE(workflow.currentPage(), 2);
        workflow.beginServiceStartup(); workflow.completeServiceStartup();
        QCOMPARE(workflow.currentPage(), 3); QCOMPARE(completed.size(), 1);
        workflow.setCurrentPage(2); workflow.completeServiceStartup();
        QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 1);
        workflow.beginServiceStartup(); workflow.cancelServiceStartup(); workflow.completeServiceStartup();
        QCOMPARE(workflow.currentPage(), 2);
        workflow.beginServiceStartup(); workflow.setCurrentPage(0); workflow.setCurrentPage(2);
        workflow.completeServiceStartup(); QCOMPARE(workflow.currentPage(), 2);
        workflow.setCurrentPage(0); workflow.beginServiceStartup(); workflow.setCurrentPage(2);
        workflow.completeServiceStartup(); QCOMPARE(workflow.currentPage(), 2);
        auto blockedNavigation = prerequisites.navigation();
        auto simulationStep = blockedNavigation.at(3).toMap();
        simulationStep["available"] = false; simulationStep["reason"] = QStringLiteral("测试阻断");
        blockedNavigation[3] = simulationStep; workflow.setNavigation(blockedNavigation);
        workflow.beginServiceStartup(); workflow.completeServiceStartup();
        QCOMPARE(workflow.currentPage(), 2); QCOMPARE(blocked.size(), 1);
        QCOMPARE(blocked.first().first().toString(), workflow.blockedReason(3));
        workflow.setNavigation(prerequisites.navigation());
        workflow.completeServiceStartup(); QCOMPARE(workflow.currentPage(), 2);
        workflow.beginServiceStartup(); workflow.completeServiceStartup();
        QCOMPARE(workflow.currentPage(), 3); QCOMPARE(completed.size(), 2);
    }
    void unknownModeCannotStartNavigation()
    {
        ProjectFixture f; QVERIFY(initialize(f, "unknown_mode", false));
        ImportPageState imports;
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        QVERIFY(!network->servicesReady());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network->ready());
        QVERIFY(!network->servicesReady());
        QSignalSpy started(network, &NetworkPageState::serviceStartupStarted);
        QSignalSpy aborted(network, &NetworkPageState::serviceStartupAborted);
        network->connect104(); network->startServer();
        QCOMPARE(started.size(), 0); QCOMPARE(aborted.size(), 2); QVERIFY(!network->servicesReady());
    }
    void qml104Navigation_data()
    {
        QTest::addColumn<QString>("scenario");
        for (const auto *scenario : {"success", "missing-data", "leave-return", "stop", "partial-failure", "save-failure", "start-on-import"})
            QTest::newRow(scenario) << QString::fromLatin1(scenario);
    }
    void qml104Navigation()
    {
        QFETCH(QString, scenario);
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kMasterStationSimulation, scenario != "missing-data"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, factory()); WorkflowState workflow;
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        QTRY_VERIFY(network->ready() && !network->parametersFrozen()); configureCard(network);
        QTRY_VERIFY(workflow.canEnter(3));
        if (scenario == "missing-data") QVERIFY(!imports.preAcceptance()->property("canStart").toBool());
        workflow.setCurrentPage(scenario == "start-on-import" ? 0 : 2);
        network->setField("port104", server.serverPort()); network->addDevice("remote");
        setChannel(network, 0, true, "127.0.0.1"); setChannel(network, 1, true, "127.0.0.2");
        QSignalSpy completed(&workflow, &WorkflowState::simulationNavigationCompleted);
        QSignalSpy blocked(&workflow, &WorkflowState::simulationNavigationBlocked);
        QSignalSpy aborted(network, &NetworkPageState::serviceStartupAborted);
        if (scenario == "save-failure") {
            QSqlQuery query(f.db);
            QVERIFY(query.exec("CREATE TRIGGER reject_startup BEFORE INSERT ON iec104_config BEGIN SELECT RAISE(ABORT,'startup save failure'); END"));
        }
        network->connect104(); QVERIFY2(network->busy(), qPrintable(network->clientMessage())); QVERIFY(!network->servicesReady());
        QTRY_VERIFY(!network->busy());
        if (scenario == "save-failure") {
            QVERIFY(network->clientMessage().contains("startup save failure"));
            QVERIFY(!aborted.isEmpty()); QVERIFY(!server.hasPendingConnections());
            QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 0);
            return;
        }
        QList<QTcpSocket *> peers;
        QTRY_VERIFY(([&] { while (server.hasPendingConnections()) peers << server.nextPendingConnection(); return peers.size() == 2; })());
        for (auto *peer : peers) {
            QTRY_VERIFY(peer->bytesAvailable() >= 6);
            QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        }
        QVERIFY(network->active104()); QVERIFY(!network->servicesReady());
        peers[0]->write(QByteArray::fromHex("68040b000000")); peers[0]->flush();
        QTRY_VERIFY(network->channels()[0].toMap().value("connected").toBool()
            || network->channels()[1].toMap().value("connected").toBool());
        QVERIFY(!network->servicesReady()); QCOMPARE(completed.size(), 0);
        if (scenario == "leave-return") { workflow.setCurrentPage(0); workflow.setCurrentPage(2); }
        if (scenario == "stop") {
            auto *disconnectAll = find(window->contentItem(), "btn_network_establish"); QVERIFY(disconnectAll);
            QTRY_VERIFY(disconnectAll->isVisible() && disconnectAll->isEnabled());
            QCOMPARE(disconnectAll->property("text").toString(), QString("断开全部通道"));
            QVERIFY(QMetaObject::invokeMethod(disconnectAll, "clicked")); QTRY_VERIFY(!network->active104());
            QVERIFY(!aborted.isEmpty()); QCOMPARE(workflow.currentPage(), 2);
        } else {
            if (scenario == "partial-failure") {
                // A failed required channel cancels this startup even if a later notification recovers it.
                PowerComm::Error error; error.message = "injected startup error";
                QVERIFY(QMetaObject::invokeMethod(network->currentClient(), "errorOccurred", Qt::DirectConnection,
                    Q_ARG(PowerComm::Error, error)));
                QVERIFY(!aborted.isEmpty());
            }
            peers[1]->write(QByteArray::fromHex("68040b000000")); peers[1]->flush();
            QTRY_VERIFY(network->servicesReady());
            if (scenario == "success" || scenario == "missing-data") {
                QTRY_COMPARE(workflow.currentPage(), 3); QCOMPARE(completed.size(), 1);
                auto *button = find(window->contentItem(), "btn_page_3"); QVERIFY(button);
                QTRY_VERIFY(button->hasActiveFocus());
                QVERIFY(!imports.preAcceptance()->property("active").toBool());
                if (scenario == "missing-data") {
                    QVERIFY(!imports.preAcceptance()->property("canStart").toBool());
                    QCOMPARE(blocked.size(), 0);
                }
                workflow.setCurrentPage(2); network->refreshRecovery();
                QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 1);
            } else {
                QCOMPARE(workflow.currentPage(), scenario == "start-on-import" ? 0 : 2);
                QCOMPARE(completed.size(), 0);
            }
        }
        network->finishStopServices(); QTRY_VERIFY(!network->active104());
        QVERIFY(warnings.isEmpty());
    }
    void unifiedSaveCancellation()
    {
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kMasterStationSimulation));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, factory()); imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        QTRY_VERIFY(network->ready() && !network->parametersFrozen()); configureCard(network);
        network->setField("port104", server.serverPort()); setChannel(network, 0, true, "127.0.0.1");
        QSignalSpy started(network, &NetworkPageState::serviceStartupStarted);
        network->establishChannels(); QVERIFY(network->busy()); QVERIFY(network->startupInProgress());
        // A stop during asynchronous persistence must not dispatch its completion.
        network->cancelEstablishChannels(); QVERIFY(!network->startupInProgress());
        QTRY_VERIFY(!network->busy() && !network->cancelingStartup());
        QVERIFY(!network->active104()); QVERIFY(!server.hasPendingConnections()); QCOMPARE(started.size(), 1);
        QCOMPARE(network->startupStatus(), QString("本次建立已取消"));
        network->establishChannels(); QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer); QTRY_VERIFY(peer->bytesAvailable() >= 6);
        QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(network->servicesReady() && !network->startupInProgress());
        network->finishStopServices(); QTRY_VERIFY(!network->active104());
    }
    void establishButtonStaysDisabledUntilResult_data()
    {
        QTest::addColumn<bool>("success");
        QTest::newRow("success") << true;
        QTest::newRow("failed") << false;
    }

    void establishButtonStaysDisabledUntilResult()
    {
        QFETCH(bool, success);
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kMasterStationSimulation));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        int launches = 0;
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, [&](ImportPageState *state) {
            return new NetworkPageState(state, [] { return ManagedNetworkRecoverySnapshot{}; },
                [&](QProcess *process, const QString &) { ++launches; process->start("/bin/true", {}); }, interfaces);
        });
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        WorkflowState workflow; QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(network->ready() && !network->parametersFrozen());
        configureCard(network);
        network->setField("port104", server.serverPort());
        setChannel(network, 0, true, "127.0.0.1");
        workflow.setCurrentPage(2);
        auto *root = window->contentItem();
        auto *start = find(root, "btn_network_establish"); QVERIFY(start);
        QTRY_VERIFY(start->isVisible() && start->isEnabled() && start->width() > 0);
        QSignalSpy started(network, &NetworkPageState::serviceStartupStarted);
        QSignalSpy aborted(network, &NetworkPageState::serviceStartupAborted);
        const auto center = [](QQuickItem *item) {
            return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        };
        const QPoint startPosition = center(start);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, startPosition);
        QVERIFY(network->startupInProgress());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, startPosition);
        QVERIFY(network->startupInProgress());
        QVERIFY(!start->isEnabled());
        QCOMPARE(aborted.size(), 0);
        QCOMPARE(started.size(), 1);
        auto *detail = find(root, "lbl_network_startup_detail"); QVERIFY(detail && detail->isVisible());
        QVERIFY(detail->property("text").toString().contains("系统弹出密码窗口"));
        QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection();
        QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6);
        QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        QCOMPARE(launches, 1);
        // Keep the handshake pending past the old click guard duration.
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 30);
        QVERIFY(!start->isEnabled());
        QCOMPARE(start->property("text").toString(), QString("正在建立…"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center(start));
        QVERIFY(network->startupInProgress());
        QCOMPARE(aborted.size(), 0);

        if (success) {
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
            QTRY_VERIFY(network->servicesReady() && !network->startupInProgress());
            workflow.setCurrentPage(2);
            QTRY_VERIFY(start->isVisible() && start->isEnabled());
            QCOMPARE(start->property("text").toString(), QString("断开全部通道"));
            network->finishStopServices(); QTRY_VERIFY(!network->active104());
        } else {
            peer->abort();
            QTRY_VERIFY(network->startupFailed() && !network->startupInProgress() && !network->active104());
            QTRY_VERIFY(start->isVisible() && start->isEnabled());
            QCOMPARE(start->property("text").toString(), QString("建立通道"));
        }
        QCOMPARE(started.size(), 1);
        QCOMPARE(launches, 1);
    }
    void unified104Retry()
    {
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kMasterStationSimulation));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, factory()); auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        WorkflowState workflow; QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *firstInput = find(window->contentItem(), "le_network_device_104_0"); QVERIFY(!firstInput);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network->ready() && !network->parametersFrozen()); configureCard(network);
        workflow.setCurrentPage(2);
        QTRY_VERIFY((firstInput = find(window->contentItem(), "le_network_device_104_0")) != nullptr);
        QTRY_VERIFY(firstInput->isEnabled());
        QSignalSpy started(network, &NetworkPageState::serviceStartupStarted);
        QSignalSpy completed(&workflow, &WorkflowState::simulationNavigationCompleted);
        network->setField("port104", server.serverPort()); setChannel(network, 0, true, "127.0.0.1");
        network->addDevice("remote"); setChannel(network, 1, true, "127.0.0.2");
        QCoreApplication::processEvents();
        firstInput = find(window->contentItem(), "le_network_device_104_0"); QVERIFY(firstInput);
        network->establishChannels(); QVERIFY(network->startupInProgress()); network->establishChannels(); QCOMPARE(started.size(), 1);
        auto *startupAction = find(window->contentItem(), "btn_network_establish"); QVERIFY(startupAction);
        QCOMPARE(startupAction->property("text").toString(), QString("正在建立…"));
        QVERIFY(!startupAction->isEnabled());
        QList<QTcpSocket *> peers;
        QTRY_VERIFY(([&] { while (server.hasPendingConnections()) peers << server.nextPendingConnection(); return peers.size() == 2; })());
        QTcpSocket *retainedPeer = nullptr, *failedPeer = nullptr;
        for (auto *peer : peers) {
            QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            if (peer->localAddress().toString().endsWith(".1")) retainedPeer = peer; else failedPeer = peer;
        }
        QVERIFY(retainedPeer); QVERIFY(failedPeer);
        retainedPeer->write(QByteArray::fromHex("68040b000000")); retainedPeer->flush();
        QTRY_VERIFY(network->channels()[0].toMap().value("connected").toBool());
        auto *retainedClient = network->currentClient(); QVERIFY(retainedClient);
        failedPeer->abort(); QTRY_VERIFY(!network->startupInProgress()); QVERIFY(network->startupFailed());
        QVERIFY(network->channels()[1].toMap().value("failed").toBool()); QVERIFY(!network->servicesReady());
        QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 0);
        QVERIFY(!network->canEditChannel(0)); QVERIFY(!network->canEditChannel(1));
        auto *mainAction = find(window->contentItem(), "btn_network_establish"); QVERIFY(mainAction);
        auto *retry = find(window->contentItem(), "btn_network_retry_failed"); QVERIFY(retry);
        QCOMPARE(mainAction->property("text").toString(), QString("断开全部通道"));
        QTRY_VERIFY(retry->isVisible() && retry->isEnabled());
        auto *secondInput = find(window->contentItem(), "le_network_device_104_1"); QVERIFY(secondInput);
        QVERIFY(!firstInput->isEnabled()); QVERIFY(!secondInput->isEnabled());
        auto *edit = find(window->contentItem(), "btn_network_edit_failed"); QVERIFY(edit); QTRY_VERIFY(edit->isVisible() && edit->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(edit, "clicked")); QVERIFY(network->editingFailedConfiguration());
        QVERIFY(!network->canEditChannel(0)); QVERIFY(network->canEditChannel(1));
        QTRY_VERIFY(!firstInput->isEnabled() && secondInput->isEnabled());
        QTRY_VERIFY(secondInput->hasActiveFocus());
        setChannel(network, 0, true, "127.0.0.9"); network->setField("port104", 1);
        QCOMPARE(network->channels()[0].toMap().value("ip").toString(), QString("127.0.0.1"));
        QCOMPARE(network->fields().value("port104").toInt(), int(server.serverPort()));
        setChannel(network, 1, true, "127.0.0.3");
        QSqlQuery query(f.db); QVERIFY(query.exec("CREATE TRIGGER reject_retry BEFORE UPDATE ON iec104_config BEGIN SELECT RAISE(ABORT,'retry save failure'); END"));
        network->establishChannels(); QTRY_VERIFY(!network->startupInProgress());
        QVERIFY(network->startupFailed()); QVERIFY(network->startupDetail().contains("retry save failure"));
        QCOMPARE(network->currentClient(), retainedClient); QVERIFY(retainedClient->isConnected()); QVERIFY(!server.hasPendingConnections());
        QVERIFY(query.exec("DROP TRIGGER reject_retry"));
        network->establishChannels(); QTRY_VERIFY(server.hasPendingConnections()); auto *retryPeer = server.nextPendingConnection(); QVERIFY(retryPeer);
        QCOMPARE(retryPeer->localAddress().toString(), QString("127.0.0.3"));
        QTRY_VERIFY(retryPeer->bytesAvailable() >= 6); QCOMPARE(retryPeer->read(6), QByteArray::fromHex("680407000000"));
        retryPeer->write(QByteArray::fromHex("68040b000000")); retryPeer->flush();
        QTRY_VERIFY(network->servicesReady() && !network->startupInProgress()); QVERIFY(!network->startupFailed());
        QCOMPARE(mainAction->property("text").toString(), QString("断开全部通道"));
        QVERIFY(!retry->isVisible());
        QCOMPARE(network->currentClient(), retainedClient); QVERIFY(retainedClient->isConnected());
        QCOMPARE(retainedPeer->state(), QAbstractSocket::ConnectedState); QVERIFY(!server.hasPendingConnections());
        QCOMPARE(started.size(), 3); QCOMPARE(completed.size(), 1); QCOMPARE(workflow.currentPage(), 3);
        QVERIFY(!imports.preAcceptance()->property("active").toBool());
        retryPeer->abort(); QTRY_VERIFY(!network->servicesReady());
        QVERIFY(network->startupStatus().contains("尚未全部就绪"));
        network->finishStopServices(); QTRY_VERIFY(!network->active104()); QVERIFY(warnings.isEmpty());
    }
    void cancelConnecting104()
    {
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kMasterStationSimulation));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, factory()); imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        QTRY_VERIFY(network->ready() && !network->parametersFrozen()); configureCard(network);
        network->setField("port104", server.serverPort()); setChannel(network, 0, true, "127.0.0.1");
        QSignalSpy aborted(network, &NetworkPageState::serviceStartupAborted);
        network->establishChannels(); QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QVERIFY(network->startupInProgress());
        network->cancelEstablishChannels();
        QTRY_VERIFY(!network->cancelingStartup() && !network->active104());
        QVERIFY(!network->startupInProgress()); QVERIFY(!aborted.isEmpty());
        QCOMPARE(network->startupStatus(), QString("本次建立已取消"));
        QVERIFY(!network->servicesReady());
    }
#ifdef Q_OS_LINUX
    void runningServerBlocks104Reconfiguration()
    {
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kStationRemoteCheck));
        ImportPageState imports;
        bool drifted = false;
        int staticRequests = 0;
        QString helperError;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile request(path);
                const auto object = request.open(QIODevice::ReadOnly)
                    ? QJsonDocument::fromJson(request.readAll()).object() : QJsonObject{};
                if (object.contains("static104Batch")) {
                    ++staticRequests; process->start("/bin/true", {}); return;
                }
                if (!PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, object.value("socket").toString(), &helperError)
                    && helperError.isEmpty()) helperError = "Cannot transfer test listener";
                process->start(QCoreApplication::applicationFilePath(),
                    {"--fake-network-helper", helperError.isEmpty() ? "success" : "failure", path});
            }, [&] {
                auto cards = interfaces();
                if (drifted) cards[0].ip = peerAddress(10);
                return cards;
            });
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(network.ready() && !network.parametersFrozen());
        configureCard(&network);
        setChannel(&network, 0, true, "127.0.0.1");
        network.setField("sync", false);
        setReceiver(&network, 0, peerAddress(2));
        if (network.receivers().size() > 1) setReceiver(&network, 1, peerAddress(3));
        network.startServer(); QTRY_VERIFY(!network.busy());
        QVERIFY2(!network.preview().isEmpty(), qPrintable(network.serverMessage()));
        network.confirmNetwork(true);
        QTRY_VERIFY(network.server() && network.server()->isRunning() && !network.busy());
        QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
        drifted = true;
        network.connect104(); QTRY_VERIFY(!network.busy());
        QVERIFY2(network.message().contains("通信正在运行"), qPrintable(network.message()));
        QCOMPARE(staticRequests, 0);
        QVERIFY(network.activeServer());
        network.finishStopServices(); QTRY_VERIFY(!network.activeServer());
    }
    void mmsStartupFailureDialog()
    {
        ProjectFixture f; QVERIFY(initialize(f, ProjectMode::kSequenceForwarding));
        const auto scdPath = ChannelConfigRepository::readUnified(f.directory.path()).server.scdFile;
        QFile scd(scdPath);
        QVERIFY(scd.open(QIODevice::ReadOnly));
        const auto scdContents = scd.readAll();
        QVERIFY(!scdContents.isEmpty());
        scd.close();

        bool breakScd = true;
        QString helperError;
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, [&](ImportPageState *state) {
            return new NetworkPageState(state, [] { return ManagedNetworkRecoverySnapshot{}; },
                [&](QProcess *process, const QString &path) {
                    if (breakScd) {
                        QFile invalid(scdPath);
                        if (!invalid.open(QIODevice::WriteOnly | QIODevice::Truncate)
                            || invalid.write("<not-valid-scd><") < 0)
                            helperError = QStringLiteral("Cannot replace the temporary fixture SCD");
                    }
                    QFile request(path);
                    if (!request.open(QIODevice::ReadOnly)) helperError = request.errorString();
                    if (helperError.isEmpty()) {
                        const auto socketPath = QJsonDocument::fromJson(request.readAll()).object().value("socket").toString();
                        if (!PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, socketPath, &helperError)
                            && helperError.isEmpty()) helperError = QStringLiteral("Cannot transfer a test listener");
                    }
                    process->start(QCoreApplication::applicationFilePath(),
                        {"--fake-network-helper", helperError.isEmpty() ? "success" : "failure", path});
                }, interfaces);
        });
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        WorkflowState workflow; QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(network->ready() && !network->parametersFrozen());
        configureCard(network); network->setField("sync", false);
        for (int i = 0; i < network->receivers().size(); ++i) setReceiver(network, i, peerAddress(2 + i));
        workflow.setCurrentPage(2);
        auto *start = find(window->contentItem(), "btn_network_establish"); QVERIFY(start);
        QTRY_VERIFY(start->isEnabled());
        QSignalSpy errors(network, &NetworkPageState::networkOperationFailed);
        QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
        QTRY_COMPARE(errors.size(), 1);
        QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
        QCOMPARE(errors.first().at(0).toString(), QString("61850 服务启动失败"));
        QVERIFY(errors.first().at(1).toString().contains("SCD 加载失败"));
        QVERIFY(network->startupFailed() && !network->startupInProgress() && !network->activeServer());
        auto *dialog = window->findChild<QObject *>("dlg_network_operation_failure"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(dialog->property("message").toString().contains("SCD 加载失败"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("opened").toBool());

        breakScd = false;
        QVERIFY(scd.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(scd.write(scdContents), scdContents.size());
        scd.close();
        QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
        QTRY_VERIFY(network->server() && network->server()->isRunning());
        QTRY_VERIFY(network->servicesReady());
        QVERIFY(!dialog->property("opened").toBool());
        PowerComm::Error runtimeError;
        runtimeError.message = QStringLiteral("injected runtime diagnostic");
        QVERIFY(QMetaObject::invokeMethod(network->server(), "errorOccurred", Qt::DirectConnection,
            Q_ARG(PowerComm::Error, runtimeError)));
        QCoreApplication::processEvents();
        QCOMPARE(errors.size(), 1);
        QVERIFY(!dialog->property("opened").toBool());
        network->finishStopServices(); QTRY_VERIFY(!network->activeServer());
        QCOMPARE(errors.size(), 1);
    }

    void failureEditTargets_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("scenario");
        QTest::newRow("station-104-failed-with-mms-running") << QString(ProjectMode::kStationRemoteCheck) << QString("104");
        QTest::newRow("station-mms-failed-with-104-running") << QString(ProjectMode::kStationRemoteCheck) << QString("61850");
        QTest::newRow("mixed-helper-104-stage") << QString(ProjectMode::kStationRemoteCheck) << QString("helper104");
        QTest::newRow("mixed-helper-61850-stage") << QString(ProjectMode::kMasterStationPointMatch) << QString("helper61850");
        QTest::newRow("mixed-validation-receiver-field") << QString(ProjectMode::kStationRemoteCheck) << QString("receiver");
    }

    void failureEditTargets()
    {
        QFETCH(QString, mode); QFETCH(QString, scenario);
        ProjectFixture f; QVERIFY(initialize(f, mode));
        QTcpServer endpoint; QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        QString helperError;
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, [&](ImportPageState *state) {
            return new NetworkPageState(state, [] { return ManagedNetworkRecoverySnapshot{}; },
                [&](QProcess *process, const QString &path) {
                    QFile request(path);
                    if (!request.open(QIODevice::ReadOnly)) helperError = request.errorString();
                    const auto requestObject = QJsonDocument::fromJson(request.readAll()).object();
                    if (requestObject.contains("static104Batch") && !requestObject.value("combined").toBool()) {
                        process->start("/bin/true", {}); return;
                    }
                    const bool fail = scenario != "104";
                    if (!fail)
                        PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, requestObject.value("socket").toString(), &helperError);
                    process->start(QCoreApplication::applicationFilePath(), {"--fake-network-helper",
                        scenario == "helper104" ? "failure104" : scenario == "helper61850" ? "portFailure" : fail ? "failure" : "success", path});
                }, interfaces);
        });
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        WorkflowState workflow; QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *root = window->contentItem();
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(network->ready() && !network->parametersFrozen());
        configureCard(network); network->setField("sync", false);
        network->setField("port104", endpoint.serverPort());
        setChannel(network, 0, true, "127.0.0.1");
        setReceiver(network, 0, peerAddress(2));
        if (network->receivers().size() > 1) setReceiver(network, 1, peerAddress(3));
        workflow.setCurrentPage(2);
        auto *start = find(root, "btn_network_establish"); QVERIFY(start);
        QTRY_VERIFY(start->isVisible() && start->isEnabled());
        if (scenario == "receiver") {
            setReceiver(network, 1, "");
            QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
            auto *dialog = window->findChild<QObject *>("dlg_network_invalid_configuration");
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("opened").toBool());
            QCOMPARE(dialog->property("focusTarget").toString(), QString("le_network_device_a_1"));
            QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
            auto *input = find(root, "le_network_device_a_1"); QVERIFY(input);
            QTRY_VERIFY(input->hasActiveFocus());
            return;
        }
        if (scenario == "61850") {
            network->connect104();
            QTRY_VERIFY(endpoint.hasPendingConnections());
            auto *peer = endpoint.nextPendingConnection(); QVERIFY(peer);
            QTRY_VERIFY(peer->bytesAvailable() >= 6);
            QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
            QTRY_VERIFY(network->active104() && network->currentClient()->isConnected());
            network->startServer();
            QTRY_VERIFY(!network->preview().isEmpty());
            auto *confirm = find(root, "btn_network_preview_confirm");
            if (confirm) QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
            else network->confirmNetwork(true);
        } else {
            QVERIFY(start && start->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
        }
        if (scenario == "104") {
            QTRY_VERIFY(network->server() && network->server()->isRunning());
            QTRY_VERIFY(endpoint.hasPendingConnections());
            auto *peer = endpoint.nextPendingConnection(); QVERIFY(peer);
            QTRY_VERIFY(peer->bytesAvailable() >= 6);
            peer->abort();
        }
        QTRY_VERIFY(network->startupFailed() && !network->startupInProgress() && !network->busy());
        QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
        auto *failure = window->findChild<QObject *>("dlg_network_operation_failure");
        if (scenario == "helper61850") {
            QVERIFY(failure); QTRY_VERIFY(failure->property("opened").toBool());
            QCOMPARE(failure->property("title").toString(), QStringLiteral("61850 网络配置失败"));
            QCOMPARE(failure->property("message").toString(), QStringLiteral("端口预绑定失败：绑定 61850 监听地址 0.0.0.0:102失败: Address already in use"));
        }
        if (failure && failure->property("opened").toBool()) QVERIFY(QMetaObject::invokeMethod(failure, "close"));
        auto *edit = find(root, "btn_network_edit_failed"); QVERIFY(edit);
        QTRY_VERIFY(edit->isVisible() && edit->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(edit, "clicked"));
        if (scenario == "104") {
            auto *input = find(root, "le_network_device_104_0"); QVERIFY(input);
            QTRY_VERIFY(input->hasActiveFocus());
            QVERIFY(network->server()->isRunning());
        } else {
            auto *settings = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(settings);
            QTRY_VERIFY(settings->property("opened").toBool());
            QCOMPARE(settings->property("tab").toInt(), scenario == "helper104" ? 0 : 1);
        }
        network->finishStopServices();
        QTRY_VERIFY(!network->active104() && !network->activeServer());
    }
    void unifiedStartup_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<QString>("scenario");
        for (const auto &mode : {ProjectMode::kStationRemoteCheck, ProjectMode::kMasterStationPointMatch,
                                ProjectMode::kMasterStationSimulation, ProjectMode::kSequenceForwarding})
            QTest::newRow(mode) << QString(mode) << QString("success");
        for (const auto *scenario : {"leave-return", "cancel", "cancel-helper", "helper-failure", "save-failure", "client-save-failure", "bad-104", "bad-server", "stop-104", "stop-server"})
            QTest::newRow(scenario) << QString(ProjectMode::kStationRemoteCheck) << QString(scenario);
    }
    void unifiedStartup()
    {
        QFETCH(QString, mode); QFETCH(QString, scenario);
        ProjectFixture f; QVERIFY(initialize(f, mode));
        ImportPageState imports; QString helperError; int helperCalls = 0;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile inspect(path);
                const auto requestObject = inspect.open(QIODevice::ReadOnly)
                    ? QJsonDocument::fromJson(inspect.readAll()).object() : QJsonObject{};
                if (requestObject.contains("static104Batch") && !requestObject.value("combined").toBool()) { process->start("/bin/true", {}); return; }
                ++helperCalls;
                if (scenario != "helper-failure") {
                    QFile request(path);
                    if (!request.open(QIODevice::ReadOnly)) helperError = request.errorString();
                    else {
                        const auto socketPath = QJsonDocument::fromJson(request.readAll()).object().value("socket").toString();
                        if (!PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, socketPath, &helperError) && helperError.isEmpty())
                            helperError = "Cannot transfer test listener";
                    }
                }
                process->start(QCoreApplication::applicationFilePath(), {"--fake-network-helper",
                    scenario == "helper-failure" || !helperError.isEmpty() ? "failure" : scenario == "cancel-helper" ? "slow" : "success", path});
            }, interfaces);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network.ready() && !network.parametersFrozen());
        WorkflowState workflow; workflow.setNavigation(imports.workflowNavigation()); QTRY_VERIFY(workflow.canEnter(3)); workflow.setCurrentPage(2);
        connect(&network, &NetworkPageState::serviceStartupStarted, &workflow, &WorkflowState::beginServiceStartup);
        connect(&network, &NetworkPageState::serviceStartupAborted, &workflow, &WorkflowState::cancelServiceStartup);
        connect(&network, &NetworkPageState::changed, &workflow, [&] { if (network.servicesReady()) workflow.completeServiceStartup(); });
        QSignalSpy started(&network, &NetworkPageState::serviceStartupStarted), invalid(&network, &NetworkPageState::configurationInvalid);
        QSignalSpy completed(&workflow, &WorkflowState::simulationNavigationCompleted);
        const auto policy = ProjectMode::uiPolicy(mode);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        if (policy.channel104) { network.setField("port104", server.serverPort()); setChannel(&network, 0, true, "127.0.0.1"); }
        configureCard(&network); network.setField("sync", false);
        setReceiver(&network, 0, peerAddress(2)); if (network.receivers().size() > 1) setReceiver(&network, 1, peerAddress(3));
        QSqlQuery query(f.db);
        if (scenario == "bad-104") setChannel(&network, 0, true, "999.0.0.1");
        if (scenario == "bad-server") setReceiver(&network, 0, "");
        if (scenario == "save-failure") QVERIFY(query.exec("CREATE TRIGGER reject_unified BEFORE INSERT ON protocol_61850_config BEGIN SELECT RAISE(ABORT,'unified save failure'); END"));
        if (scenario == "client-save-failure") QVERIFY(query.exec("CREATE TRIGGER reject_client BEFORE INSERT ON iec104_config BEGIN SELECT RAISE(ABORT,'client save failure'); END"));
        network.establishChannels();
        if (scenario.startsWith("bad-")) {
            QCOMPARE(started.size(), 0); QCOMPARE(invalid.size(), 1); QCOMPARE(invalid.first().first().toBool(), scenario == "bad-server");
            QVERIFY(!network.busy()); QVERIFY(!network.startupInProgress()); QVERIFY(network.preview().isEmpty());
            QCOMPARE(f.rows("SELECT * FROM iec104_config").size(), 0); QCOMPARE(f.rows("SELECT * FROM protocol_61850_config").size(), 0);
        } else {
            QCOMPARE(started.size(), 1); QVERIFY(network.startupInProgress());
            network.establishChannels(); QCOMPARE(started.size(), 1);
            if (scenario == "leave-return") { workflow.setCurrentPage(0); workflow.setCurrentPage(2); }
            if (scenario == "cancel") {
                network.cancelEstablishChannels();
                QTRY_VERIFY(!network.cancelingStartup() && !network.busy());
                QVERIFY(!network.startupInProgress()); QCOMPARE(helperCalls, 0);
            } else if (scenario == "cancel-helper") {
                QTRY_COMPARE(helperCalls, 1); QVERIFY(network.busy()); network.cancelEstablishChannels();
                QTRY_VERIFY(!network.cancelingStartup() && !network.busy());
                QVERIFY(!network.activeServer()); QVERIFY(!network.active104());
            } else if (scenario == "save-failure" || scenario == "client-save-failure") {
                QTRY_VERIFY(!network.busy() && !network.startupInProgress());
                QVERIFY(network.startupFailed()); QVERIFY(!network.activeServer()); QVERIFY(!network.active104());
                QVERIFY(!server.hasPendingConnections()); QCOMPARE(helperCalls, 0);
                QCOMPARE(f.rows("SELECT * FROM iec104_config").size(), 0);
                QCOMPARE(f.rows("SELECT * FROM protocol_61850_config").size(), 0);
                if (scenario == "client-save-failure") {
                    QVERIFY(query.exec("DROP TRIGGER reject_client")); network.establishChannels();
                    QTRY_VERIFY(server.hasPendingConnections()); auto *peer = server.nextPendingConnection(); QVERIFY(peer);
                    QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
                    peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
                    QTRY_VERIFY(network.servicesReady() && !network.startupInProgress());
                    QCOMPARE(helperCalls, 1); QCOMPARE(started.size(), 2);
                    QCOMPARE(completed.size(), 1); QCOMPARE(workflow.currentPage(), 3); QVERIFY(!network.startupFailed());
                }
            } else if (scenario == "helper-failure") {
                QTRY_VERIFY(!network.busy() && !network.startupInProgress()); QVERIFY(network.startupFailed());
            } else {
                if (policy.channel61850) {
                    QTRY_VERIFY(network.server() && network.server()->isRunning());
                    QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
                }
                if (policy.channel104) {
                    QTRY_VERIFY(server.hasPendingConnections()); auto *peer = server.nextPendingConnection(); QVERIFY(peer);
                    QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
                    QVERIFY(!network.servicesReady()); peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
                }
                QTRY_VERIFY(network.servicesReady() && !network.startupInProgress()); QVERIFY(!network.startupFailed());
                QCOMPARE(started.size(), 1); QCOMPARE(completed.size(), scenario == "leave-return" ? 0 : 1);
                QCOMPARE(workflow.currentPage(), scenario == "leave-return" ? 2 : 3);
                workflow.setCurrentPage(2); network.refreshRecovery(); QCOMPARE(workflow.currentPage(), 2);
                network.establishChannels(); QCOMPARE(workflow.currentPage(), 3); QCOMPARE(started.size(), 2);
                QCOMPARE(completed.size(), scenario == "leave-return" ? 1 : 2);
                if (scenario == "stop-104") network.disconnect104();
                if (scenario == "stop-server") network.stopServer();
                if (scenario.startsWith("stop-")) {
                    QTRY_VERIFY(!network.active104() && !network.activeServer()); QVERIFY(!network.servicesReady());
                }
            }
        }
        if (scenario != "success" && scenario != "leave-return" && scenario != "client-save-failure" && !scenario.startsWith("stop-")) {
            QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 0);
            QVERIFY(!network.active104()); QVERIFY(!network.activeServer()); QVERIFY(!server.hasPendingConnections());
        }
        QVERIFY(!imports.preAcceptance()->property("active").toBool());
        network.finishStopServices(); QTRY_VERIFY(!network.active104() && !network.activeServer());
    }
    void modeServiceReadiness_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("serverFirst");
        QTest::newRow("station-104-first") << QString(ProjectMode::kStationRemoteCheck) << false;
        QTest::newRow("station-61850-first") << QString(ProjectMode::kStationRemoteCheck) << true;
        QTest::newRow("master-match-104-first") << QString(ProjectMode::kMasterStationPointMatch) << false;
        QTest::newRow("master-match-61850-first") << QString(ProjectMode::kMasterStationPointMatch) << true;
        QTest::newRow("master-simulation") << QString(ProjectMode::kMasterStationSimulation) << false;
        QTest::newRow("sequence") << QString(ProjectMode::kSequenceForwarding) << true;
    }
    void modeServiceReadiness()
    {
        QFETCH(QString, mode); QFETCH(bool, serverFirst);
        ProjectFixture f; QVERIFY(initialize(f, mode));
        ImportPageState imports; QString helperError; bool helperFailure = true;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile inspect(path);
                const auto requestObject = inspect.open(QIODevice::ReadOnly)
                    ? QJsonDocument::fromJson(inspect.readAll()).object() : QJsonObject{};
                if (requestObject.contains("static104Batch") && !requestObject.value("combined").toBool()) { process->start("/bin/true", {}); return; }
                if (!helperFailure) {
                    QFile request(path);
                    if (!request.open(QIODevice::ReadOnly)) helperError = request.errorString();
                    else {
                        const auto socketPath = QJsonDocument::fromJson(request.readAll()).object().value("socket").toString();
                        if (!PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, socketPath, &helperError)
                            && helperError.isEmpty()) helperError = "Cannot transfer test listener";
                    }
                }
                process->start(QCoreApplication::applicationFilePath(),
                    {"--fake-network-helper", helperFailure || !helperError.isEmpty() ? "failure" : "success", path});
            }, interfaces);
        QVERIFY(!network.servicesReady());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(network.ready() && !network.parametersFrozen());
        QVERIFY(!network.servicesReady());
        WorkflowState workflow;
        const auto updateNavigation = [&] { workflow.setNavigation(imports.workflowNavigation()); };
        connect(&imports, &ImportPageState::workflowNavigationChanged, &workflow, updateNavigation);
        updateNavigation(); QTRY_VERIFY(workflow.canEnter(3)); workflow.setCurrentPage(2);
        connect(&network, &NetworkPageState::serviceStartupStarted, &workflow, &WorkflowState::beginServiceStartup);
        connect(&network, &NetworkPageState::serviceStartupAborted, &workflow, &WorkflowState::cancelServiceStartup);
        connect(&network, &NetworkPageState::changed, &workflow, [&] {
            if (network.servicesReady()) workflow.completeServiceStartup();
        });
        QSignalSpy completed(&workflow, &WorkflowState::simulationNavigationCompleted);
        QSignalSpy started(&network, &NetworkPageState::serviceStartupStarted);
        QSignalSpy aborted(&network, &NetworkPageState::serviceStartupAborted);
        const auto policy = ProjectMode::uiPolicy(mode);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        if (policy.channel104) {
            network.setField("port104", server.serverPort());
            setChannel(&network, 0, true, "127.0.0.1");
            for (int i = 1; i < policy.max104Channels; ++i) {
                network.addDevice("remote"); setChannel(&network, i, true, QString("127.0.0.%1").arg(i + 1));
            }
        }
        configureCard(&network); network.setField("sync", false);
        for (int i = 0; i < network.receivers().size(); ++i)
            setReceiver(&network, i, peerAddress(2 + i));
        bool clientReady = !policy.channel104, serverReady = !policy.channel61850;
        for (int stage = 0; stage < 2; ++stage) {
            if ((stage == 0) == serverFirst) {
                if (!policy.channel61850) continue;
                // Saving and cancelling the preview cannot count as a running service.
                network.startServer(); QVERIFY(network.busy()); QTRY_VERIFY(!network.busy());
                QVERIFY(!network.preview().isEmpty()); QVERIFY(!network.servicesReady());
                QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 0);
                network.confirmNetwork(false); QVERIFY(!aborted.isEmpty()); QVERIFY(!network.servicesReady());
                network.startServer(); QTRY_VERIFY(!network.busy());
                QVERIFY(!network.preview().isEmpty()); network.confirmNetwork(true);
                QVERIFY(network.busy()); QVERIFY(!network.servicesReady());
                QTRY_VERIFY(!network.busy()); QVERIFY(!network.activeServer()); QVERIFY(!network.servicesReady());
                QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 0);
                helperFailure = false; network.startServer(); QTRY_VERIFY(!network.busy());
                QVERIFY(!network.preview().isEmpty()); network.confirmNetwork(true);
                QVERIFY(!network.servicesReady());
                QTRY_VERIFY(network.server() && network.server()->isRunning());
                QTRY_VERIFY(!network.busy());
                QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
                QVERIFY(network.sessions().isEmpty()); serverReady = true;
            } else {
                if (!policy.channel104) continue;
                network.connect104(); QVERIFY2(network.busy(), qPrintable(network.clientMessage())); QTRY_VERIFY(!network.busy());
                QList<QTcpSocket *> peers;
                const int count = policy.max104Channels;
                QTRY_VERIFY(([&] { while (server.hasPendingConnections()) peers << server.nextPendingConnection(); return peers.size() == count; })());
                for (int i = 0; i < peers.size(); ++i) {
                    auto *peer = peers[i]; QTRY_VERIFY(peer->bytesAvailable() >= 6);
                    QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
                    QVERIFY(!network.servicesReady());
                    peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
                    QTRY_COMPARE(([&] { int connected = 0; for (const auto &row : network.channels()) connected += row.toMap().value("connected").toBool(); return connected; })(), i + 1);
                }
                clientReady = true;
            }
            if (stage == 0 && policy.channel104 && policy.channel61850) {
                const auto before = network.fields();
                const QStringList keys = serverFirst
                    ? QStringList{"clientCard", "clientIp", "clientMask", "clientGateway"}
                    : QStringList{"netcard", "ip", "mask", "gateway"};
                const QStringList attempted{"other-card", peerAddress(70), "255.255.255.0", peerAddress(71)};
                for (int i = 0; i < keys.size(); ++i) network.setField(keys.at(i), attempted.at(i));
                const auto after = network.fields();
                for (const auto &key : {QStringLiteral("clientCard"), QStringLiteral("clientIp"),
                                        QStringLiteral("clientMask"), QStringLiteral("clientGateway"),
                                        QStringLiteral("netcard"), QStringLiteral("ip"),
                                        QStringLiteral("mask"), QStringLiteral("gateway")})
                    QCOMPARE(after.value(key), before.value(key));
                if (serverFirst) QVERIFY(network.activeServer());
                else QVERIFY(network.active104());
            }
            QCOMPARE(network.servicesReady(), clientReady && serverReady);
            QCOMPARE(workflow.currentPage(), clientReady && serverReady ? 3 : 2);
        }
        QVERIFY(network.servicesReady());
        QCOMPARE(completed.size(), 1);
        workflow.setCurrentPage(2); network.refreshRecovery();
        QCOMPARE(workflow.currentPage(), 2); QCOMPARE(completed.size(), 1);
        QCOMPARE(started.size(), (policy.channel104 ? 1 : 0) + (policy.channel61850 ? 3 : 0));
        network.finishStopServices(); QTRY_VERIFY(!network.active104() && !network.activeServer());
        QVERIFY(!network.servicesReady());
        if (policy.channel104) {
            for (int i = 0; i < network.max104Channels(); ++i) setChannel(&network, i, false, {});
            QVERIFY(!network.servicesReady());
        }
    }
#endif
};

int main(int argc, char **argv)
{
    if (argc >= 4 && QByteArray(argv[1]) == "--fake-network-helper") {
        QCoreApplication app(argc, argv);
        if (QByteArray(argv[2]) == "failure104") { std::fputs("simulated 104 failure", stderr); return 1; }
        QFile request(QString::fromLocal8Bit(argv[3]));
        if (request.open(QIODevice::ReadOnly)) {
            const auto object = QJsonDocument::fromJson(request.readAll()).object();
            if (object.value("combined").toBool() && !object.value("static104Batch").toArray().isEmpty()) {
                std::fputs("{\"event\":\"combinedStage\",\"stage\":\"104\"}\n", stdout); std::fflush(stdout);
                char reply[32] = {};
                if (!std::fgets(reply, sizeof(reply), stdin) || QByteArray(reply).trimmed() != "continue") return 1;
            }
        }
        if (QByteArray(argv[2]) == "portFailure") { std::fputs("端口预绑定失败：绑定 61850 监听地址 0.0.0.0:102失败: Address already in use", stderr); return 1; }
        if (QByteArray(argv[2]) == "failure") { std::fputs("simulated helper failure", stderr); return 1; }
        if (QByteArray(argv[2]) == "slow") QThread::msleep(400);
        std::fputs("{}", stdout); std::fflush(stdout); return 0;
    }
    QGuiApplication app(argc, argv);
    QmlServiceStartupNavigationTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "qmlservicestartupnavigationtest.moc"
