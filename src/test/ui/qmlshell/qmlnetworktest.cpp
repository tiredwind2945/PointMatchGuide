#include <QStandardPaths>
#include "platform/network/common/networkinterfacequery.h"
#include <QSet>
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/networkpagestate.h"
#include "ui/qml/masterstationmonitor.h"
#include "ui/qml/masterstationdiagnostics.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/workflowstate.h"
#include "store/configuration/channelconfigstore.h"
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTcpServer>
#include <QTcpSocket>
#include <QLockFile>
#include <cstdio>
#include <QJsonDocument>

class QmlNetworkTest : public QObject
{
    Q_OBJECT
    static bool configure(ProjectFixture &f)
    {
        if (!f.init() || !f.importScd()) return false;
        ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
        QSqlQuery q(f.db);
        return q.exec("UPDATE ied SET ip='192.0.2.'||(id+10),ip_b='198.51.100.'||(id+10)");
    }
    static NetworkPageState *network(ImportPageState &imports)
    { return qobject_cast<NetworkPageState *>(imports.network()); }
    static void fillServer(NetworkPageState *n)
    {
        n->setField("netcard", "eth0"); n->setField("ip", "192.0.2.10"); n->setField("mask", "255.255.255.0");
        n->setReceiver(0, "ip", "192.0.2.21"); n->setReceiver(1, "ip", "203.0.113.30");
    }
    static QQuickItem *find(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name) return root;
        for (auto *child : root->childItems()) if (auto *item = find(child, name)) return item;
        return nullptr;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void interfaceSelectionPolicy()
    {
        QVector<NetworkInterfaceInfo> input;
        for (const QString &name : {QString("eth0"), QString("eth0"), QString("enp3s0"),
                 QString("VMware Network Adapter VMnet8"), QString("vEthernet (Default Switch)"),
                 QString("vboxnet0"), QString("docker0"), QString("virbr0"),
                 QString("Tailscale"), QString("本地连接* 1"), QString(), QString(" ")}) {
            NetworkInterfaceInfo info;
            info.name = name;
            if (input.isEmpty()) { info.ip = "192.0.2.10"; info.netmask = "255.255.255.0"; }
            input.append(info);
        }
        const auto choices = NetworkInterfaceQuery::physicalInterfaces(input);
        QCOMPARE(choices.size(), 2);
        QCOMPARE(choices[0].name, QString("eth0"));
        QCOMPARE(choices[0].ip, QString("192.0.2.10"));
        QCOMPARE(choices[0].netmask, QString("255.255.255.0"));
        QCOMPARE(choices[1].name, QString("enp3s0"));
        QVERIFY(choices[1].ip.isEmpty()); // Unconfigured physical cards remain selectable.
        QVERIFY(NetworkInterfaceQuery::physicalInterfaces({}).isEmpty());
        QVERIFY(NetworkInterfaceQuery::physicalInterfaces({input[3], input[4], input.last()}).isEmpty());

        ImportPageState imports;
        auto *state = network(imports);
        state->refreshInterfaces();
        QSet<QString> names;
        for (const auto &entry : state->interfaces()) {
            const auto row = entry.toMap();
            const auto name = row.value("name").toString();
            QVERIFY(!name.isEmpty());
            QVERIFY(!names.contains(name));
            QVERIFY(!NetworkInterfaceQuery::isVirtualInterfaceName(name));
            QCOMPARE(row.value("title").toString(), name);
            names.insert(name);
        }
    }
    void persistedMasterPoints()
    {
        ProjectFixture f; QVERIFY(f.init());
        ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        auto rcd = EngineeringImportTask::prepare(f.directory.path(), f.rcd(), 2); QVERIFY(rcd.isValid());
        QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {10,20,30,40}).committed);
        auto result = MasterStationPointImport::readProject(f.directory.path());
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error)); QCOMPARE(result.points.size(), 5);
        QCOMPARE(result.points[0].ioa, 17u); QCOMPARE(result.points[2].ioa, 0x4000u+40u);
        QCOMPARE(result.points[3].ioa, 60u); QCOMPARE(result.points[4].ioa, 80u);
        QVERIFY(result.source.contains("RCD"));
        QVERIFY(!MasterStationPointImport::readProject(f.directory.path(), 4).error.isEmpty());
        auto master = EngineeringImportTask::prepare(f.directory.path(), f.master(), 4); QVERIFY(master.isValid());
        QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {100,200,300}).committed);
        result = MasterStationPointImport::readProject(f.directory.path());
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error)); QCOMPARE(result.points.size(), 3);
        QCOMPARE(result.points[0].ioa, 101u); QCOMPARE(result.points[1].ioa, 0x4000u+201u);
        QVERIFY(result.source.contains("主站点表"));
        // Monitoring uses the committed database, not a reparse of the original file.
        QVERIFY(QFile::remove(f.source.filePath("master.xlsx")));
        const auto files = f.rows("SELECT * FROM project_file ORDER BY id");
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor()); QVERIFY(monitor);
        QTRY_VERIFY(!imports.busy() && network(imports)->ready() && !monitor->loading());
        QTRY_COMPARE(monitor->count(), 3); QVERIFY(monitor->source().contains("主站点表"));
        monitor->loadProjectPointTable(2); QTRY_VERIFY(!monitor->loading()); QCOMPARE(monitor->count(), 5);
        QVERIFY(monitor->source().contains("RCD"));
        monitor->loadProjectPointTable(4); QTRY_VERIFY(!monitor->loading()); QCOMPARE(monitor->count(), 3);
        const QString source = monitor->source();
        QVERIFY(query.exec("UPDATE master_point SET ioa=0 WHERE point_type=1"));
        monitor->loadProjectPointTable(4); QTRY_VERIFY(!monitor->loading());
        QCOMPARE(monitor->count(), 3); QCOMPARE(monitor->source(), source); QVERIFY(monitor->message().contains("非法 IOA"));
        QVERIFY(query.exec("UPDATE master_point SET ioa=101 WHERE point_type=1"));
        monitor->loadProjectPointTable(2); imports.closeProject();
        QTRY_VERIFY(!monitor->loading()); QCOMPARE(monitor->count(), 0); QVERIFY(monitor->source().isEmpty());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(!imports.busy() && network(imports)->ready() && !monitor->loading()); QTRY_COMPARE(monitor->count(), 3);
        QCOMPARE(f.rows("SELECT * FROM project_file ORDER BY id"), files);
        QVERIFY(query.exec("DROP TABLE master_point"));
        result = MasterStationPointImport::readProject(f.directory.path());
        QVERIFY(!result.error.isEmpty()); QVERIFY(result.points.isEmpty()); // Never silently fall back to RCD on a broken master table.
    }
    void persistedPointValidation()
    {
        ProjectFixture f; QVERIFY(f.init()); QSqlQuery query(f.db);
        QVERIFY(!MasterStationPointImport::readProject(f.directory.path()).error.isEmpty());
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        QVERIFY(MasterStationPointImport::readProject(f.directory.path()).error.isEmpty());
        QVERIFY(!MasterStationPointImport::readProject(f.directory.path(), 99).error.isEmpty());
        auto master = EngineeringImportTask::prepare(f.directory.path(), f.master(), 4); QVERIFY(master.isValid());
        QVERIFY(EngineeringImportTask::commit(master.prepared, {}, {0,0,0}).committed);
        QVERIFY(query.exec("UPDATE master_point SET ioa=16777216 WHERE point_type=1"));
        auto result = MasterStationPointImport::readProject(f.directory.path()); QVERIFY(!result.error.isEmpty()); QVERIFY(result.points.isEmpty());
        QVERIFY(query.exec("UPDATE master_point SET ioa=16777215 WHERE point_type=1"));
        QVERIFY(MasterStationPointImport::readProject(f.directory.path()).error.isEmpty());
        QVERIFY(query.exec("UPDATE master_point SET point_type=99 WHERE point_type=1"));
        QVERIFY(!MasterStationPointImport::readProject(f.directory.path()).error.isEmpty());
        QVERIFY(query.exec("UPDATE master_point SET point_type=1 WHERE point_type=99"));
        QVERIFY(query.exec("INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa) VALUES(1,999,'duplicate',1,16777215)"));
        result = MasterStationPointImport::readProject(f.directory.path()); QVERIFY(result.error.contains("重复")); QVERIFY(result.points.isEmpty());
        QVERIFY(query.exec("DELETE FROM master_point"));
        QVERIFY(!MasterStationPointImport::readProject(f.directory.path()).error.isEmpty());
        QVERIFY(query.exec("WITH RECURSIVE numbers(n) AS (SELECT 1 UNION ALL SELECT n+1 FROM numbers WHERE n<10000) INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa) SELECT 1,n,'point',1,n FROM numbers"));
        result = MasterStationPointImport::readProject(f.directory.path()); QVERIFY(result.error.isEmpty()); QCOMPARE(result.points.size(), 10000);
        QVERIFY(query.exec("INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa) VALUES(1,10001,'extra',1,10001)"));
        result = MasterStationPointImport::readProject(f.directory.path()); QVERIFY(result.error.contains("10000")); QVERIFY(result.points.isEmpty());
    }
    void modeSpecificNetwork_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("client"); QTest::addColumn<bool>("server");
        QTest::newRow("station") << QString("station_remote_check") << true << true;
        QTest::newRow("master-simulation") << QString("master_station_simulation") << true << false;
        QTest::newRow("master-match") << QString("master_station_point_match") << true << true;
        QTest::newRow("sequence") << QString("sequence_forwarding") << false << true;
        QTest::newRow("unknown") << QString("unknown_mode") << false << false;
    }
    void modeSpecificNetwork()
    {
        QFETCH(QString, mode); QFETCH(bool, client); QFETCH(bool, server);
        ProjectFixture f; QVERIFY(f.init()); ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState imports;
        auto *n = network(imports); QVERIFY(!n->channel104Supported()); QVERIFY(!n->serverSupported());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channel104Supported(), client); QCOMPARE(n->serverSupported(), server);
        const auto fields = n->fields(); const auto channels = n->channels(); const auto receivers = n->receivers();
        if (!server) {
            n->setField("sync", true); n->setField("netcard", "unused"); n->addReceiver();
            n->setReceiver(0, "ip", "192.0.2.1"); n->removeReceiver(0); n->toggleAllIeds();
            n->startServer(); n->restoreNetwork(); n->confirmNetwork(true);
            QCOMPARE(n->fields(), fields); QCOMPARE(n->receivers(), receivers);
            QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer()); QVERIFY(!n->busy()); QVERIFY(!n->protectsProject());
            QVERIFY(n->message().contains("不使用"));
        }
        if (!client) {
            n->addChannel(); QCOMPARE(n->channelCount(), 1);
            n->setField("port104", 1404); n->setChannel(0, true, "127.0.0.1"); n->connect104();
            QCOMPARE(n->fields(), fields); QCOMPARE(n->channels(), channels); QVERIFY(!n->busy()); QVERIFY(!n->active104());
            QVERIFY(n->message().contains("不使用"));
        }
        QVERIFY(query.exec("SELECT COUNT(*) FROM iec104_config")); QVERIFY(query.next()); QCOMPARE(query.value(0).toInt(), 0);
        WorkflowState workflow; workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window); window->resize(1920, 1000);
        auto *clientCard = find(window->contentItem(), "card_network_104"); QVERIFY(clientCard);
        auto *serverCard = find(window->contentItem(), "card_network_server"); QVERIFY(serverCard);
        QTRY_COMPARE(clientCard->isVisible(), client); QTRY_COMPARE(serverCard->isVisible(), server);
        if (client && !server) {
            auto *grid = find(window->contentItem(), "grid_network_channels"); QVERIFY(grid); QTRY_COMPARE(grid->property("columns").toInt(), 4);
            auto *protocol = find(window->contentItem(), "btn_network_protocol"); QVERIFY(protocol); QVERIFY(!protocol->property("expanded").toBool());
            QTRY_VERIFY2(clientCard->width()>1800, qPrintable(QString::number(clientCard->width())));
            const auto capture = qEnvironmentVariable("PMG_QML_MASTER_NETWORK_CAPTURE");
            if (!capture.isEmpty()) { QTest::qWait(100); QVERIFY(window->grabWindow().save(capture)); }
            window->resize(820, 900); QTRY_COMPARE(grid->property("columns").toInt(), 2);
        }
        workflow.setTheme(2); QCoreApplication::processEvents();
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
        imports.closeProject(); QVERIFY(!n->channel104Supported()); QVERIFY(!n->serverSupported());
    }
    void channelAdditionAndReload()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        auto *n = network(imports);
        n->addChannel(); QCOMPARE(n->channelCount(), 1);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 1);
        QVERIFY(n->channels().first().toMap().value("enabled").toBool());
        n->setChannel(-1, true, "invalid"); n->setChannel(4, true, "invalid");
        QCOMPARE(n->channelCount(), 1);
        for (int count = 2; count <= 4; ++count) {
            n->addChannel(); QCOMPARE(n->channelCount(), count);
            const auto channel = n->channels()[count - 1].toMap();
            QVERIFY(channel.value("enabled").toBool()); QVERIFY(channel.value("ip").toString().isEmpty());
        }
        const auto full = n->channels(); n->addChannel();
        QCOMPARE(n->channelCount(), 4); QCOMPARE(n->channels(), full);
        n->connect104(); QVERIFY(!n->busy()); QVERIFY(!n->active104()); QVERIFY(!n->message().isEmpty());
        imports.closeProject(); QCOMPARE(n->channelCount(), 1);
        auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        snapshot.client.channels = {{"192.0.2.1", true}, {}, {"192.0.2.3", false}, {}};
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), snapshot.client, snapshot.server, false).isEmpty());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 3); QCOMPARE(n->channels()[2].toMap().value("ip").toString(), QString("192.0.2.3"));
        imports.closeProject();
        snapshot.client.channels[2] = {}; snapshot.client.activeChannel = 3;
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), snapshot.client, snapshot.server, false).isEmpty());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 4); QCOMPARE(n->fields().value("activeChannel").toInt(), 3);
    }
    void defaultsServerPersistenceAndCancellation()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channels().size(), 4); QCOMPARE(n->receivers().size(), 2);
        QCOMPARE(n->receivers()[1].toMap().value("role").toString(), QString("backend"));
        n->toggleAllIeds(); QCOMPARE(n->fields().value("selectedCount").toInt(), 0);
        n->startServer(); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->message().isEmpty());
        n->toggleAllIeds(); fillServer(n);
        n->setField("sync", true); n->startServer(); QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty());
        n->setField("sntpIp", "192.0.2.100"); n->setField("sntpCard", "eth0");
        n->startServer(); QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        QVERIFY(n->protectsProject()); QVERIFY(!n->activeServer());
        const int countBeforePreviewEdit = n->channelCount(); n->addChannel();
        QCOMPARE(n->channelCount(), countBeforePreviewEdit);
        imports.closeProject(); QVERIFY(imports.hasProject());
        n->confirmNetwork(false); QVERIFY(!n->protectsProject()); QVERIFY(!n->activeServer());
        auto saved = ChannelConfigRepository::read(f.directory.path());
        QVERIFY(saved.error.isEmpty()); QCOMPARE(saved.server.sntpServer, QString("192.0.2.100"));
        Iec61850ReceiverConfig receivers; QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &receivers));
        QCOMPARE(receivers.receivers[1].ip, QString("203.0.113.30")); QVERIFY(!receivers.directLink);
        n->setField("dual", true); n->startServer(); QVERIFY(n->preview().isEmpty());
        n->setField("netcardB", "eth1"); n->setField("ipB", "198.51.100.10"); n->setField("maskB", "255.255.255.0");
        n->setReceiver(0, "ipB", "198.51.100.21"); n->setReceiver(1, "ipB", "198.51.100.30");
        n->startServer(); QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        n->confirmNetwork(false);
        saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.server.dualNetworkEnabled);
        QCOMPARE(saved.server.netcardB, QString("eth1"));
    }
    void invalid104_data()
    {
        QTest::addColumn<QString>("field"); QTest::addColumn<QVariant>("value");
        QTest::newRow("zero-port") << QString("port104") << QVariant(0);
        QTest::newRow("overflow-port") << QString("port104") << QVariant(65536);
        QTest::newRow("zero-asdu") << QString("asdu") << QVariant(0);
        QTest::newRow("timeout") << QString("timeout") << QVariant(99);
        QTest::newRow("active-disabled") << QString("activeChannel") << QVariant(3);
    }
    void invalid104()
    {
        QFETCH(QString, field); QFETCH(QVariant, value);
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());
        n->setChannel(0, true, "127.0.0.1"); n->setField(field, value); n->connect104();
        QVERIFY(!n->busy()); QVERIFY(!n->active104()); QVERIFY(!n->message().isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM iec104_config").toInt(), 0);
    }
    void fourRealConnectionsIsolateSamplesAndCommands_data()
    {
        QTest::addColumn<bool>("masterMode");
        QTest::newRow("station") << false;
        QTest::newRow("master") << true;
    }
    void fourRealConnectionsIsolateSamplesAndCommands()
    {
        QFETCH(bool, masterMode);
        ProjectFixture f; QVERIFY(configure(f));
        if (masterMode) { QSqlQuery q(f.db); QVERIFY(q.exec("UPDATE project SET point_match_mode='master_station_simulation'")); }
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor());
        auto *diagnostics = qobject_cast<MasterStationDiagnostics *>(monitor->diagnostics());
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        n->setField("port104", server.serverPort()); n->setField("activeChannel", 2);
        for (int i = 0; i < 4; ++i) n->setChannel(i, true, QString("127.0.0.%1").arg(i + 1));
        QSignalSpy samples(n, &NetworkPageState::currentSample);
        QSignalSpy currentYx(n, &NetworkPageState::currentYx);
        n->connect104(); QTRY_VERIFY(!n->busy());
        QList<QTcpSocket *> peers;
        QTRY_VERIFY_WITH_TIMEOUT(([&] { while (server.hasPendingConnections()) peers << server.nextPendingConnection(); return peers.size() == 4; })(), 5000);
        for (auto *peer : peers) {
            QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        }
        QTRY_VERIFY(n->currentClient()->isConnected());
        n->setField("activeChannel", 0); QCOMPARE(n->fields().value("activeChannel").toInt(), 2);
        imports.closeProject(); QVERIFY(imports.hasProject());
        for (auto *peer : peers) { peer->write(QByteArray::fromHex("680e0000000001010300010001000001")); peer->flush(); }
        QTRY_COMPARE(samples.size(), 1); QCOMPARE(monitor->count(), masterMode ? 1 : 0); QTest::qWait(100); QCOMPARE(samples.size(), 1); QCOMPARE(currentYx.size(), 1);
        diagnostics->filter("RX", "01 01 03 00 01 00 01 00 00 01");
        QTRY_COMPARE(diagnostics->table()->rowCount(), masterMode ? 1 : 0);
        diagnostics->filter("", "");
        QTcpSocket *current = nullptr;
        for (auto *peer : peers) { peer->readAll(); if (peer->localAddress().toIPv4Address() == QHostAddress("127.0.0.3").toIPv4Address()) current = peer; }
        QVERIFY(current); QVERIFY(n->currentClient()->sendRemoteControl(1, true)); QTRY_VERIFY(current->bytesAvailable() > 0);
        for (auto *peer : peers) if (peer != current) QCOMPARE(peer->bytesAvailable(), qint64(0));
        current->disconnectFromHost(); QTRY_VERIFY(!n->currentClient()->isConnected()); QVERIFY(n->active104());
        QVERIFY(!n->currentClient()->sendRemoteControl(1, true));
        n->disconnect104(); QTRY_VERIFY(!n->active104());
        if (masterMode) { QVERIFY(diagnostics->count()>0); n->setField("activeChannel", 0); QCOMPARE(diagnostics->count(), 0); }
        const auto saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.client.ip.isEmpty()); QCOMPARE(saved.client.channels.size(), 4);
    }
    void boundedDiagnosticRecords()
    {
        MasterStationLogModel model; MasterStationLogFilter filter; filter.setSourceModel(&model);
        model.append("RX", ""); QCOMPARE(model.rowCount(), 0);
        for (int i=0; i<2005; ++i) model.append(i%2 ? "TX" : "RX", QString::number(i));
        QCOMPARE(model.rowCount(), 2000); QCOMPARE(model.dropped(), 5);
        QCOMPARE(model.data(model.index(0), Qt::UserRole+3).toString(), QString("5"));
        filter.filter("RX", "2004"); QCOMPARE(filter.rowCount(), 1);
        filter.filter("TX", "2004"); QCOMPARE(filter.rowCount(), 0);
        model.append("事件", QString(5000, 'a')); QCOMPARE(model.rowCount(), 2000);
        QVERIFY(model.data(model.index(1999), Qt::UserRole+3).toString().endsWith("（已截断）"));
        filter.filter("事件", "AAA"); QCOMPARE(filter.rowCount(), 1);
        QVERIFY(!model.data(model.index(1999), Qt::UserRole+1).toString().isEmpty());
        model.clear(); QCOMPARE(model.rowCount(), 0); QCOMPARE(model.dropped(), 0); QCOMPARE(filter.rowCount(), 0);
    }
    void standalonePointTableParsing()
    {
        ProjectFixture f;
        const auto rcd = MasterStationPointImport::read(f.rcd());
        QVERIFY2(rcd.error.isEmpty(), qPrintable(rcd.error)); QCOMPARE(rcd.points.size(), 5);
        QCOMPARE(rcd.points[2].ioa, quint32(0x4014)); QCOMPARE(rcd.points[4].type, 4);
        const auto excel = MasterStationPointImport::read(f.master());
        QVERIFY2(excel.error.isEmpty(), qPrintable(excel.error)); QCOMPARE(excel.points.size(), 3);
        QCOMPARE(excel.points[1].ioa, quint32(0x4001));
        for (const QString &path : {QString("/missing/points.rcd"), f.write("bad.rcd", "not a point table"),
                                   f.write("empty.xlsx", {}), f.write("wrong.txt", "text")}) {
            const auto failed = MasterStationPointImport::read(path);
            QVERIFY(!failed.error.isEmpty()); QVERIFY(failed.points.isEmpty());
        }
        QFile source(f.rcd()); QVERIFY(source.open(QIODevice::ReadOnly)); const auto bytes = source.readAll();
        const auto duplicate = MasterStationPointImport::read(f.write("duplicate.rcd", QByteArray(bytes).replace("# 2 3 ", "# 2 7 ")));
        QVERIFY(duplicate.error.contains("重复")); QVERIFY(duplicate.points.isEmpty());
        const auto invalid = MasterStationPointImport::read(f.write("invalid.rcd", QByteArray(bytes).replace("# 9 7 ", "# 9 16777216 ")));
        QVERIFY(!invalid.error.isEmpty()); QVERIFY(invalid.points.isEmpty());
        QByteArray boundary = "<!Entity=RCD>\n<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n";
        for (int n=1; n<=10001; ++n) boundary += "# " + QByteArray::number(n) + " " + QByteArray::number(n) + " IED/Ref signal NULL SinglePoint Positive true NULL\n";
        boundary += "</遥信转发信息>\n";
        const auto tooMany = MasterStationPointImport::read(f.write("large.rcd", boundary));
        QVERIFY(tooMany.error.contains("10000")); QVERIFY(tooMany.points.isEmpty());
        boundary.replace("# 10001 10001 IED/Ref signal NULL SinglePoint Positive true NULL\n", "");
        const auto maximum = MasterStationPointImport::read(f.write("maximum.rcd", boundary));
        QVERIFY(maximum.error.isEmpty()); QCOMPARE(maximum.points.size(), 10000);
        QFile large(f.source.filePath("oversize.rcd")); QVERIFY(large.open(QIODevice::WriteOnly)); QVERIFY(large.resize(64*1024*1024+1)); large.close();
        QVERIFY(MasterStationPointImport::read(large.fileName()).error.contains("64 MiB"));
    }
    void pointNamesAndUnreceivedValues()
    {
        MasterStationValues model;
        model.replace({{1, 7, "信号A"}, {2, 7, "电流"}, {3, 7, "开关"}, {4, 7, "定值"}});
        QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.data(model.index(0), Qt::UserRole+3).toString(), QString("待接收"));
        QCOMPARE(model.data(model.index(0), Qt::UserRole+4).toString(), QString("—"));
        QCOMPARE(model.data(model.index(2), Qt::UserRole+3).toString(), QString("命令点"));
        QVERIFY(model.receive(1, 7, "1", 0, {}));
        QCOMPARE(model.data(model.index(0), Qt::UserRole+8).toString(), QString("信号A"));
        QCOMPARE(model.data(model.index(1), Qt::UserRole+3).toString(), QString("待接收"));
        QVERIFY(model.receive(1, 99, "0", 0x80, {})); QCOMPARE(model.rowCount(), 5);
        QCOMPARE(model.data(model.index(4), Qt::UserRole+8).toString(), QString("未关联点名"));
        model.clear(); QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.data(model.index(0), Qt::UserRole+6).toULongLong(), 0ULL);
        QCOMPARE(model.data(model.index(0), Qt::UserRole+8).toString(), QString("信号A"));
    }
    void standalonePointTableSession()
    {
        ProjectFixture f; QVERIFY(f.init());
        ChannelConfigStore configs; configs.setDatabase(f.db); configs.createTables();
        QSqlQuery q(f.db); QVERIFY(q.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready());
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor()); QVERIFY(monitor);
        monitor->loadPointTable(QUrl::fromLocalFile(f.rcd()));
        QVERIFY(monitor->loading()); monitor->loadPointTable(QUrl::fromLocalFile(f.master()));
        QTRY_COMPARE(monitor->count(), 5);
        QCOMPARE(monitor->source(), QString("points.rcd")); QVERIFY(!imports.canImportCime());
        monitor->search("信号A"); QCOMPARE(monitor->table()->rowCount(), 1); monitor->search("");
        monitor->loadPointTable(QUrl::fromLocalFile(f.write("bad.rcd", "bad")));
        QTRY_VERIFY(!monitor->loading()); QCoreApplication::processEvents();
        QCOMPARE(monitor->count(), 5); QCOMPARE(monitor->source(), QString("points.rcd"));
        monitor->loadPointTable(QUrl("https://example.com/points.rcd")); QVERIFY(monitor->message().contains("本地"));
        monitor->clear(); QCOMPARE(monitor->count(), 5);
        QVERIFY(q.exec("SELECT COUNT(*) FROM project_file")); QVERIFY(q.next()); QCOMPARE(q.value(0).toInt(), 0);
        QVERIFY(q.exec("SELECT COUNT(*) FROM master_point")); QVERIFY(q.next()); QCOMPARE(q.value(0).toInt(), 0);
        monitor->loadPointTable(QUrl::fromLocalFile(f.master()));
        imports.closeProject(); QVERIFY(!imports.hasProject());
        QTRY_VERIFY(!monitor->loading()); QCoreApplication::processEvents();
        QCOMPARE(monitor->count(), 0); QVERIFY(monitor->source().isEmpty());
    }
    void masterMonitorSession()
    {
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery q(f.db); QVERIFY(q.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready());
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor()); QVERIFY(monitor);
        monitor->interrogate(); QVERIFY(monitor->message().contains("先连接"));
        n->currentYx(1, true, 0, {}); QCOMPARE(monitor->count(), 0);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        n->setField("port104", server.serverPort());
        for (int i=0; i<4; ++i) n->setChannel(i, i==0, "127.0.0.1");
        n->connect104(); QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable()>=6); peer->readAll();
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(monitor->connected());
        monitor->loadPointTable(QUrl::fromLocalFile(f.rcd())); QVERIFY(!monitor->loading()); QVERIFY(monitor->message().contains("断开"));
        peer->write(QByteArray::fromHex("680e0000000001010300010001000001")); peer->flush();
        QTRY_COMPARE(monitor->count(), 1);
        QCOMPARE(monitor->table()->data(monitor->table()->index(0, 0), Qt::UserRole+3).toString(), QString("1"));
        n->currentYc(1, 12.5f, 0x80, {}); QCOMPARE(monitor->count(), 2);
        n->currentYx(1, false, 0, {}); QCOMPARE(monitor->count(), 2);
        QCOMPARE(monitor->table()->data(monitor->table()->index(0, 0), Qt::UserRole+6).toULongLong(), 2ULL);
        QCOMPARE(monitor->table()->data(monitor->table()->index(1, 0), Qt::UserRole+4).toString(), QString("0X80"));
        n->currentYx(0x1000000, true, 0, {}); QCOMPARE(monitor->count(), 2);
        monitor->search("遥测"); QCOMPARE(monitor->table()->rowCount(), 1);
        monitor->search("missing"); QCOMPARE(monitor->table()->rowCount(), 0);
        monitor->search(""); QCOMPARE(monitor->table()->rowCount(), 2);
        workflow.setCurrentPage(3);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QTRY_VERIFY(find(window->contentItem(), "page_master_monitor"));
        QTest::qWait(100); workflow.setTheme(2); QCoreApplication::processEvents();
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
        peer->readAll(); monitor->interrogate(); QTRY_VERIFY(peer->bytesAvailable()>0);
        for (quint32 ioa=2; ioa<=10001; ++ioa) n->currentYx(ioa, true, 0, {});
        QCOMPARE(monitor->count(), 10000); QVERIFY(monitor->message().contains("10000"));
        n->currentYx(1, true, 0, {});
        QCOMPARE(monitor->table()->data(monitor->table()->index(0, 0), Qt::UserRole+3).toString(), QString("1"));
        monitor->clear(); n->currentYx(1, true, 0, {}); n->currentYc(1, 1, 0, {});
        n->disconnect104(); QTRY_VERIFY(!monitor->connected());
        QCOMPARE(monitor->count(), 2); n->currentYx(2, true, 0, {}); QCOMPARE(monitor->count(), 2);
        n->setField("activeChannel", 1); QCOMPARE(monitor->count(), 0);
        monitor->clear(); QCOMPARE(monitor->count(), 0);
        imports.closeProject(); QVERIFY(!imports.hasProject()); QCOMPARE(monitor->count(), 0);
    }
    void mmsServerLifecycle()
    {
        QTemporaryFile scd; QVERIFY(scd.open());
        const QByteArray model = R"(<SCL><IED name="IED1"><AccessPoint name="S1"><Server>
<LDevice inst="LD0"><LN0 lnClass="LLN0" inst="" lnType="ln0">
<DataSet name="ds"><FCDA ldInst="LD0" lnClass="LLN0" doName="Ind" daName="stVal" fc="ST"/></DataSet>
<ReportControl name="report" buffered="false" datSet="ds" confRev="1" bufTime="0" intgPd="0">
<TrgOps dchg="true" gi="true"/><OptFields seqNum="true" reasonCode="true" dataSet="true" dataRef="true"/>
<RptEnabled max="1"/></ReportControl></LN0></LDevice></Server></AccessPoint></IED>
<DataTypeTemplates><LNodeType id="ln0" lnClass="LLN0"><DO name="Ind" type="sps"/></LNodeType>
<DOType id="sps" cdc="SPS"><DA name="stVal" bType="BOOLEAN" fc="ST" dchg="true"/>
<DA name="q" bType="Quality" fc="ST"/><DA name="t" bType="Timestamp" fc="ST"/>
<DA name="setVal" bType="INT32" fc="SP"/></DOType></DataTypeTemplates></SCL>)";
        QCOMPARE(scd.write(model), qint64(model.size())); QVERIFY(scd.flush());
        QTcpServer portProbe; QVERIFY(portProbe.listen(QHostAddress::LocalHost, 0));
        const auto port = portProbe.serverPort(); portProbe.close();
        using Server = PowerComm::Iec61850::Iec61850Server;
        Server server;
        server.setScdFile(scd.fileName()); server.setIedFilter({"IED1"});
        server.setIedBindings({{"127.0.0.1", "IED1", "A", "S1"}});
        QVERIFY(server.startServer("127.0.0.1", port));
        QTRY_COMPARE_WITH_TIMEOUT(server.state(), Server::Running, 5000);
        QTcpSocket peer; peer.connectToHost(QHostAddress::LocalHost, port);
        QTRY_COMPARE(peer.state(), QAbstractSocket::ConnectedState);
        server.stopServer(); QTRY_COMPARE_WITH_TIMEOUT(server.state(), Server::Stopped, 5000);
        QVERIFY(server.shutdownAndWait(5000));
    }
    void repositoryFailuresAndRollback()
    {
        ProjectFixture f; QVERIFY(configure(f));
        auto original = ChannelConfigRepository::read(f.directory.path()); QVERIFY(original.error.isEmpty());
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), original.client, original.server, false).isEmpty());
        QLockFile lock(f.directory.filePath(".qmlimport.lock")); QVERIFY(lock.tryLock());
        QVERIFY(!ChannelConfigRepository::save(f.directory.path(), original.client, original.server, false).isEmpty()); lock.unlock();
        QSqlQuery q(f.db); QVERIFY(q.exec("CREATE TRIGGER reject_config BEFORE UPDATE ON iec104_config BEGIN SELECT RAISE(ABORT,'injected'); END"));
        auto changed = original.client; changed.remotePort = 3000;
        QVERIFY(!ChannelConfigRepository::save(f.directory.path(), changed, original.server, false).isEmpty());
        QCOMPARE(ChannelConfigRepository::read(f.directory.path()).client.remotePort, original.client.remotePort);
        QVERIFY(q.exec("DROP TABLE protocol_61850_config")); QVERIFY(!ChannelConfigRepository::read(f.directory.path()).error.isEmpty());
    }
    void helperTransport_data()
    {
        QTest::addColumn<QString>("mode");
        for (const auto &mode : {"success", "failure", "continuous", "missing-program"})
            QTest::newRow(mode) << QString(mode);
    }
    void helperTransport()
    {
        QFETCH(QString, mode);
        QString requestPath;
        QmlNetworkOperation operation(nullptr, [&](QProcess *process, const QString &request) {
            requestPath = request;
            process->start(mode == "missing-program" ? "/nonexistent/pmg-helper" : QCoreApplication::applicationFilePath(),
                           {"--fake-network-helper", mode, request});
        });
        ReceiverNetworkPlan plan;
        plan.legs = {{"A", "eth0", "255.255.255.0", {"192.0.2.10", "192.0.2.11"}, {{"192.0.2.21", "eth0"}}}};
        QSignalSpy finished(&operation, &QmlNetworkOperation::finished);
        QSignalSpy sync(&operation, &QmlNetworkOperation::timeSyncStatus);
        operation.start(plan, {}, 1102);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.first().first().toBool(), mode == "success" || mode == "continuous");
        QVERIFY(!operation.busy()); QVERIFY(!QFile::exists(requestPath));
        if (mode == "continuous") { QVERIFY(!sync.isEmpty()); operation.stopTimeSync(); }
        QTest::qWait(20); QCOMPARE(finished.size(), 1);
    }
    void qmlPage()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());
        fillServer(n); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *addChannel = find(window->contentItem(), "btn_network_add_channel"); QVERIFY(addChannel);
        auto *active = find(window->contentItem(), "cmb_network_active"); QVERIFY(active);
        QTRY_COMPARE(active->property("count").toInt(), 1);
        QVERIFY(!find(window->contentItem(), "le_network_104_1"));
        for (int count = 2; count <= 4; ++count) {
            QVERIFY(QMetaObject::invokeMethod(addChannel, "clicked"));
            QTRY_COMPARE(active->property("count").toInt(), count);
            QVERIFY(find(window->contentItem(), QString("le_network_104_%1").arg(count - 1)));
        }
        QVERIFY(!addChannel->isEnabled());
        auto *dual = find(window->contentItem(), "btn_network_dual"); QVERIFY(dual);
        QVERIFY(QMetaObject::invokeMethod(dual, "clicked")); QVERIFY(n->fields().value("dual").toBool());
        QVERIFY(find(window->contentItem(), "cmb_network_card_b")->isVisible());
        auto *single = find(window->contentItem(), "btn_network_single"); QVERIFY(single);
        QVERIFY(QMetaObject::invokeMethod(single, "clicked")); QVERIFY(!n->fields().value("dual").toBool());
        QVERIFY(!find(window->contentItem(), "cmb_network_card_b")->isVisible());
        auto *protocol = find(window->contentItem(), "btn_network_protocol"); QVERIFY(protocol); QVERIFY(!protocol->property("expanded").toBool());
        QVERIFY(QMetaObject::invokeMethod(protocol, "clicked")); QVERIFY(protocol->property("expanded").toBool());
        QVERIFY(QMetaObject::invokeMethod(protocol, "clicked"));
        auto *add = find(window->contentItem(), "btn_network_add_receiver"); QVERIFY(add); QVERIFY(QMetaObject::invokeMethod(add, "clicked"));
        QCOMPARE(n->receivers().size(), 3);
        auto *remove = find(window->contentItem(), "btn_network_remove_receiver_2"); QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked")); QCOMPARE(n->receivers().size(), 2);
        auto *all = find(window->contentItem(), "btn_network_ied_all"); QVERIFY(all); QVERIFY(QMetaObject::invokeMethod(all, "clicked"));
        QCOMPARE(n->fields().value("selectedCount").toInt(), 0); QVERIFY(QMetaObject::invokeMethod(all, "clicked"));
        auto *start = find(window->contentItem(), "btn_network_start_server"); QVERIFY(start); QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog); QVERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject")); QVERIFY(n->preview().isEmpty());
        workflow.setTheme(2); QCoreApplication::processEvents(); workflow.setTheme(0);
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
        if (!capture.isEmpty()) {
            window->resize(1920,1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture));
            window->resize(1200,1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".medium.png"));
            n->setField("dual", true); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".dual.png"));
            workflow.setTheme(2); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".dark.png"));
            window->resize(820,1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".narrow.png"));
        }
        for (const auto &warning : warnings) qWarning() << warning;
        QCOMPARE(warnings.size(), 0);
    }
};
int main(int argc, char **argv)
{
    if (argc >= 4 && QByteArray(argv[1]) == "--fake-network-helper") {
        QCoreApplication app(argc, argv);
        QFile request(app.arguments().at(3));
        if (!request.open(QIODevice::ReadOnly) || !QJsonDocument::fromJson(request.readAll()).isObject()) return 2;
        request.close();
        if (app.arguments().at(2) == "failure") { std::fputs("simulated helper failure", stderr); return 1; }
        if (app.arguments().at(2) == "continuous") {
            std::fputs("{\"event\":\"ready\",\"feedback\":{\"timeSync\":{\"success\":true,\"offsetMs\":12,\"delayMs\":2}}}\n", stdout);
            std::fflush(stdout);
            char buffer[64]; std::fgets(buffer, sizeof(buffer), stdin);
        } else { std::fputs("{}", stdout); std::fflush(stdout); }
        return 0;
    }
    QGuiApplication app(argc, argv);
    QmlNetworkTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "qmlnetworktest.moc"
