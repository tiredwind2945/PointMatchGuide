#include <QStandardPaths>
#include "platform/network/common/networkinterfacequery.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include <QSet>
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/qmlpointmatchtransport.h"
#include "ui/qml/states/masterstationmonitor.h"
#include "ui/qml/states/masterstationdiagnostics.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "store/configuration/channelconfigstore.h"
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTcpServer>
#include <QTcpSocket>
#include <QLockFile>
#include <QScopeGuard>
#include <QDir>
#include <cstdio>
#include <QJsonDocument>
#include <QJsonArray>
#include <QMetaProperty>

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
        n->setReceiver(0, "ip", "192.0.2.21");
        if (n->receivers().size() > 1) n->setReceiver(1, "ip", "203.0.113.30");
    }
    static QQuickItem *find(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name) return root;
        for (auto *child : root->childItems()) if (auto *item = find(child, name)) return item;
        return nullptr;
    }
    static bool showNetworkPage(QQuickWindow *window, WorkflowState &workflow)
    {
        // Isolate page rendering from the separate workflow prerequisite tests.
        auto *binding = window->findChild<QObject *>("binding_workflow_navigation");
        if (!binding || !binding->setProperty("when", false)) return false;
        auto navigation = workflow.navigation();
        if (navigation.size() < 3) return false;
        auto networkPage = navigation[2].toMap(); networkPage.insert("available", true); navigation[2] = networkPage;
        workflow.setNavigation(navigation); workflow.setCurrentPage(2);
        return workflow.currentPage() == 2;
    }
    static QVariantMap channelDiagnostic(NetworkPageState *state, int index)
    {
        for (const auto &value : state->property("channelDiagnostics").toList()) {
            const auto row = value.toMap();
            if (row.value("index").toInt() == index) return row;
        }
        return {};
    }
    static bool showNetworkCard(QQuickItem *flick, QQuickItem *card)
    {
        if (!flick || !card || !card->isVisible()) return false;
        QCoreApplication::processEvents();
        const qreal contentTop = flick->mapFromScene(card->mapToScene(QPointF())).y()
            + flick->property("contentY").toReal();
        const qreal maximum = qMax<qreal>(0, flick->property("contentHeight").toReal() - flick->height());
        if (!flick->setProperty("contentY", qBound<qreal>(0, contentTop, maximum))) return false;
        QCoreApplication::processEvents();
        if (card->height() > flick->height()) return true;
        const qreal visibleTop = flick->mapFromScene(card->mapToScene(QPointF())).y();
        return visibleTop >= -1 && visibleTop + card->height() <= flick->height() + 1;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void timeSyncModeDefaults_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("savedSync"); QTest::addColumn<bool>("expectedSync");
        QTest::newRow("station-new") << QString("station_remote_check") << -1 << true;
        QTest::newRow("station-saved-disabled") << QString("station_remote_check") << 0 << false;
        QTest::newRow("station-saved-enabled") << QString("station_remote_check") << 1 << true;
        QTest::newRow("master-match") << QString("master_station_point_match") << -1 << false;
        QTest::newRow("sequence") << QString("sequence_forwarding") << -1 << false;
        QTest::newRow("master-simulation") << QString("master_station_simulation") << -1 << false;
    }
    void timeSyncModeDefaults()
    {
        QFETCH(QString, mode); QFETCH(int, savedSync); QFETCH(bool, expectedSync);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        if (savedSync >= 0) {
            auto saved = ChannelConfigRepository::read(fixture.directory.path()); QVERIFY(saved.error.isEmpty());
            saved.server.timeSync = Iec61850TimeSyncConfigPolicy::modeName(savedSync != 0);
            saved.server.sntpServer = "192.0.2.100"; saved.server.sntpInterface = "eth0";
            QVERIFY(ChannelConfigRepository::save(fixture.directory.path(), saved.client, saved.server, true).isEmpty());
        }
        const auto before = fixture.rows("SELECT * FROM protocol_61850_config");
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        QCOMPARE(n->fields().value("sync").toBool(), expectedSync);
        QCOMPARE(n->timeSyncStatus(), expectedSync ? QString("已启用 · 随服务端启动对时") : QString("未启用 · 使用本地时钟"));
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *toggle = find(window->contentItem(), "btn_network_sntp");
        auto *details = find(window->contentItem(), "grp_network_sntp_details");
        auto *enabled = find(window->contentItem(), "chk_network_sntp"); QVERIFY(toggle && details && enabled);
        const bool expanded = mode == "station_remote_check";
        QCOMPARE(toggle->property("expanded").toBool(), expanded);
        QCOMPARE(details->isVisible(), expanded); QCOMPARE(enabled->property("checked").toBool(), expectedSync);
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QCOMPARE(toggle->property("expanded").toBool(), !expanded);
        n->setField("sntpIp", "192.0.2.101");
        QCOMPARE(toggle->property("expanded").toBool(), !expanded);
        imports.refresh(); QTRY_VERIFY(!imports.busy() && n->ready());
        QCOMPARE(n->fields().value("sync").toBool(), expectedSync);
        QCOMPARE(toggle->property("expanded").toBool(), expanded);
        QCOMPARE(details->isVisible(), expanded);
        QCOMPARE(fixture.rows("SELECT * FROM protocol_61850_config"), before);
        QVERIFY(!n->activeServer()); QVERIFY(!n->active104()); QVERIFY(warnings.isEmpty());
    }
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
    void interfaceNotificationsAreIndependent()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QVector<NetworkInterfaceInfo> interfaces;
        for (int i = 0; i < 128; ++i) {
            NetworkInterfaceInfo info;
            info.name = QString("eth%1").arg(i);
            info.ip = QString("192.0.2.%1").arg(i + 1);
            info.netmask = "255.255.255.0";
            interfaces.append(info);
        }
        ImportPageState imports;
        NetworkPageState state(&imports, {}, {}, [&interfaces] { return interfaces; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        QCOMPARE(state.interfaces().size(), 128);
        const auto property = state.metaObject()->property(state.metaObject()->indexOfProperty("interfaces"));
        QCOMPARE(property.notifySignal().name(), QByteArray("interfacesChanged"));
        QSignalSpy notifications(&state, &NetworkPageState::interfacesChanged);
        QVERIFY(notifications.isValid());

        state.setField("netcard", "eth7");
        QCOMPARE(state.fields().value("netcard").toString(), QString("eth7"));
        if (state.fields().value("directLinkSupported").toBool()) {
            state.setField("directLink", true);
            QVERIFY(state.fields().value("directLink").toBool());
            state.setReceiver(0, "directInterface", "eth42");
            QCOMPARE(state.receivers().first().toMap().value("directInterface").toString(), QString("eth42"));
            state.addReceiver();
            const int last = state.receivers().size() - 1;
            state.removeReceiver(last);
            QCOMPARE(state.receivers().size(), last);
            state.setField("directLink", false);
            QVERIFY(!state.fields().value("directLink").toBool());
            state.setField("directLink", true);
            QVERIFY(state.fields().value("directLink").toBool());
        }
        QCOMPARE(notifications.size(), 0);
        const auto selectedFields = state.fields();
        const auto selectedReceivers = state.receivers();

        state.refreshInterfaces();
        QCOMPARE(notifications.size(), 0);
        auto added = interfaces.first(); added.name = "eth128";
        interfaces.append(added); state.refreshInterfaces();
        QCOMPARE(notifications.size(), 1); QCOMPARE(state.interfaces().size(), 129);
        interfaces[0].ip = "198.51.100.1"; state.refreshInterfaces();
        QCOMPARE(notifications.size(), 2);
        QCOMPARE(state.interfaces().first().toMap().value("ip").toString(), QString("198.51.100.1"));
        state.refreshInterfaces(); QCOMPARE(notifications.size(), 2);
        interfaces.clear(); state.refreshInterfaces();
        QCOMPARE(notifications.size(), 3); QVERIFY(state.interfaces().isEmpty());
        state.refreshInterfaces(); QCOMPARE(notifications.size(), 3);
        QCOMPARE(state.fields(), selectedFields);
        QCOMPARE(state.receivers(), selectedReceivers);
    }
    void defaultNetworkInterface_data()
    {
        QTest::addColumn<QStringList>("cards");
        QTest::addColumn<QStringList>("addresses");
        QTest::addColumn<QString>("savedCard");
        QTest::addColumn<QString>("expectedCard");
        QTest::addColumn<QString>("expectedIp");
        QTest::newRow("prefers-ipv4") << QStringList{"eth0", "eth1", "eth2"}
            << QStringList{"", "192.0.2.10", "198.51.100.10"} << QString()
            << QString("eth1") << QString("192.0.2.10");
        QTest::newRow("first-configured") << QStringList{"eth0", "eth1"}
            << QStringList{"192.0.2.10", "198.51.100.10"} << QString()
            << QString("eth0") << QString("192.0.2.10");
        QTest::newRow("all-unconfigured") << QStringList{"eth0", "eth1"}
            << QStringList{"", ""} << QString() << QString("eth0") << QString();
        QTest::newRow("no-interfaces") << QStringList() << QStringList()
            << QString() << QString() << QString();
        QTest::newRow("filtered-interfaces") << QStringList{"docker0", " "}
            << QStringList{"192.0.2.10", "198.51.100.10"} << QString() << QString() << QString();
        QTest::newRow("ignores-virtual-ipv4") << QStringList{"docker0", "eth0", "eth1"}
            << QStringList{"192.0.2.10", "", "198.51.100.10"} << QString()
            << QString("eth1") << QString("198.51.100.10");
        QTest::newRow("saved-unconfigured") << QStringList{"eth0", "eth1"}
            << QStringList{"", "192.0.2.10"} << QString("eth0")
            << QString("eth0") << QString("203.0.113.10");
        QTest::newRow("saved-missing") << QStringList{"eth0", "eth1"}
            << QStringList{"", "192.0.2.10"} << QString("eth9")
            << QString("eth9") << QString("203.0.113.10");
    }
    void defaultNetworkInterface()
    {
        QFETCH(QStringList, cards);
        QFETCH(QStringList, addresses);
        QFETCH(QString, savedCard);
        QFETCH(QString, expectedCard);
        QFETCH(QString, expectedIp);
        ProjectFixture f; QVERIFY(configure(f));
        if (!savedCard.isEmpty()) {
            ChannelConfigStore store; store.setDatabase(f.db);
            auto config = store.loadProtocol61850Config(1);
            config.netcard = savedCard;
            config.localIp = expectedIp;
            config.localMask = "255.255.0.0";
            QVERIFY(store.saveProtocol61850Config(1, config));
        }
        QVector<NetworkInterfaceInfo> interfaces;
        for (int i = 0; i < cards.size(); ++i) {
            NetworkInterfaceInfo info;
            info.name = cards[i]; info.ip = addresses[i];
            if (!info.ip.isEmpty()) info.netmask = "255.255.255.0";
            interfaces.append(info);
        }
        ImportPageState imports;
        NetworkPageState state(&imports, {}, {}, [&interfaces] { return interfaces; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(state.ready());
        QCOMPARE(state.fields().value("netcard").toString(), expectedCard);
        QCOMPARE(state.fields().value("ip").toString(), expectedIp);
        const QString expectedMask = !savedCard.isEmpty() ? QString("255.255.0.0")
            : expectedIp.isEmpty() ? QString() : QString("255.255.255.0");
        QCOMPARE(state.fields().value("mask").toString(), expectedMask);
        QVERIFY(state.fields().value("netcardB").toString().isEmpty());
        QVERIFY(state.fields().value("sntpCard").toString().isEmpty());

        // Refresh must preserve both the loaded selection and manually edited addresses.
        const auto loadedFields = state.fields();
        for (auto &info : interfaces) info.ip = "198.51.100.20";
        state.refreshInterfaces(); QCOMPARE(state.fields(), loadedFields);
        if (!state.interfaces().isEmpty()) {
            state.setField("netcard", state.interfaces().first().toMap().value("name"));
            state.setField("ip", "203.0.113.20"); state.setField("mask", "255.255.0.0");
            const auto editedFields = state.fields();
            interfaces.clear(); state.refreshInterfaces();
            QCOMPARE(state.fields(), editedFields);
        }
    }
#ifdef Q_OS_LINUX
    void directReceiverDefaultPersistsOnlyWhenSaved()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        ImportPageState imports;
        NetworkPageState state(&imports);
        const auto reopen = [&] {
            imports.closeProject();
            imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
            return QTest::qWaitFor([&] { return state.ready() && !imports.busy(); });
        };
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        QCOMPARE(state.receivers().size(), 1);
        const auto original = state.receivers().first();
        QSignalSpy fieldsChanged(&state, &NetworkPageState::fieldsChanged);
        state.setField("directLink", true);
        QVERIFY(!fieldsChanged.isEmpty());
        QCOMPARE(state.receivers().size(), 2);
        QCOMPARE(state.receivers().first(), original);
        const auto added = state.receivers().last().toMap();
        QCOMPARE(added.value("role").toString(), QString("remote"));
        QVERIFY(added.value("enabled").toBool());
        QVERIFY(added.value("ip").toString().isEmpty());
        QVERIFY(added.value("directInterface").toString().isEmpty());
        state.setField("directLink", true);
        QCOMPARE(state.receivers().size(), 2);
        state.removeReceiver(1);
        state.setField("directLink", false); state.setField("directLink", true);
        QCOMPARE(state.receivers().size(), 1);

        // Closing without saving discards both the default and the visit marker.
        QVERIFY(reopen());
        QCOMPARE(state.receivers().size(), 1);
        state.setField("directLink", true);
        QCOMPARE(state.receivers().size(), 2);
        state.removeReceiver(1); state.setField("directLink", false);
        fillServer(&state); state.setField("sync", false);
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        state.confirmNetwork(false);
        QVERIFY(reopen());
        QCOMPARE(state.receivers().size(), 1);
        state.setField("directLink", true);
        QCOMPARE(state.receivers().size(), 1);
    }

    void directReceiverDefaultDoesNotChangeExistingMultipleReceivers()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        ImportPageState imports; NetworkPageState state(&imports);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.addReceiver();
        state.setReceiver(1, "role", "backend");
        state.setReceiver(1, "ip", "203.0.113.30");
        const auto before = state.receivers();
        state.setField("directLink", true);
        QCOMPARE(state.receivers(), before);
        state.removeReceiver(1);
        state.setField("directLink", false); state.setField("directLink", true);
        QCOMPARE(state.receivers().size(), 1);
        state.setField("directLink", false);
        fillServer(&state); state.setField("sync", false);
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        state.confirmNetwork(false);
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        QCOMPARE(state.receivers().size(), 1);
        state.setField("directLink", true);
        QCOMPARE(state.receivers().size(), 1);
    }

    void directCarrierSelection()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QVector<NetworkInterfaceInfo> interfaces;
        NetworkInterfaceInfo first; first.name = "eth1"; first.ip = "192.0.2.10"; first.netmask = "255.255.255.0";
        NetworkInterfaceInfo second; second.name = "eth2"; second.ip = "192.0.2.20"; second.netmask = "255.255.255.0";
        interfaces << first << second;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {}, [&interfaces] { return interfaces; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.setField("netcard", "switch0"); state.setField("ip", "192.0.2.30"); state.setField("mask", "255.255.255.0");
        state.setField("sync", true); state.setField("sntpIp", "192.0.2.90"); state.setField("sntpCard", "eth2");
        state.setReceiver(0, "enabled", "false");
        state.addReceiver(); state.setReceiver(1, "ip", "192.0.2.21"); state.setReceiver(1, "directInterface", "eth1");
        state.addReceiver(); state.setReceiver(2, "ip", "192.0.2.22"); state.setReceiver(2, "directInterface", "eth2");
        state.setField("directLink", true);

        // Missing and stale selections, as well as unconfigured addresses, cannot start a plan.
        state.setReceiver(1, "directInterface", ""); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(state.serverMessage().contains("选择直连网卡"));
        state.setReceiver(1, "directInterface", "missing0"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(state.serverMessage().contains("不存在"));
        state.setReceiver(1, "directInterface", "eth1");
        interfaces[0].ip.clear(); state.startServer();
        QVERIFY(state.preview().isEmpty());
        QVERIFY(state.serverMessage().contains("本机 IPv4 地址不能为空。"));
        QVERIFY(state.serverMessage().contains("请在系统中配置该网卡"));
        QVERIFY(!state.serverMessage().contains("双直连"));
        interfaces[0].ip = first.ip; interfaces[0].netmask.clear(); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(state.serverMessage().contains("掩码"));
        interfaces[0].netmask = first.netmask;
        state.setReceiver(1, "enabled", "false"); state.setReceiver(2, "enabled", "false"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(state.serverMessage().contains("启用"));
        state.setReceiver(1, "enabled", "true"); state.setReceiver(2, "enabled", "true");

        // Each active peer needs its own card and must share the selected carrier subnet.
        state.setReceiver(2, "directInterface", "eth1"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(!state.serverMessage().isEmpty());
        state.setReceiver(2, "directInterface", "eth2"); state.setReceiver(2, "ip", "198.51.100.22"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(!state.serverMessage().isEmpty());
        state.setReceiver(2, "ip", "192.0.2.22");

        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        QVERIFY(state.preview().contains("承载网卡 eth1"));
        QVERIFY(state.preview().contains("192.0.2.21/32 → eth1"));
        QVERIFY(state.preview().contains("192.0.2.22/32 → eth2"));
        QVERIFY(!state.preview().contains("192.0.2.90"));
        auto saved = ChannelConfigRepository::read(fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.server.netcard, QString("switch0")); QCOMPARE(saved.server.localIp, QString("192.0.2.30"));
        QCOMPARE(saved.server.localMask, QString("255.255.255.0")); QCOMPARE(saved.server.timeSync, QString("SNTP"));
        const auto carrier = QJsonDocument::fromJson(saved.server.receiverNetworkJson.toUtf8())
                                 .object().value("directCarrier").toObject();
        QCOMPARE(carrier.value("leg").toString(), QString("A"));
        QCOMPARE(carrier.value("interface").toString(), QString("eth1"));
        QCOMPARE(carrier.value("ip").toString(), QString("192.0.2.10"));
        QCOMPARE(carrier.value("mask").toString(), QString("255.255.255.0"));
        Iec61850ReceiverConfig config;
        QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &config));
        QVERIFY(config.directLink); QCOMPARE(config.receivers.size(), 3);
        QCOMPARE(config.receivers[1].directInterface, QString("eth1")); QCOMPARE(config.receivers[2].directInterface, QString("eth2"));
        state.confirmNetwork(false); state.setField("directLink", false);
        QCOMPARE(state.fields().value("netcard").toString(), QString("switch0"));
        QCOMPARE(state.fields().value("ip").toString(), QString("192.0.2.30"));
        QVERIFY(state.fields().value("sync").toBool());
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        QVERIFY(state.fields().value("directLink").toBool());
        QCOMPARE(state.receivers()[2].toMap().value("directInterface").toString(), QString("eth2"));
        state.setField("directLink", false); state.setField("sync", false);
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        QVERIFY(state.preview().contains("承载网卡 switch0"));
        saved = ChannelConfigRepository::read(fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        QVERIFY(!QJsonDocument::fromJson(saved.server.receiverNetworkJson.toUtf8()).object().contains("directCarrier"));
        state.confirmNetwork(false);
    }

    void directCarrierMultipleAddresses()
    {
        const QString subnet = "192.0.2.";
        ProjectFixture fixture; QVERIFY(configure(fixture));
        NetworkInterfaceInfo carrier; carrier.name = "eth1";
        carrier.ip = "203.0.113.10"; carrier.netmask = "255.255.255.0";
        carrier.ipv4Entries = {{carrier.ip, carrier.netmask},
                               {"203.0.113.20", "255.255.255.0"},
                               {subnet + "9", "255.0.255.0"},
                               {subnet + "10", "255.255.255.0"},
                               {subnet + "11", "255.255.255.128"}};
        NetworkInterfaceInfo second; second.name = "eth2";
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {},
                               [&] { return QVector<NetworkInterfaceInfo>{carrier, second}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.setField("directLink", true);
        state.setReceiver(0, "ip", subnet + "21");
        state.setReceiver(1, "ip", subnet + "22");
        state.setReceiver(0, "directInterface", "eth1");
        state.setReceiver(1, "directInterface", "eth2");

        // Neither a different subnet nor an invalid mask can satisfy the plan.
        const auto candidates = carrier.ipv4Entries;
        carrier.ipv4Entries = {candidates[0], candidates[1], candidates[2]};
        state.startServer();
        QVERIFY(state.preview().isEmpty());
        QVERIFY(state.serverMessage().contains("无法使用直连承载网卡 eth1 的任何 IPv4"));

        // Select the first complete match, retaining its own mask; later matches do not block it.
        carrier.ipv4Entries = candidates;
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        const auto saved = ChannelConfigRepository::read(fixture.directory.path());
        QVERIFY(saved.error.isEmpty());
        const auto selected = QJsonDocument::fromJson(saved.server.receiverNetworkJson.toUtf8())
                                  .object().value("directCarrier").toObject();
        QCOMPARE(selected.value("leg").toString(), QString("A"));
        QCOMPARE(selected.value("ip").toString(), subnet + "10");
        QCOMPARE(selected.value("mask").toString(), QString("255.255.255.0"));
        state.confirmNetwork(false);

        // With several matching addresses, preserve the existing first-address behavior.
        carrier.ipv4Entries = {{subnet + "11", "255.255.255.128"},
                               {subnet + "10", "255.255.255.0"}};
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        const auto reordered = ChannelConfigRepository::read(fixture.directory.path());
        QVERIFY(reordered.error.isEmpty());
        const auto first = QJsonDocument::fromJson(reordered.server.receiverNetworkJson.toUtf8())
                               .object().value("directCarrier").toObject();
        QCOMPARE(first.value("ip").toString(), subnet + "11");
        QCOMPARE(first.value("mask").toString(), QString("255.255.255.128"));
        state.confirmNetwork(false);
    }

    void unifiedDirectStartupPreparesCurrentCarrierOnce()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        NetworkInterfaceInfo card; card.name = "eth1"; card.ip = "192.0.2.10"; card.netmask = "255.255.255.0";
        int reads = 0;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {}, [&] {
            ++reads; return QVector<NetworkInterfaceInfo>{card};
        });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.setChannel(0, true, "127.0.0.1");
        state.setField("sync", false);
        state.setField("directLink", true);
        state.setReceiver(0, "ip", "192.0.2.21");
        state.setReceiver(0, "directInterface", "eth1");
        if (state.receivers().size() > 1) state.setReceiver(1, "enabled", "false");
        QSignalSpy started(&state, &NetworkPageState::serviceStartupStarted);
        QSignalSpy invalid(&state, &NetworkPageState::configurationInvalid);
        card.ip.clear(); reads = 0;
        state.establishChannels();
        QCOMPARE(reads, 1); QCOMPARE(started.size(), 0); QCOMPARE(invalid.size(), 1);
        QVERIFY(state.preview().isEmpty()); QVERIFY(!state.busy());
        card.ip = "192.0.2.10"; reads = 0;
        state.establishChannels();
        QCOMPARE(reads, 1); QCOMPARE(started.size(), 1);
        QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        QVERIFY(state.preview().contains("eth1"));
        state.confirmNetwork(false);
    }
#endif
    void recoverySummary()
    {
        const QJsonObject address{{"kind", "address"}, {"key", "192.0.2.11"}, {"original", QJsonValue(QJsonValue::Null)},
            {"applied", QJsonObject{{"dev", "eth0"}, {"local", "192.0.2.11"}}}};
        const QJsonObject route{{"kind", "route"}, {"key", "203.0.113.30"}, {"original", QJsonValue(QJsonValue::Null)},
            {"applied", QJsonObject{{"dev", "eth0"}, {"dst", "203.0.113.30/32"}}}};
        const QJsonObject state{{"version", 1}, {"phase", "committed"}, {"resources", QJsonArray{address, route}}};
        auto snapshot = ManagedNetworkRecovery::fromState(state);
        QVERIFY(snapshot.known); QCOMPARE(snapshot.resources.size(), 2); QVERIFY(snapshot.needsRecovery());
        QVERIFY(snapshot.preview().contains("eth0")); QVERIFY(snapshot.preview().contains("192.0.2.11"));
        QVERIFY(snapshot.preview().contains("203.0.113.30")); QVERIFY(snapshot.preview().contains("之前工程"));
        QVERIFY(!ManagedNetworkRecovery::fromState({}).needsRecovery());
        auto borrowed = address; borrowed.insert("original", address.value("applied"));
        QVERIFY(!ManagedNetworkRecovery::fromState({{"version",1},{"phase","committed"},{"resources",QJsonArray{borrowed}}}).needsRecovery());
        // Even an interrupted cleanup must remain visible until its privileged transaction completes.
        const QJsonObject change{{"kind", "address"}, {"key", "192.0.2.11"}, {"before", address.value("applied")}, {"after", QJsonValue(QJsonValue::Null)}};
        snapshot = ManagedNetworkRecovery::fromState({{"version",1},{"phase","pending"},{"previous",state},{"changes",QJsonArray{change}}});
        QVERIFY(snapshot.known); QCOMPARE(snapshot.resources.size(), 2); QVERIFY(snapshot.preview().contains("未完成事务"));
    }
    void invalidRecoverySummary_data()
    {
        QTest::addColumn<QJsonObject>("state");
        QTest::newRow("version") << QJsonObject{{"version",2},{"phase","committed"},{"resources",QJsonArray{}}};
        QTest::newRow("missing-resources") << QJsonObject{{"version",1},{"phase","committed"}};
        QTest::newRow("malformed-resource") << QJsonObject{{"version",1},{"phase","committed"},{"resources",QJsonArray{QJsonObject{{"kind","address"}}}}};
        QTest::newRow("pending-missing-previous") << QJsonObject{{"version",1},{"phase","pending"},{"changes",QJsonArray{}}};
        const QJsonObject change{{"kind","address"},{"key","192.0.2.11"},{"before",QJsonValue(QJsonValue::Null)},{"after",QJsonObject{{"dev","eth0"}}}};
        QTest::newRow("duplicate-pending") << QJsonObject{{"version",1},{"phase","pending"},
            {"previous",QJsonObject{{"version",1},{"phase","committed"},{"resources",QJsonArray{}}}},{"changes",QJsonArray{change,change}}};
    }
    void invalidRecoverySummary()
    {
        QFETCH(QJsonObject, state);
        const auto snapshot = ManagedNetworkRecovery::fromState(state);
        QVERIFY(!snapshot.known); QVERIFY(snapshot.needsRecovery()); QVERIFY(!snapshot.error.isEmpty());
        QVERIFY(snapshot.preview().contains("无法预先列出明细"));
    }
    void recoveryConfirmationAndCompletion()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        ManagedNetworkRecoverySnapshot snapshot{true, {}, {QStringLiteral("辅助 IP：192.0.2.11 · 网卡 eth0")}};
        QString mode = "failure"; int launches = 0;
        NetworkPageState n(&imports, [&]{return snapshot;}, [&](QProcess *process, const QString &path) {
            ++launches;
            if (mode == "success") snapshot = {};
            process->start(QCoreApplication::applicationFilePath(), {"--fake-network-helper", mode, path});
        });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n.ready());
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        n.restoreNetwork(); QVERIFY(n.recoveryPreview()); QVERIFY(n.preview().contains("192.0.2.11"));
        n.confirmNetwork(false); QVERIFY(n.preview().isEmpty()); QCOMPARE(launches, 0);
        QVERIFY(n.message().contains("已取消清理")); QVERIFY(n.recoveryPending());
        n.restoreNetwork(); snapshot.resources.append("回程路由：203.0.113.30 · 网卡 eth0");
        n.confirmNetwork(true); QCOMPARE(launches, 0); QVERIFY(n.preview().contains("203.0.113.30"));
        QVERIFY(n.message().contains("范围已变化"));
        n.confirmNetwork(true); QCOMPARE(launches, 1); QVERIFY(n.serverStatus().contains("正在清理"));
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QTRY_VERIFY(!n.busy()); QVERIFY(n.serverStatus().contains("清理失败")); QVERIFY(n.recoveryPending()); QVERIFY(!n.activeServer());
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        mode = "success"; n.restoreNetwork(); n.confirmNetwork(true); QTRY_VERIFY(!n.busy());
        QCOMPARE(launches, 2); QVERIFY(!n.recoveryPending()); QVERIFY(n.serverStatus().contains("已清理")); QVERIFY(!n.activeServer());
        QVERIFY(n.message().contains("已清理")); QVERIFY(!n.message().contains("已应用"));
        n.restoreNetwork(); QVERIFY(n.preview().isEmpty()); QVERIFY(n.message().contains("没有待清理")); QCOMPARE(launches, 2);
    }
    void recoveryQml()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports; WorkflowState workflow;
        ManagedNetworkRecoverySnapshot snapshot;
        NetworkPageState n(&imports, [&]{return snapshot;});
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n.ready());
        workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items){ warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *loader = find(window->contentItem(), "page_network"); QVERIFY(loader);
        auto *page = loader->property("item").value<QObject *>(); QVERIFY(page);
        QVERIFY(page->setProperty("network", QVariant::fromValue(&n)));
        auto *cleanup = find(window->contentItem(), "btn_network_cleanup"); QVERIFY(cleanup); QVERIFY(!cleanup->isVisible());
        snapshot.resources = {"辅助 IP：192.0.2.11 · 网卡 eth0", "回程路由：203.0.113.30 · 网卡 eth0"};
        n.refreshRecovery(); QVERIFY(cleanup->isVisible()); QVERIFY(cleanup->isEnabled());
        const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
        if (!capture.isEmpty()) { window->resize(1920,1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".cleanup.png")); }
        QVERIFY(QMetaObject::invokeMethod(cleanup, "clicked")); QVERIFY(n.recoveryPreview());
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool()); QCOMPARE(dialog->property("title").toString(), QString("清理临时网络配置"));
        auto *cancel = find(window->contentItem(), "btn_network_preview_cancel"); QVERIFY(cancel);
        auto *confirm = find(window->contentItem(), "btn_network_preview_confirm"); QVERIFY(confirm);
        QTRY_VERIFY(cancel->mapToScene(QPointF()).x() > window->width() / 2);
        QTRY_VERIFY(confirm->mapToScene(QPointF()).x() > cancel->mapToScene(QPointF()).x());
        QCOMPARE(confirm->property("text").toString(), QString("确认清理"));
        QVERIFY(n.preview().contains("保留原有网络配置"));
        if (!capture.isEmpty()) { QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".cleanupdialog.png")); }
        snapshot.resources.append("网卡启用状态：eth0");
        QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool()); QVERIFY(n.preview().contains("网卡启用状态"));
        QVERIFY(n.message().contains("范围已变化")); QVERIFY(!n.busy());
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked")); QVERIFY(n.preview().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(cleanup, "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(n.preview().isEmpty());
        snapshot = {}; n.refreshRecovery(); QVERIFY(!cleanup->isVisible());
        snapshot.known = false; snapshot.error = "无法读取记录"; n.refreshRecovery(); QVERIFY(cleanup->isVisible());
        QCOMPARE(warnings.size(), 0);
    }
    void persistedMasterPoints()
    {
        ProjectFixture f; QVERIFY(f.init());
        ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        auto rcd = EngineeringImportTask::prepare(f.directory.path(), f.rcd(), 2); QVERIFY(rcd.isValid());
        QVERIFY(EngineeringImportTask::commit(rcd.prepared, {}, {10,20,30,40}).committed);
        auto result = MasterStationPointImport::readProject(f.directory.path());
        QVERIFY(result.error.contains("数据导入")); QVERIFY(result.points.isEmpty());
        QVERIFY(result.source.isEmpty()); // Optional RCD never replaces the master baseline.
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
        QVERIFY(query.exec("UPDATE master_point SET ioa=0 WHERE point_type=1"));
        imports.refresh();
        QTRY_VERIFY(!imports.busy() && !monitor->loading());
        QTRY_VERIFY(monitor->message().contains("非法 IOA"));
        QCOMPARE(monitor->count(), 0); QVERIFY(monitor->source().isEmpty());
        QVERIFY(query.exec("UPDATE master_point SET ioa=101 WHERE point_type=1"));
        imports.refresh();
        QTRY_VERIFY(!imports.busy() && network(imports)->ready() && !monitor->loading()); QTRY_COMPARE(monitor->count(), 3);
        // A target change starts a point snapshot read; closing must discard its late result.
        network(imports)->setField("asdu", 2); QVERIFY(monitor->loading());
        imports.closeProject();
        QTRY_VERIFY(!imports.busy() && !monitor->loading()); QCOMPARE(monitor->count(), 0); QVERIFY(monitor->source().isEmpty());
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
        QVERIFY(MasterStationPointImport::readProject(f.directory.path()).error.contains("数据导入"));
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
        QTest::addColumn<QString>("remoteName"); QTest::addColumn<QString>("headerTitle");
        QTest::addColumn<QString>("headerSubtitle"); QTest::addColumn<QString>("portLabel");
        QTest::addColumn<int>("maxChannels");
        QTest::newRow("station") << QString("station_remote_check") << true << true
            << QString("通信网关机 / 远动机") << QString("104 主站")
            << QString("连接通信网关机 / 远动机，接收遥信与遥测") << QString("104 服务端口") << 4;
        QTest::newRow("master-simulation") << QString("master_station_simulation") << true << false
            << QString("通信网关机 / 远动机") << QString("104 主站")
            << QString("连接通信网关机 / 远动机，接收遥信与遥测") << QString("104 服务端口") << 4;
        QTest::newRow("master-match") << QString("master_station_point_match") << true << true
            << QString("主站对点模块") << QString("104 主站对点接收")
            << QString("连接主站对点模块，接收初始化和测试点位") << QString("主站对点模块端口") << 1;
        QTest::newRow("sequence") << QString("sequence_forwarding") << false << true
            << QString() << QString() << QString() << QString() << 0;
        QTest::newRow("unknown") << QString("unknown_mode") << false << false
            << QString() << QString() << QString() << QString() << 0;
    }
    void accessDetailsReflectSelectedIedsAndNetworkConfiguration()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready());
        QCOMPARE(n->accessServiceState(), QString("stopped"));
        auto ieds = n->accessIeds(); QCOMPARE(ieds.size(), 2);
        for (const auto &item : ieds) {
            const auto ied = item.toMap();
            QVERIFY(!ied.value("name").toString().isEmpty());
            QVERIFY(!ied.value("connected").toBool()); QVERIFY(ied.value("sessions").toList().isEmpty());
            const auto legs = ied.value("legs").toList(); QCOMPARE(legs.size(), 2);
            QCOMPARE(legs[0].toMap().value("leg").toString(), QString("A"));
            QCOMPARE(legs[1].toMap().value("leg").toString(), QString("B"));
            QVERIFY(legs[0].toMap().value("enabled").toBool());
            QVERIFY(!legs[1].toMap().value("enabled").toBool());
        }
        QSignalSpy changes(n, &NetworkPageState::accessDetailsChanged);
        n->setField("dual", true);
        QVERIFY(!changes.isEmpty());
        for (const auto &item : n->accessIeds()) {
            const auto legs = item.toMap().value("legs").toList();
            QVERIFY(legs[0].toMap().value("enabled").toBool());
            QVERIFY(legs[1].toMap().value("enabled").toBool());
        }
        const auto removedName = ieds.first().toMap().value("name").toString();
        n->selectIed(removedName, false);
        ieds = n->accessIeds(); QCOMPARE(ieds.size(), 1);
        QVERIFY(ieds.first().toMap().value("name").toString() != removedName);
        n->selectIed(ieds.first().toMap().value("name").toString(), false);
        QVERIFY(n->accessIeds().isEmpty());
    }
    void modeSpecificNetwork()
    {
        QFETCH(QString, mode); QFETCH(bool, client); QFETCH(bool, server);
        QFETCH(QString, remoteName); QFETCH(QString, headerTitle); QFETCH(QString, headerSubtitle); QFETCH(QString, portLabel);
        QFETCH(int, maxChannels);
        ProjectFixture f; QVERIFY(f.init()); if (server) QVERIFY(f.importScd());
        ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState imports;
        auto *n = network(imports); QVERIFY(!n->channel104Supported()); QVERIFY(!n->serverSupported());
        QCOMPARE(n->max104Channels(), 0);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channel104Supported(), client); QCOMPARE(n->serverSupported(), server);
        QCOMPARE(n->max104Channels(), maxChannels);
        QCOMPARE(n->property("max104Channels").toInt(), maxChannels);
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
            n->removeChannel(0); n->removeChannel(1);
            n->setField("port104", 1404); n->setChannel(0, true, "127.0.0.1"); n->connect104();
            QCOMPARE(n->fields(), fields); QCOMPARE(n->channels(), channels); QVERIFY(!n->busy()); QVERIFY(!n->active104());
            QVERIFY(n->message().contains("不使用"));
        }
        QVERIFY(query.exec("SELECT COUNT(*) FROM iec104_config")); QVERIFY(query.next()); QCOMPARE(query.value(0).toInt(), 0);
        WorkflowState workflow; workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window); window->resize(1920, 1000);
        QVERIFY(showNetworkPage(window, workflow));
        auto *clientCard = find(window->contentItem(), "card_network_104"); QVERIFY(clientCard);
        auto *serverCard = find(window->contentItem(), "card_network_server"); QVERIFY(serverCard);
        QTRY_COMPARE(clientCard->isVisible(), client); QTRY_COMPARE(serverCard->isVisible(), server);
        auto *clientDetails = find(window->contentItem(), "btn_network_104_details"); QVERIFY(clientDetails);
        auto *clientDialog = window->findChild<QObject *>("dlg_network_104_details"); QVERIFY(clientDialog);
        QTRY_COMPARE(clientDetails->isVisible(), client);
        QVERIFY(!clientDialog->property("visible").toBool());
        if (client) {
            QVERIFY(clientDetails->isEnabled()); QVERIFY(!n->active104());
            QTest::qWait(50);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                clientDetails->mapToScene(QPointF(clientDetails->width() / 2, clientDetails->height() / 2)).toPoint());
            QTRY_VERIFY(clientDialog->property("visible").toBool());
            QVERIFY(!clientDetails->property("focusBorderVisible").toBool());
            QTRY_VERIFY(find(window->contentItem(), "lbl_network_104_detail_status_0"));
            QCOMPARE(find(window->contentItem(), "lbl_network_104_detail_status_0")->property("text").toString(), QString("未连接"));
            auto *close = find(window->contentItem(), "btn_network_104_details_close"); QVERIFY(close);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
            QTRY_VERIFY(!clientDialog->property("visible").toBool()); QTRY_VERIFY(clientDetails->hasActiveFocus());
            QVERIFY(!clientDetails->property("focusBorderVisible").toBool());
            auto *previous = clientDetails->nextItemInFocusChain(false); QVERIFY(previous && previous != clientDetails);
            previous->forceActiveFocus(Qt::OtherFocusReason); QTRY_VERIFY(previous->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_Tab);
            QTRY_VERIFY(clientDetails->hasActiveFocus()); QTRY_VERIFY(clientDetails->property("focusBorderVisible").toBool());
            QTest::keyClick(window, Qt::Key_Space); QTRY_VERIFY(clientDialog->property("visible").toBool());
            QTest::keyClick(window, Qt::Key_Escape); QTRY_VERIFY(!clientDialog->property("visible").toBool());
            QTRY_VERIFY(clientDetails->hasActiveFocus()); QTRY_VERIFY(clientDetails->property("focusBorderVisible").toBool());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                clientDetails->mapToScene(QPointF(clientDetails->width() / 2, clientDetails->height() / 2)).toPoint());
            QTRY_VERIFY(clientDialog->property("visible").toBool());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
            QTRY_VERIFY(!clientDialog->property("visible").toBool()); QTRY_VERIFY(clientDetails->hasActiveFocus());
            QVERIFY(!clientDetails->property("focusBorderVisible").toBool());
        }
        auto *iedCount = find(window->contentItem(), "lbl_network_ied_count"); QVERIFY(iedCount);
        QTRY_COMPARE(iedCount->isVisible(), server);
        auto *iedDetails = find(window->contentItem(), "btn_network_ieds"); QVERIFY(iedDetails);
        auto *iedSearch = find(window->contentItem(), "le_network_ied_search"); QVERIFY(iedSearch);
        auto *iedAll = find(window->contentItem(), "btn_network_ied_all"); QVERIFY(iedAll);
        QTRY_COMPARE(iedDetails->isVisible(), server);
        QVERIFY(!iedSearch->isVisible()); QVERIFY(!iedAll->isVisible());
        QVERIFY(iedDetails->setProperty("expanded", true));
        QTRY_COMPARE(iedSearch->isVisible(), server); QTRY_COMPARE(iedAll->isVisible(), server);
        if (server) {
            for (int index = 0; index < receivers.size(); ++index) {
                auto *type = find(window->contentItem(), "cmb_network_receiver_type_" + QString::number(index));
                QVERIFY(type);
                const bool backend = receivers[index].toMap().value("role").toString() == "backend";
                QCOMPARE(type->property("currentText").toString(), backend ? QString("监控后台") : QString("通信网关机 / 远动机"));
            }
            QCOMPARE(n->receivers(), receivers);
            QVERIFY(!n->ieds().isEmpty());
            QTRY_VERIFY(find(window->contentItem(), "chk_network_ied_0"));
            auto *ied = find(window->contentItem(), "chk_network_ied_0");
            QVERIFY(ied->isVisible());
            QCOMPARE(ied->property("checked").toBool(), n->ieds().first().toMap().value("selected").toBool());
        } else {
            auto *ied = find(window->contentItem(), "chk_network_ied_0");
            QVERIFY(!ied || !ied->isVisible());
        }
        QVERIFY(iedDetails->setProperty("expanded", false));
        QTRY_VERIFY(!iedSearch->isVisible()); QTRY_VERIFY(!iedAll->isVisible());
        auto *sessionDetails = find(window->contentItem(), "btn_network_sessions"); QVERIFY(sessionDetails);
        auto *mmsLoader = window->findChild<QObject *>("loader_mms_diagnostics"); QVERIFY(mmsLoader);
        QTRY_COMPARE(sessionDetails->isVisible(), server);
        if (server) {
            QVERIFY(n->sessions().isEmpty()); QVERIFY(!n->activeServer()); QVERIFY(sessionDetails->isEnabled());
            QTRY_VERIFY(sessionDetails->width() > 0 && sessionDetails->height() > 0);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                sessionDetails->mapToScene(QPointF(sessionDetails->width() / 2, sessionDetails->height() / 2)).toPoint());
            QQuickWindow *diagnostics = nullptr;
            QTRY_VERIFY((diagnostics = qobject_cast<QQuickWindow *>(mmsLoader->property("item").value<QObject *>())) != nullptr);
            QTRY_VERIFY(diagnostics->isVisible());
            auto *sessionsDialog = find(diagnostics->contentItem(), "pnl_network_sessions"); QVERIFY(sessionsDialog);
            auto *summary = find(diagnostics->contentItem(), "lbl_network_sessions_summary"); QVERIFY(summary);
            QVERIFY(summary->property("text").toString().contains("未启动"));
            auto *list = find(diagnostics->contentItem(), "lsv_network_sessions_ieds"); QVERIFY(list);
            QTRY_COMPARE(list->property("count").toInt(), 2);
            auto *search = find(diagnostics->contentItem(), "le_network_sessions_search"); QVERIFY(search);
            QVERIFY(search->setProperty("text", "IED2"));
            QTRY_COMPARE(list->property("count").toInt(), 1);
            QCOMPARE(sessionsDialog->property("currentIed").toMap().value("name").toString(), QString("IED2"));
            QTRY_VERIFY(find(diagnostics->contentItem(), "grp_network_sessions_network_a"));
            QTRY_VERIFY(find(diagnostics->contentItem(), "grp_network_sessions_network_b"));
            QVERIFY(search->setProperty("text", "no-such-ied"));
            QTRY_COMPARE(list->property("count").toInt(), 0);
            auto *empty = find(diagnostics->contentItem(), "lbl_network_sessions_empty"); QVERIFY(empty);
            QVERIFY(empty->isVisible()); QVERIFY(empty->property("text").toString().contains("没有匹配"));
            diagnostics->close(); window->requestActivate(); QTRY_VERIFY(window->isActive());
            QTRY_VERIFY(sessionDetails->hasActiveFocus());
            sessionDetails->forceActiveFocus(); QTest::keyClick(window, Qt::Key_Space);
            QTRY_VERIFY(diagnostics->isVisible());
            QTest::keyClick(diagnostics, Qt::Key_Escape); QTRY_VERIFY(!diagnostics->isVisible());
            window->requestActivate(); QTRY_VERIFY(window->isActive()); QTRY_VERIFY(sessionDetails->hasActiveFocus());
        }
        auto *communication = find(window->contentItem(), "lbl_workflow_communication"); QVERIFY(communication);
        const auto communicationText = communication->property("text").toString();
        if (client) QVERIFY(communicationText.contains(QString("104 已连接 0 / %1").arg(maxChannels)));
        else QVERIFY(!communicationText.contains("104 已连接"));
        if (client) {
            const bool masterMatch = mode == "master_station_point_match";
            const QString channelName = masterMatch ? remoteName : QString("104 通道");
            auto *header = find(window->contentItem(), "grp_network_104_header"); QVERIFY(header);
            QCOMPARE(header->property("title").toString(), headerTitle);
            QCOMPARE(header->property("subtitle").toString(), headerSubtitle);
            auto *port = find(window->contentItem(), "grp_network_104_port"); QVERIFY(port);
            QCOMPARE(port->property("label").toString(), portLabel);
            auto *asdu = find(window->contentItem(), "grp_network_104_asdu"); QVERIFY(asdu);
            QCOMPARE(asdu->property("label").toString(), QString("公共地址（CA）"));
            auto *protocol = find(window->contentItem(), "btn_network_protocol"); QVERIFY(protocol);
            QVERIFY(!protocol->property("expanded").toBool());
            auto *timeout = find(window->contentItem(), "grp_network_104_timeout"); QVERIFY(timeout);
            auto *timeoutHelp = find(window->contentItem(), "lbl_network_104_timeout_help"); QVERIFY(timeoutHelp);
            auto *asduInput = find(window->contentItem(), "le_network_asdu"); QVERIFY(asduInput);
            auto *asduHelp = window->findChild<QObject *>("tip_le_network_asdu_help"); QVERIFY(asduHelp);
            auto *offsetInput = find(window->contentItem(), "le_network_receive_ioa_offset"); QVERIFY(offsetInput);
            auto *offsetHelp = window->findChild<QObject *>("tip_le_network_receive_ioa_offset_help"); QVERIFY(offsetHelp);
            QVERIFY(!find(window->contentItem(), "lbl_network_104_asdu_help"));
            QVERIFY(!find(window->contentItem(), "lbl_network_104_ioa_offset_help"));
            QVERIFY(!find(window->contentItem(), "lbl_network_104_shared"));
            QVERIFY(!timeout->isVisible()); QVERIFY(!timeoutHelp->isVisible());
            QVERIFY(!asduHelp->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(protocol, "clicked"));
            QTRY_VERIFY(protocol->property("expanded").toBool());
            QTRY_VERIFY(port->isVisible()); QTRY_VERIFY(asdu->isVisible());
            QTRY_COMPARE(offsetInput->isVisible(), masterMatch);
            QCOMPARE(timeout->property("label").toString(), QString("命令确认超时（ms）"));
            QTRY_COMPARE(timeout->isVisible(), !masterMatch);
            QTRY_COMPARE(timeoutHelp->isVisible(), !masterMatch);
            QCOMPARE(timeoutHelp->property("text").toString(), QString("仅用于遥控/遥调的命令确认，不影响连接或点值转发。"));
            QCOMPARE(asduHelp->property("text").toString(), masterMatch
                ? QString("公共地址（CA）应与主站对点模块发送的测试数据一致。")
                : QString("公共地址（CA）应与对端设备配置一致。"));
            QCOMPARE(offsetHelp->property("text").toString(), QString("匹配地址 = 报文 IOA + 偏移。点表地址比报文大 1 时填 1。"));
            auto *addresses = find(window->contentItem(), "lbl_network_104_addresses"); QVERIFY(addresses);
            QCOMPARE(addresses->property("text").toString(), remoteName + "地址");
            QVERIFY(n->addressInputError("104", "999.0.2.1").contains(remoteName));
            auto *scope = find(window->contentItem(), "lbl_network_104_channel_scope"); QVERIFY(scope);
            QTRY_VERIFY(scope->isVisible());
            const auto scopeText = scope->property("text").toString();
            QCOMPARE(scopeText, QString("填写") + remoteName + QString("的 IP。本机出口由系统自动选择。"));
            auto *activeSection = find(window->contentItem(), "grp_network_active"); QVERIFY(activeSection);
            auto *active = find(window->contentItem(), "cmb_network_active"); QVERIFY(active);
            QVERIFY(!activeSection->isVisible()); QVERIFY(!active->isVisible());
            const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
            if (!capture.isEmpty()) {
                QTest::qWait(100);
                QVERIFY(window->grabWindow().save(capture + "." + mode + ".protocol.png"));
                window->resize(1280, 900); QTest::qWait(100);
                QVERIFY(window->grabWindow().save(capture + "." + mode + ".protocol.medium.png"));
                window->resize(820, 900); QTest::qWait(100);
                QVERIFY(window->grabWindow().save(capture + "." + mode + ".protocol.narrow.png"));
                window->resize(1920, 1000); QTest::qWait(100);
            }
            QVERIFY(QMetaObject::invokeMethod(protocol, "clicked"));
            QTRY_VERIFY(!protocol->property("expanded").toBool());
            QVERIFY(!timeout->isVisible()); QVERIFY(!timeoutHelp->isVisible());
            QVERIFY(!asduHelp->property("visible").toBool());
            QVERIFY(scope->isVisible());
            auto *channel = find(window->contentItem(), "chk_network_104_0"); QVERIFY(channel);
            QCOMPARE(channel->property("text").toString(), channelName + " 1");
            auto *ip = find(window->contentItem(), "le_network_104_0"); QVERIFY(ip);
            QCOMPARE(ip->property("placeholderText").toString(), masterMatch ? QString("填写主站对点模块 IP 地址") : QString("填写对端 104 服务 IP"));
            auto *add = find(window->contentItem(), "btn_network_add_channel"); QVERIFY(add);
            if (masterMatch) {
                QVERIFY(!add->isVisible()); QVERIFY(!add->isEnabled());
                QVERIFY(QMetaObject::invokeMethod(add, "clicked"));
                const auto single = n->channels(); n->removeChannel(0);
                QCOMPARE(n->channelCount(), 1);
                QCOMPARE(n->channels(), single);
                auto *remove = find(window->contentItem(), "btn_network_remove_channel_0");
                QVERIFY(!remove || !remove->isVisible());
                QVERIFY(!activeSection->isVisible()); QVERIFY(!active->isVisible());
                QVERIFY(!find(window->contentItem(), "chk_network_104_1"));
            } else {
                auto *remove = find(window->contentItem(), "btn_network_remove_channel_0"); QVERIFY(remove);
                QVERIFY(remove->isVisible()); QVERIFY(!remove->isEnabled());
                QCOMPARE(add->property("text").toString(), QString("添加 104 通道"));
                QVERIFY(add->isVisible()); QVERIFY(add->isEnabled());
                QVERIFY(QMetaObject::invokeMethod(add, "clicked")); QTRY_COMPARE(n->channelCount(), 2);
                QTRY_VERIFY(activeSection->isVisible()); QTRY_VERIFY(active->isVisible());
                QTRY_COMPARE(active->property("currentText").toString(), channelName + " 1");
                auto *activeRole = find(window->contentItem(), "lbl_network_active_role"); QVERIFY(activeRole);
                QTRY_VERIFY(activeRole->isVisible());
                QCOMPARE(activeRole->property("text").toString(), QString("当前对点通道"));
                auto *secondChannel = find(window->contentItem(), "chk_network_104_1"); QVERIFY(secondChannel);
                QCOMPARE(secondChannel->property("text").toString(), channelName + " 2");
                n->setChannel(0, true, "192.0.2.1"); n->setChannel(1, true, "192.0.2.2");
                n->setField("activeChannel", 1);
                auto *removeFirst = find(window->contentItem(), "btn_network_remove_channel_0"); QVERIFY(removeFirst);
                QTRY_VERIFY(removeFirst->isEnabled());
                if (!capture.isEmpty()) {
                    QTest::qWait(100);
                    QVERIFY(window->grabWindow().save(capture + "." + mode + ".channels.png"));
                    window->resize(1280, 900); QTest::qWait(100);
                    QVERIFY(window->grabWindow().save(capture + "." + mode + ".channels.medium.png"));
                    window->resize(820, 900); QTest::qWait(100);
                    QVERIFY(window->grabWindow().save(capture + "." + mode + ".channels.narrow.png"));
                    window->resize(1920, 1000);
                }
                QTest::qWait(100);
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                    removeFirst->mapToScene(QPointF(removeFirst->width() / 2, removeFirst->height() / 2)).toPoint());
                QTRY_COMPARE(n->channelCount(), 1);
                QCOMPARE(n->channels()[0].toMap().value("ip").toString(), QString("192.0.2.2"));
                QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
                QTRY_VERIFY(([&] {
                    auto *remainingRemove = find(window->contentItem(), "btn_network_remove_channel_0");
                    return remainingRemove && !remainingRemove->isEnabled();
                })());
                QTRY_VERIFY(([&] {
                    auto *remainingIp = find(window->contentItem(), "le_network_104_0");
                    return remainingIp && remainingIp->property("text").toString() == "192.0.2.2";
                })());
                QVERIFY(!activeSection->isVisible());
                QVERIFY(!find(window->contentItem(), "le_network_104_1"));
            }
            QVERIFY(scope->isVisible()); QCOMPARE(scope->property("text").toString(), scopeText);
            n->setChannel(0, true, "999.0.2.1"); n->connect104();
            QCOMPARE(n->message(), QString("请填写完整且有效的 %1 IPv4 地址。").arg(remoteName));
            QVERIFY(!n->busy()); QVERIFY(!n->active104());
        }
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
        QCOMPARE(n->max104Channels(), 0);
    }
    void channelDiagnosticScope_data() { modeSpecificNetwork_data(); }
    void channelDiagnosticScope()
    {
        QFETCH(QString, mode); QFETCH(bool, client); QFETCH(int, maxChannels);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState imports;
        auto *n = network(imports); QVERIFY(n->property("channelDiagnostics").toList().isEmpty());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        QCOMPARE(n->property("channelDiagnostics").toList().size(), client ? 1 : 0);
        if (client) {
            n->setField("port104", 2504); n->setField("asdu", 27); n->setChannel(0, true, "192.0.2.10");
            if (maxChannels > 1) {
                n->addChannel(); n->addChannel();
                n->setChannel(1, false, "192.0.2.11"); n->setChannel(2, true, "192.0.2.12");
                n->setField("activeChannel", 2);
                const auto rows = n->property("channelDiagnostics").toList(); QCOMPARE(rows.size(), 2);
                QCOMPARE(rows[0].toMap().value("index").toInt(), 0); QCOMPARE(rows[1].toMap().value("index").toInt(), 2);
                QVERIFY(channelDiagnostic(n, 1).isEmpty());
                QVERIFY(!channelDiagnostic(n, 0).value("current").toBool()); QVERIFY(channelDiagnostic(n, 2).value("current").toBool());
                QCOMPARE(channelDiagnostic(n, 2).value("ip").toString(), QString("192.0.2.12"));
            } else QVERIFY(channelDiagnostic(n, 0).value("current").toBool());
            const auto first = channelDiagnostic(n, 0);
            QCOMPARE(first.value("ip").toString(), QString("192.0.2.10"));
            QCOMPARE(first.value("port").toInt(), 2504); QCOMPARE(first.value("asdu").toInt(), 27);
            QCOMPARE(first.value("status").toString(), QString("未连接"));
            QCOMPARE(first.value("txCount").toULongLong(), quint64(0)); QCOMPARE(first.value("rxCount").toULongLong(), quint64(0));
            QVERIFY(first.value("connectedAt").toString().isEmpty()); QVERIFY(first.value("lastTx").toString().isEmpty());
            QVERIFY(first.value("lastRx").toString().isEmpty()); QVERIFY(first.value("error").toString().isEmpty());
        }
        imports.closeProject(); QVERIFY(n->property("channelDiagnostics").toList().isEmpty());
    }
    void channelDiagnosticsTrackRealFramesAndReconnect()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        n->setField("port104", server.serverPort()); n->setField("asdu", 17);
        n->addChannel(); n->setChannel(0, true, "127.0.0.1"); n->setChannel(1, true, "127.0.0.2");
        n->connect104(); QTRY_VERIFY(!n->busy()); QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        QTRY_VERIFY(channelDiagnostic(n, 1).value("failed").toBool());
        QVERIFY(!channelDiagnostic(n, 1).value("error").toString().isEmpty());
        QCOMPARE(channelDiagnostic(n, 0).value("status").toString(), QString("连接中"));
        QVERIFY(channelDiagnostic(n, 0).value("connectedAt").toString().isEmpty());
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(channelDiagnostic(n, 0).value("connected").toBool());
        QCOMPARE(channelDiagnostic(n, 0).value("txCount").toULongLong(), quint64(1));
        QCOMPARE(channelDiagnostic(n, 0).value("rxCount").toULongLong(), quint64(1));
        QVERIFY(QDateTime::fromString(channelDiagnostic(n, 0).value("connectedAt").toString(), "yyyy-MM-dd HH:mm:ss").isValid());
        QSignalSpy notices(n, &NetworkPageState::channelDiagnosticsChanged), pageChanges(n, &NetworkPageState::changed);
        notices.clear(); pageChanges.clear();
        const auto beforeTx = QDateTime::currentDateTime(); n->currentClient()->sendTestFrame();
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680443000000"));
        QTRY_COMPARE(channelDiagnostic(n, 0).value("txCount").toULongLong(), quint64(2));
        const auto beforeRx = QDateTime::currentDateTime(); peer->write(QByteArray::fromHex("680483000000")); peer->flush();
        QTRY_COMPARE(channelDiagnostic(n, 0).value("rxCount").toULongLong(), quint64(2)); QTRY_VERIFY(!notices.isEmpty());
        QCOMPARE(pageChanges.size(), 0);
        const auto row = channelDiagnostic(n, 0);
        for (const auto &entry : {qMakePair(QString("lastTx"), beforeTx), qMakePair(QString("lastRx"), beforeRx)}) {
            const auto received = QDateTime::fromString(row.value(entry.first).toString(), "yyyy-MM-dd HH:mm:ss");
            QVERIFY(received.isValid()); QVERIFY(received.toSecsSinceEpoch() >= entry.second.toSecsSinceEpoch());
            QVERIFY(received.toSecsSinceEpoch() <= QDateTime::currentDateTime().toSecsSinceEpoch());
        }
        QCOMPARE(channelDiagnostic(n, 1).value("txCount").toULongLong(), quint64(0));
        QCOMPARE(channelDiagnostic(n, 1).value("rxCount").toULongLong(), quint64(0));
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window); window->resize(1440, 900);
        QVERIFY(showNetworkPage(window, workflow));
        auto *open = find(window->contentItem(), "btn_network_104_details"); QVERIFY(open); QVERIFY(open->isEnabled());
        QTest::qWait(50);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, open->mapToScene(QPointF(open->width() / 2, open->height() / 2)).toPoint());
        auto *dialog = window->findChild<QObject *>("dlg_network_104_details"); QVERIFY(dialog); QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(find(window->contentItem(), "lbl_network_104_detail_status_1"));
        const auto value = [&](const QString &field, int index) {
            auto *label = find(window->contentItem(), QString("lbl_network_104_detail_%1_%2").arg(field).arg(index));
            return label ? label->property("text").toString() : QString();
        };
        QCOMPARE(value("status", 0), QString("已连接")); QCOMPARE(value("status", 1), QString("连接失败"));
        QCOMPARE(value("ip", 0), QString("127.0.0.1")); QCOMPARE(value("ip", 1), QString("127.0.0.2"));
        QCOMPARE(value("port", 0), QString::number(server.serverPort())); QCOMPARE(value("asdu", 0), QString("17"));
        QCOMPARE(value("tx_count", 0), QString("2")); QCOMPARE(value("rx_count", 0), QString("2"));
        QCOMPARE(value("tx_count", 1), QString("0")); QCOMPARE(value("rx_count", 1), QString("0"));
        QCOMPARE(value("error", 1), channelDiagnostic(n, 1).value("error").toString());
        QCOMPARE(value("last_tx", 0), row.value("lastTx").toString()); QCOMPARE(value("last_rx", 0), row.value("lastRx").toString());
        auto *current = find(window->contentItem(), "lbl_network_104_detail_current_0"); QVERIFY(current); QVERIFY(current->isVisible());
        auto *other = find(window->contentItem(), "lbl_network_104_detail_current_1"); QVERIFY(other); QVERIFY(!other->isVisible());
        auto *detailsTab = find(window->contentItem(), "btn_network_104_details_tab"); QVERIFY(detailsTab);
        auto *logTab = find(window->contentItem(), "btn_network_104_log_tab"); QVERIFY(logTab);
        auto *details = find(window->contentItem(), "grp_network_104_details"); QVERIFY(details);
        auto *logs = find(window->contentItem(), "pnl_network_104_logs"); QVERIFY(logs);
        QVERIFY(details->isVisible()); QVERIFY(!logs->isVisible()); QVERIFY(!logs->property("active").toBool());
        auto *communication = qobject_cast<CommunicationDiagnosticsState *>(n->communication()); QVERIFY(communication);
        auto *controller = communication->logs();
        QTRY_VERIFY(controller->eventTotalCount() > 0); QTRY_VERIFY(controller->frameTotalCount() >= 4);
        const int eventCount = controller->eventTotalCount(), frameCount = controller->frameTotalCount();
        // A shortcut must replace stale scope, search and association filters so the
        // selected channel's records are visible even after using the other log view.
        QVERIFY(!controller->sessionOptions().isEmpty());
        controller->setChannelFilter("104-1");
        controller->setSessionFilter(controller->sessionOptions().first());
        controller->setEventSearchText("no matching event");
        controller->setFrameSearchText("no matching frame");
        controller->setFollowSelectedEvent(true);
        auto *channelLog = find(window->contentItem(), "btn_network_104_channel_log_1"); QVERIFY(channelLog);
        QVERIFY(QMetaObject::invokeMethod(channelLog, "clicked"));
        QTRY_VERIFY(logs->isVisible()); QVERIFY(logs->property("active").toBool()); QVERIFY(!details->isVisible());
        QCOMPARE(controller->channelFilter(), QString("104-2"));
        QVERIFY(controller->sessionFilter().isEmpty());
        QVERIFY(controller->eventSearchText().isEmpty()); QVERIFY(controller->frameSearchText().isEmpty());
        QVERIFY(!controller->followSelectedEvent());
        QTRY_VERIFY(controller->eventCount() > 0); QCOMPARE(controller->frameCount(), 0);
        auto *channelFilter = find(logs, "cmb_communicationlog_channel"); QVERIFY(channelFilter);
        QCOMPARE(channelFilter->property("filterValue").toString(), QString("104-2"));
        QVERIFY(QMetaObject::invokeMethod(channelFilter, "chosen", Q_ARG(QString, QString())));
        QTRY_VERIFY(controller->channelFilter().isEmpty());
        QTRY_COMPARE(controller->eventCount(), eventCount); QTRY_COMPARE(controller->frameCount(), frameCount);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            detailsTab->mapToScene(QPointF(detailsTab->width() / 2, detailsTab->height() / 2)).toPoint());
        QTRY_VERIFY(details->isVisible());
        auto *firstChannelLog = find(window->contentItem(), "btn_network_104_channel_log_0"); QVERIFY(firstChannelLog);
        QVERIFY(QMetaObject::invokeMethod(firstChannelLog, "clicked"));
        QTRY_VERIFY(logs->isVisible()); QCOMPARE(controller->channelFilter(), QString("104-1"));
        QTRY_COMPARE(controller->frameCount(), frameCount);
        QVERIFY(QMetaObject::invokeMethod(channelFilter, "chosen", Q_ARG(QString, QString())));
        QTRY_VERIFY(controller->channelFilter().isEmpty());
        QCOMPARE(logs->property("logController").value<QObject *>(), static_cast<QObject *>(controller));
        QVERIFY(find(logs, "lsv_communicationlog_events")); QVERIFY(find(logs, "lsv_communicationlog_frames"));
        auto *triage = find(logs, "btn_communicationlog_triage"); QVERIFY(triage); QVERIFY(!triage->isVisible());
        // This entry must supply its theme even before the separate log window is opened.
        for (const int theme : {0, 1, 2, 0}) {
            workflow.setTheme(theme);
            QTRY_COMPARE(logs->property("ink").value<QColor>(), window->property("ink").value<QColor>());
            QTRY_COMPARE(logs->property("ruleColor").value<QColor>(), window->property("edge").value<QColor>());
        }
        window->resize(820, 600);
        QTRY_COMPARE(window->width(), 820); QTRY_COMPARE(window->height(), 600);
        auto *more = find(logs, "btn_communicationlog_more"); QVERIFY(more); QVERIFY(more->isVisible());
        QCoreApplication::processEvents();
        const auto moreFits = [&] {
            const QPointF pos = more->mapToItem(logs, QPointF());
            return pos.x() >= 0 && pos.y() >= 0 && pos.x() + more->width() <= logs->width()
                && pos.y() + more->height() <= logs->height();
        };
        QVERIFY(moreFits());
        QVERIFY(!controller->sessionOptions().isEmpty());
        controller->setSessionFilter(controller->sessionOptions().first());
        auto *search = find(logs, "btn_communicationlog_search"); QVERIFY(search);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            search->mapToScene(QPointF(search->width() / 2, search->height() / 2)).toPoint());
        QTRY_VERIFY(logs->property("searchExpanded").toBool());
        QCoreApplication::processEvents();
        const QPointF morePosition = more->mapToItem(logs, QPointF());
        auto *scope = find(logs, "lbl_communicationlog_scope"); QVERIFY(scope);
        QVERIFY2(moreFits(), qPrintable(QString("more x=%1 width=%2; panel width=%3; scope width=%4")
                 .arg(morePosition.x()).arg(more->width()).arg(logs->width()).arg(scope->width())));
        auto *compactSession = find(logs, "cmb_communicationlog_session_compact"); QVERIFY(compactSession);
        QVERIFY(compactSession->isVisible());
        const QPointF compactPosition = compactSession->mapToItem(logs, QPointF());
        QVERIFY(compactPosition.x() >= 0 && compactPosition.x() + compactSession->width() <= logs->width());
        QCOMPARE(compactSession->property("filterValue").toString(), controller->sessionFilter());
        controller->setSessionFilter({});
        QVERIFY(logs->setProperty("searchExpanded", false));
        window->resize(1440, 900);
        communication->showLogs();
        auto *loader = window->findChild<QObject *>("loader_communication"); QVERIFY(loader);
        QQuickWindow *separateWindow = nullptr;
        QTRY_VERIFY((separateWindow = qobject_cast<QQuickWindow *>(loader->property("item").value<QObject *>())) != nullptr);
        QTRY_VERIFY(separateWindow->isVisible());
        auto *separateLogs = find(separateWindow->contentItem(), "pnl_communication_logs"); QVERIFY(separateLogs);
        QCOMPARE(separateLogs->property("logController").value<QObject *>(), static_cast<QObject *>(controller));
        controller->setChannelFilter("104-2");
        auto *separateChannelFilter = find(separateLogs, "cmb_communicationlog_channel"); QVERIFY(separateChannelFilter);
        QTRY_COMPARE(channelFilter->property("filterValue").toString(), QString("104-2"));
        QTRY_COMPARE(separateChannelFilter->property("filterValue").toString(), QString("104-2"));
        QVERIFY(QMetaObject::invokeMethod(separateChannelFilter, "chosen", Q_ARG(QString, QString())));
        QTRY_VERIFY(controller->channelFilter().isEmpty());
        QTRY_VERIFY(channelFilter->property("filterValue").toString().isEmpty());
        // The platform's offscreen plugin cannot reliably activate windows; exercise the
        // same activation signal emitted by the independent window when it gets focus.
        QVERIFY(QMetaObject::invokeMethod(separateWindow, "logViewActivated"));
        QTRY_VERIFY(separateLogs->property("active").toBool()); QVERIFY(!logs->property("active").toBool());
        QVERIFY(separateLogs->setProperty("searchExpanded", true));
        auto *separateSearch = find(separateLogs, "le_communicationlog_search"); QVERIFY(separateSearch);
        QVERIFY(separateSearch->setProperty("text", "pending search"));
        QVERIFY(QMetaObject::invokeMethod(separateSearch, "textEdited"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            detailsTab->mapToScene(QPointF(detailsTab->width() / 2, detailsTab->height() / 2)).toPoint());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            logTab->mapToScene(QPointF(logTab->width() / 2, logTab->height() / 2)).toPoint());
        QTRY_VERIFY(logs->property("active").toBool());
        QCOMPARE(controller->eventSearchText(), QString("pending search"));
        QCOMPARE(controller->frameSearchText(), QString("pending search"));
        QTest::qWait(250);
        QCOMPARE(controller->eventSearchText(), QString("pending search"));

        QVERIFY(QMetaObject::invokeMethod(separateWindow, "logViewActivated"));
        QTRY_VERIFY(separateLogs->property("active").toBool());
        QVERIFY(separateSearch->setProperty("text", "stale pending search"));
        QVERIFY(QMetaObject::invokeMethod(separateSearch, "textEdited"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            detailsTab->mapToScene(QPointF(detailsTab->width() / 2, detailsTab->height() / 2)).toPoint());
        QTRY_VERIFY(details->isVisible());
        QVERIFY(QMetaObject::invokeMethod(firstChannelLog, "clicked"));
        QTRY_VERIFY(logs->property("active").toBool());
        QTest::qWait(250);
        QCOMPARE(controller->channelFilter(), QString("104-1"));
        QVERIFY(controller->eventSearchText().isEmpty()); QVERIFY(controller->frameSearchText().isEmpty());
        QTRY_COMPARE(controller->frameCount(), frameCount);
        controller->setChannelFilter({});
        QVERIFY(QMetaObject::invokeMethod(separateWindow, "logViewActivated"));
        QTRY_VERIFY(separateLogs->property("active").toBool());
        controller->setPaused(true);
        QVERIFY(logs->property("logController").value<QObject *>()->property("paused").toBool());
        QVERIFY(separateLogs->property("logController").value<QObject *>()->property("paused").toBool());
        controller->setPaused(false);
        QCOMPARE(controller->eventTotalCount(), eventCount); QCOMPARE(controller->frameTotalCount(), frameCount);
        QVERIFY(n->active104()); QVERIFY(n->currentClient()->isConnected());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            detailsTab->mapToScene(QPointF(detailsTab->width() / 2, detailsTab->height() / 2)).toPoint());
        QTRY_VERIFY(details->isVisible()); QVERIFY(!logs->isVisible()); QVERIFY(!logs->property("active").toBool());
        QVERIFY(separateLogs->property("active").toBool());
        QVERIFY(n->currentClient()->isConnected());
        const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
        if (!capture.isEmpty()) {
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".104-details.png"));
        }
        n->currentClient()->sendTestFrame(); QTRY_VERIFY(peer->bytesAvailable() >= 6); peer->read(6);
        QTRY_COMPARE(value("tx_count", 0), QString("3")); QCOMPARE(value("tx_count", 1), QString("0"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            logTab->mapToScene(QPointF(logTab->width() / 2, logTab->height() / 2)).toPoint());
        QTRY_VERIFY(logs->property("active").toBool()); QVERIFY(!separateLogs->property("active").toBool());
        window->requestActivate(); QTRY_VERIFY(window->isActive());
        auto *close = find(window->contentItem(), "btn_network_104_details_close"); QVERIFY(close);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
        QTRY_VERIFY(!dialog->property("visible").toBool()); QTRY_VERIFY(open->hasActiveFocus());
        QVERIFY(!logs->property("active").toBool()); QTRY_VERIFY(separateLogs->property("active").toBool());
        QVERIFY(n->currentClient()->isConnected());
        QVERIFY(controller->eventTotalCount() >= eventCount); QVERIFY(controller->frameTotalCount() >= frameCount);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            open->mapToScene(QPointF(open->width() / 2, open->height() / 2)).toPoint());
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(details->isVisible()); QVERIFY(!logs->isVisible()); QVERIFY(!logs->property("active").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
        QTRY_VERIFY(!dialog->property("visible").toBool());
        separateWindow->close();
        n->disconnect104(); QTRY_VERIFY(!n->active104());
        for (const auto &item : n->property("channelDiagnostics").toList()) {
            const auto stopped = item.toMap();
            QCOMPARE(stopped.value("txCount").toULongLong(), quint64(0)); QCOMPARE(stopped.value("rxCount").toULongLong(), quint64(0));
            QVERIFY(stopped.value("connectedAt").toString().isEmpty()); QVERIFY(stopped.value("lastTx").toString().isEmpty());
            QVERIFY(stopped.value("lastRx").toString().isEmpty());
        }
        n->setChannel(1, false, "127.0.0.2"); n->connect104(); QTRY_VERIFY(!n->busy()); QTRY_VERIFY(server.hasPendingConnections());
        auto *reconnected = server.nextPendingConnection(); QVERIFY(reconnected);
        QTRY_VERIFY(reconnected->bytesAvailable() >= 6); QCOMPARE(reconnected->read(6), QByteArray::fromHex("680407000000"));
        QCOMPARE(n->property("channelDiagnostics").toList().size(), 1);
        QCOMPARE(channelDiagnostic(n, 0).value("txCount").toULongLong(), quint64(1));
        QCOMPARE(channelDiagnostic(n, 0).value("rxCount").toULongLong(), quint64(0));
        QVERIFY(channelDiagnostic(n, 0).value("connectedAt").toString().isEmpty()); QVERIFY(channelDiagnostic(n, 0).value("lastRx").toString().isEmpty());
        reconnected->write(QByteArray::fromHex("68040b000000")); reconnected->flush(); QTRY_VERIFY(n->currentClient()->isConnected());
        QCOMPARE(channelDiagnostic(n, 0).value("rxCount").toULongLong(), quint64(1));
        QVERIFY(channelDiagnostic(n, 0).value("error").toString().isEmpty());
        n->finishStopServices(); QTRY_VERIFY(!n->active104());
        // A port correction must retire the failed endpoint's status before a new connection is attempted.
        n->setChannel(0, false, "127.0.0.1"); n->setChannel(1, true, "127.0.0.2");
        n->setField("activeChannel", 1);
        n->connect104(); QTRY_VERIFY(!n->busy()); QTRY_VERIFY(channelDiagnostic(n, 1).value("failed").toBool());
        QVERIFY(!n->active104()); QVERIFY(!channelDiagnostic(n, 1).value("error").toString().isEmpty());
        QTcpServer correctedServer; QVERIFY(correctedServer.listen(QHostAddress::AnyIPv4, 0));
        QVERIFY(correctedServer.serverPort() != server.serverPort());
        n->setField("port104", correctedServer.serverPort());
        QCOMPARE(channelDiagnostic(n, 1).value("status").toString(), QString("未连接"));
        QVERIFY(!channelDiagnostic(n, 1).value("failed").toBool()); QVERIFY(channelDiagnostic(n, 1).value("error").toString().isEmpty());
        QVERIFY(channelDiagnostic(n, 1).value("lastTx").toString().isEmpty()); QVERIFY(channelDiagnostic(n, 1).value("lastRx").toString().isEmpty());
        n->connect104(); QTRY_VERIFY(!n->busy()); QTRY_VERIFY(correctedServer.hasPendingConnections());
        auto *correctedPeer = correctedServer.nextPendingConnection(); QVERIFY(correctedPeer);
        QTRY_VERIFY(correctedPeer->bytesAvailable() >= 6); QCOMPARE(correctedPeer->read(6), QByteArray::fromHex("680407000000"));
        correctedPeer->write(QByteArray::fromHex("68040b000000")); correctedPeer->flush();
        QTRY_VERIFY(channelDiagnostic(n, 1).value("connected").toBool());
        QCOMPARE(channelDiagnostic(n, 1).value("port").toInt(), int(correctedServer.serverPort()));
        QCOMPARE(channelDiagnostic(n, 1).value("txCount").toULongLong(), quint64(1));
        QCOMPARE(channelDiagnostic(n, 1).value("rxCount").toULongLong(), quint64(1));
        QVERIFY(channelDiagnostic(n, 0).isEmpty());
        n->finishStopServices(); QTRY_VERIFY(!n->active104()); imports.closeProject();
        QVERIFY(n->property("channelDiagnostics").toList().isEmpty()); QVERIFY(warnings.isEmpty());
    }
    void channelAdditionAndReload_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("station") << QString("station_remote_check");
        QTest::newRow("master-simulation") << QString("master_station_simulation");
    }
    void channelAdditionAndReload()
    {
        QFETCH(QString, mode);
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        auto *n = network(imports);
        n->addChannel(); QCOMPARE(n->channelCount(), 1);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->max104Channels(), 4);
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
    void channelRemovalCompactsAndPreservesSelection_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("removedIndex");
        QTest::addColumn<int>("activeIndex"); QTest::addColumn<int>("enabledMask");
        QTest::addColumn<int>("remainingActive"); QTest::addColumn<QStringList>("remainingIps");
        QTest::newRow("first-before-current") << QString("station_remote_check") << 0 << 2 << 15 << 1
            << QStringList({"127.0.0.2", "127.0.0.3", "127.0.0.4"});
        QTest::newRow("middle-current-first-enabled") << QString("station_remote_check") << 1 << 1 << 5 << 0
            << QStringList({"127.0.0.1", "127.0.0.3", "127.0.0.4"});
        QTest::newRow("last-after-current") << QString("station_remote_check") << 3 << 0 << 15 << 0
            << QStringList({"127.0.0.1", "127.0.0.2", "127.0.0.3"});
        QTest::newRow("first-current") << QString("station_remote_check") << 0 << 0 << 10 << 0
            << QStringList({"127.0.0.2", "127.0.0.3", "127.0.0.4"});
        QTest::newRow("middle-current-last-enabled") << QString("station_remote_check") << 2 << 2 << 8 << 2
            << QStringList({"127.0.0.1", "127.0.0.2", "127.0.0.4"});
        QTest::newRow("all-disabled") << QString("station_remote_check") << 1 << 1 << 0 << 0
            << QStringList({"127.0.0.1", "127.0.0.3", "127.0.0.4"});
        QTest::newRow("master-before-current") << QString("master_station_simulation") << 0 << 2 << 15 << 1
            << QStringList({"127.0.0.2", "127.0.0.3", "127.0.0.4"});
        QTest::newRow("master-current") << QString("master_station_simulation") << 2 << 2 << 8 << 2
            << QStringList({"127.0.0.1", "127.0.0.2", "127.0.0.4"});
    }
    void channelRemovalCompactsAndPreservesSelection()
    {
        QFETCH(QString, mode); QFETCH(int, removedIndex); QFETCH(int, activeIndex); QFETCH(int, enabledMask);
        QFETCH(int, remainingActive); QFETCH(QStringList, remainingIps);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        snapshot.client.activeChannel = activeIndex;
        snapshot.client.channels = {{"127.0.0.1", bool(enabledMask & 1)}, {"127.0.0.2", bool(enabledMask & 2)},
            {"127.0.0.3", bool(enabledMask & 4)}, {"127.0.0.4", bool(enabledMask & 8)}};
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), snapshot.client, snapshot.server, false).isEmpty());
        const auto persisted = f.rows("SELECT * FROM iec104_config");
        ImportPageState imports; auto *n = network(imports);
        const auto unopened = n->channels(); n->removeChannel(0); QCOMPARE(n->channels(), unopened);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QTRY_VERIFY(!n->parametersFrozen()); QCOMPARE(n->channelCount(), 4);
        const auto full = n->channels(); const auto fields = n->fields();
        for (const int invalid : {-1, 4, 99}) n->removeChannel(invalid);
        QCOMPARE(n->channels(), full); QCOMPARE(n->fields(), fields); QCOMPARE(n->channelCount(), 4);
        n->removeChannel(removedIndex);
        QCOMPARE(n->channelCount(), 3); QCOMPARE(n->fields().value("activeChannel").toInt(), remainingActive);
        const auto remaining = n->channels(); QCOMPARE(remaining.size(), 4);
        for (int i = 0; i < remainingIps.size(); ++i) {
            QCOMPARE(remaining[i].toMap().value("ip").toString(), remainingIps[i]);
            const int originalIndex = QStringList({"127.0.0.1", "127.0.0.2", "127.0.0.3", "127.0.0.4"}).indexOf(remainingIps[i]);
            QCOMPARE(remaining[i].toMap().value("enabled").toBool(), bool(enabledMask & (1 << originalIndex)));
        }
        QVERIFY(remaining[3].toMap().value("ip").toString().isEmpty());
        QVERIFY(!remaining[3].toMap().value("enabled").toBool());
        n->removeChannel(3); QCOMPARE(n->channels(), remaining); QCOMPARE(n->channelCount(), 3);
        QCOMPARE(f.rows("SELECT * FROM iec104_config"), persisted);
        n->removeChannel(0); n->removeChannel(0); QCOMPARE(n->channelCount(), 1);
        const auto last = n->channels(); const auto lastFields = n->fields();
        n->removeChannel(0); QCOMPARE(n->channelCount(), 1); QCOMPARE(n->channels(), last); QCOMPARE(n->fields(), lastFields);
        QCOMPARE(last[0].toMap().value("ip").toString(), remainingIps.last());
        QCOMPARE(lastFields.value("activeChannel").toInt(), 0);
        for (int i = 1; i < last.size(); ++i) {
            QVERIFY(last[i].toMap().value("ip").toString().isEmpty());
            QVERIFY(!last[i].toMap().value("enabled").toBool());
        }
    }
    void channelRemovalRejectsFrozenImport()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready()); QTRY_VERIFY(!n->parametersFrozen());
        n->addChannel(); QCOMPARE(n->channelCount(), 2);
        const auto channels = n->channels(); const auto fields = n->fields();
        imports.prepareImport(1, QUrl::fromLocalFile(f.scd()));
        QVERIFY(imports.busy()); QVERIFY(n->ready()); QVERIFY(n->parametersFrozen());
        n->removeChannel(0); QCOMPARE(n->channelCount(), 2); QCOMPARE(n->channels(), channels); QCOMPARE(n->fields(), fields);
        QTRY_VERIFY(imports.awaitingConfirmation()); imports.cancelImport(); QTRY_VERIFY(!n->parametersFrozen());
        n->removeChannel(0); QCOMPARE(n->channelCount(), 1);
    }
    void channelRemovalReconnectsCompactedEndpoints()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready()); QTRY_VERIFY(!n->parametersFrozen());
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        n->setField("port104", server.serverPort()); n->setField("activeChannel", 2);
        for (int i = 0; i < 4; ++i) n->setChannel(i, true, QString("127.0.0.%1").arg(i + 1));
        n->connect104(); QVERIFY(n->busy()); n->removeChannel(1); QCOMPARE(n->channelCount(), 4);
        QTRY_VERIFY(!n->busy()); QList<QTcpSocket *> firstPeers;
        QTRY_VERIFY_WITH_TIMEOUT(([&] { while (server.hasPendingConnections()) firstPeers << server.nextPendingConnection(); return firstPeers.size() == 4; })(), 5000);
        for (auto *peer : firstPeers) {
            QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        }
        QTRY_VERIFY(n->currentClient()->isConnected());
        const auto connected = n->channels(); n->removeChannel(1);
        QCOMPARE(n->channelCount(), 4); QCOMPARE(n->channels(), connected);
        n->disconnect104(); QTRY_VERIFY(!n->active104());
        for (auto *peer : firstPeers) QTRY_COMPARE(peer->state(), QAbstractSocket::UnconnectedState);
        n->removeChannel(1); QCOMPARE(n->channelCount(), 3);
        QCOMPARE(n->fields().value("activeChannel").toInt(), 1);
        QCOMPARE(n->channels()[1].toMap().value("ip").toString(), QString("127.0.0.3"));
        QSignalSpy allSamples(n, &NetworkPageState::channelYx); QSignalSpy currentSamples(n, &NetworkPageState::currentYx);
        n->connect104(); QTRY_VERIFY(!n->busy()); QList<QTcpSocket *> peers;
        QTRY_VERIFY_WITH_TIMEOUT(([&] { while (server.hasPendingConnections()) peers << server.nextPendingConnection(); return peers.size() == 3; })(), 5000);
        QSet<quint32> connectedIps;
        for (auto *peer : peers) {
            connectedIps.insert(peer->localAddress().toIPv4Address());
            QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        }
        QCOMPARE(connectedIps, QSet<quint32>({QHostAddress("127.0.0.1").toIPv4Address(), QHostAddress("127.0.0.3").toIPv4Address(), QHostAddress("127.0.0.4").toIPv4Address()}));
        QTRY_VERIFY(n->currentClient()->isConnected());
        QTRY_VERIFY(n->channels()[0].toMap().value("connected").toBool());
        QTRY_VERIFY(n->channels()[2].toMap().value("connected").toBool());
        // Existing clients keep their slot callbacks; new endpoint identities must use the compacted indices.
        for (auto *peer : peers) {
            QByteArray frame = QByteArray::fromHex("680e0000000001010300010001000001");
            frame[12] = char(peer->localAddress().toIPv4Address() & 0xff);
            peer->write(frame); peer->flush();
        }
        QTRY_COMPARE(allSamples.size(), 3); QTRY_COMPARE(currentSamples.size(), 1);
        QMap<int, quint32> observed;
        for (const auto &sample : allSamples) observed.insert(sample[0].toInt(), sample[1].toUInt());
        const QMap<int, quint32> expectedSources{{0, 1}, {1, 3}, {2, 4}};
        QCOMPARE(observed, expectedSources);
        QCOMPARE(currentSamples.first()[0].toUInt(), 3u);
        QTest::qWait(100); QVERIFY(!server.hasPendingConnections());
        const auto saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.client.activeChannel, 1); QCOMPARE(saved.client.remoteIp, QString("127.0.0.3"));
        QCOMPARE(saved.client.channels.size(), 4);
        QCOMPARE(saved.client.channels[0].remoteIp, QString("127.0.0.1"));
        QCOMPARE(saved.client.channels[1].remoteIp, QString("127.0.0.3"));
        QCOMPARE(saved.client.channels[2].remoteIp, QString("127.0.0.4"));
        QVERIFY(saved.client.channels[3].remoteIp.isEmpty()); QVERIFY(!saved.client.channels[3].enabled);
        n->disconnect104(); QTRY_VERIFY(!n->active104()); imports.closeProject(); QVERIFY(!imports.hasProject());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 3); QCOMPARE(n->fields().value("activeChannel").toInt(), 1);
        QCOMPARE(n->channels()[1].toMap().value("ip").toString(), QString("127.0.0.3"));
        QVERIFY(!n->channels()[3].toMap().value("enabled").toBool());
    }
#ifdef Q_OS_LINUX
    void channelRemovalRejectsRunningServer()
    {
        ProjectFixture f; QVERIFY(f.init());
        const auto scd = f.write("guard.scd", R"(<SCL><IED name="IED1"><AccessPoint name="S1"><Server>
<LDevice inst="LD0"><LN0 lnClass="LLN0" inst="" lnType="ln0">
<DataSet name="ds"><FCDA ldInst="LD0" lnClass="LLN0" doName="Ind" daName="stVal" fc="ST"/></DataSet>
<ReportControl name="report" buffered="false" datSet="ds" confRev="1" bufTime="0" intgPd="0">
<TrgOps dchg="true" gi="true"/><OptFields seqNum="true" reasonCode="true" dataSet="true" dataRef="true"/>
<RptEnabled max="1"/></ReportControl></LN0></LDevice></Server></AccessPoint></IED>
<DataTypeTemplates><LNodeType id="ln0" lnClass="LLN0"><DO name="Ind" type="sps"/></LNodeType>
<DOType id="sps" cdc="SPS"><DA name="stVal" bType="BOOLEAN" fc="ST" dchg="true"/>
<DA name="q" bType="Quality" fc="ST"/><DA name="t" bType="Timestamp" fc="ST"/>
</DOType></DataTypeTemplates></SCL>)");
        QVERIFY(!scd.isEmpty());
        const auto preview = EngineeringImportTask::prepare(f.directory.path(), scd, 1); QVERIFY(preview.isValid());
        QVERIFY(EngineeringImportTask::commit(preview.prepared, {0}, {}).committed);
        ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.11'"));
        ImportPageState imports; QString helperError; QString helperMode = "failure"; int launches = 0;
        NetworkPageState n(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                ++launches;
                if (helperMode == "success") {
                    QFile request(path);
                    if (!request.open(QIODevice::ReadOnly)) {
                        helperError = request.errorString();
                    } else {
                        const auto socketPath = QJsonDocument::fromJson(request.readAll()).object().value("socket").toString();
                        // Pass an ephemeral loopback listener without applying network changes or binding port 102.
                        if (!PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, socketPath, &helperError)
                            && helperError.isEmpty()) helperError = "Cannot transfer test listener";
                    }
                }
                process->start(QCoreApplication::applicationFilePath(),
                    {"--fake-network-helper", helperError.isEmpty() ? helperMode : "failure", path});
            });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n.ready());
        QTRY_VERIFY(!n.parametersFrozen()); n.addChannel(); QCOMPARE(n.channelCount(), 2);
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QCOMPARE(n.property("serverConnectionStatus").toString(), n.serverConnectionStatus());
        QCOMPARE(n.property("serverConnectionPhase").toString(), n.serverConnectionPhase());
        using Server = PowerComm::Iec61850::Iec61850Server;
        auto *mmsLogs = qobject_cast<CommunicationLogController *>(n.mmsLogs()); QVERIFY(mmsLogs);
        const auto eventCountFor = [&](const QString &category, const QString &association = QString()) {
            int count = 0;
            for (int i = 0; i < mmsLogs->eventCount(); ++i) {
                const auto *record = mmsLogs->eventModelObject()->recordAt(i);
                if (record && record->categoryKey == category && (association.isEmpty() || record->metadata.value("associationId").toString() == association))
                    ++count;
            }
            return count;
        };
        bool blockedDuringCoreStart = false;
        connect(&n, &NetworkPageState::serverAvailable, &n, [&] {
            connect(n.server(), &Server::stateChanged, &n, [&](Server::ServerState state) {
                if (state == Server::Starting)
                    blockedDuringCoreStart = n.serverStarting() && n.busy();
            });
        });
        fillServer(&n); n.setField("sync", false); n.startServer(); QTRY_VERIFY(!n.busy());
        QVERIFY2(!n.preview().isEmpty(), qPrintable(n.message()));
        QVERIFY(!n.serverStarting());
        n.confirmNetwork(true);
        QVERIFY(n.serverStarting()); QVERIFY(n.busy());
        QCOMPARE(n.serverConnectionStatus(), QString("启动中"));
        QCOMPARE(n.serverConnectionPhase(), QString("pending"));
        QTRY_VERIFY(!n.busy()); QVERIFY(!n.serverStarting()); QCOMPARE(launches, 1); QVERIFY(!n.activeServer());
        QVERIFY(n.serverMessage().contains("simulated helper failure"));
        QTRY_VERIFY(eventCountFor("service") >= 2);
        bool sawPreparationFailure = false;
        bool sawStartupConfiguration = false;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->severity == "error" && record->detail.contains("simulated helper failure"))
                sawPreparationFailure = true;
            if (record->summary == "正在准备网络并启动服务") {
                sawStartupConfiguration = true;
                QVERIFY(record->detail.contains("0.0.0.0:102"));
                QVERIFY(record->detail.contains("IED1"));
                QVERIFY(record->detail.contains("192.0.2.11"));
                QVERIFY(record->detail.contains("配置不代表"));
                QCOMPARE(record->metadata.value("eventScope").toString(), QString("service"));
            }
        }
        QVERIFY(sawPreparationFailure);
        QVERIFY(sawStartupConfiguration);
        QCOMPARE(n.serverConnectionStatus(), QString("启动失败"));
        QCOMPARE(n.serverConnectionPhase(), QString("failed"));
        QCOMPARE(n.accessServiceState(), QString("failed"));
        helperMode = "success"; n.startServer();
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QTRY_VERIFY(!n.busy());
        QVERIFY2(!n.preview().isEmpty(), qPrintable(n.message())); n.confirmNetwork(true);
        QVERIFY(n.serverStarting()); QVERIFY(n.busy());
        QCOMPARE(n.serverConnectionStatus(), QString("启动中"));
        QCOMPARE(n.serverConnectionPhase(), QString("pending"));
        QTRY_VERIFY(!n.busy()); QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
        QTRY_VERIFY(n.server() && n.server()->state() == Server::Running);
        QCOMPARE(n.accessServiceState(), QString("running"));
        QmlPointMatchTransport adapter(&n);
        QSignalSpy networkUpdates(&adapter, &PointMatchTransport::updateFinished);
        const QString implicitA = "Gate.LD0.IED1.netErr";
        const QString explicitA = "Gate.LD0.IED1.netAErr";
        bool networkValue = false;
        const auto disabled = adapter.requestUpdate(implicitA, PointType::YX, true, {});
        QVERIFY(disabled);
        QTRY_COMPARE(networkUpdates.size(), 1);
        QCOMPARE(networkUpdates.last()[1].value<PointMatchTransport::UpdateResult>(), PointMatchTransport::UpdateResult::Updated);
        QVERIFY(adapter.readYXValue(explicitA, networkValue));
        QVERIFY(networkValue);
        const auto restored = adapter.requestUpdate(explicitA, PointType::YX, false, {});
        QVERIFY(restored);
        QTRY_COMPARE(networkUpdates.size(), 2);
        QCOMPARE(networkUpdates.last()[1].value<PointMatchTransport::UpdateResult>(), PointMatchTransport::UpdateResult::Updated);
        QVERIFY(adapter.readYXValue(implicitA, networkValue));
        QVERIFY(!networkValue);
        QVERIFY(blockedDuringCoreStart);
        QVERIFY(!n.serverStarting());
        QCOMPARE(launches, 2);
        QVERIFY(n.activeServer()); QVERIFY(!n.active104());
        QVERIFY(n.sessions().isEmpty());
        QCOMPARE(n.serverConnectionStatus(), QString("未连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QSignalSpy changed(&n, &NetworkPageState::changed);
        const auto associationEvent = [&](const char *signal, const PowerComm::Iec61850::AssociationInfo &association) {
            changed.clear();
            const bool emitted = QMetaObject::invokeMethod(n.server(), signal, Qt::DirectConnection,
                Q_ARG(PowerComm::Iec61850::AssociationInfo, association));
            return emitted && !changed.isEmpty();
        };
        PowerComm::Iec61850::AssociationInfo first{1, "192.0.2.21", "127.0.0.1", "IED1", "A", "S1"};
        auto second = first; second.associationId = 2; second.remoteIp = "203.0.113.30"; second.networkLeg = "B";
        QVERIFY(associationEvent("associationConnected", second));
        QCOMPARE(n.sessions().size(), 1);
        auto details = n.accessIeds(); QCOMPARE(details.size(), 1);
        auto ied = details.first().toMap(); QVERIFY(ied.value("connected").toBool());
        auto current = ied.value("sessions").toList().first().toMap();
        QVERIFY(current.value("rcbs").toList().isEmpty()); QCOMPARE(current.value("enabledRcbCount").toInt(), 0);
        QVERIFY(current.value("lastAt").toString().isEmpty());
        QCOMPARE(n.serverConnectionStatus(), QString("已连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("connected"));
        QVERIFY(associationEvent("associationConnected", first));
        QCOMPARE(n.sessions().size(), 2);
        QTRY_COMPARE(eventCountFor("association", "1"), 1);
        QTRY_COMPARE(eventCountFor("association", "2"), 1);
        details = n.accessIeds(); ied = details.first().toMap();
        const auto legs = ied.value("legs").toList();
        QCOMPARE(legs[0].toMap().value("sessions").toList().size(), 1);
        QCOMPARE(legs[1].toMap().value("sessions").toList().size(), 1);
        PowerComm::Iec61850::ReportControlState rcb;
        rcb.association = first; rcb.reportReference = "IED1/LLN0.RP.one"; rcb.reportEnabled = true;
        QVERIFY(QMetaObject::invokeMethod(n.server(), "reportControlStateChanged", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ReportControlState, rcb)));
        QTRY_COMPARE(eventCountFor("rcb", "1"), 1);
        // Repeated notifications of the same observed RCB state are not changes.
        QVERIFY(QMetaObject::invokeMethod(n.server(), "reportControlStateChanged", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ReportControlState, rcb)));
        rcb.reportReference = "IED1/LLN0.RP.two"; rcb.reportEnabled = false;
        QVERIFY(QMetaObject::invokeMethod(n.server(), "reportControlStateChanged", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ReportControlState, rcb)));
        QTRY_COMPARE(eventCountFor("rcb", "1"), 2);
        PowerComm::Iec61850::ServerTrafficSnapshot traffic;
        PowerComm::Iec61850::AssociationReportSummary report;
        report.association = first; report.submittedCount = 12;
        report.lastSubmittedAt = QDateTime::fromString("2026-10-30T12:34:56.789", Qt::ISODateWithMs);
        traffic.reports.append(report);
        QVERIFY(QMetaObject::invokeMethod(n.server(), "trafficSnapshot", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ServerTrafficSnapshot, traffic)));
        auto sessions = n.accessIeds().first().toMap().value("sessions").toList();
        QCOMPARE(sessions[0].toMap().value("id").toString(), QString("1"));
        QCOMPARE(sessions[1].toMap().value("id").toString(), QString("2"));
        current = sessions.first().toMap();
        QCOMPARE(current.value("enabledRcbCount").toInt(), 1);
        const auto rcbs = current.value("rcbs").toList(); QCOMPARE(rcbs.size(), 2);
        QCOMPARE(rcbs[0].toMap().value("reference").toString(), QString("IED1/LLN0.RP.one"));
        QVERIFY(rcbs[0].toMap().value("enabled").toBool()); QVERIFY(!rcbs[1].toMap().value("enabled").toBool());
        QCOMPARE(current.value("submitted").toULongLong(), qulonglong(12));
        QCOMPARE(current.value("lastAt").toString(), QString("2026-10-30 12:34:56.789"));
        QVERIFY(sessions[1].toMap().value("rcbs").toList().isEmpty());
        const QString firstDiagnosticSession = current.value("logSession").toString();
        const QString secondDiagnosticSession = sessions[1].toMap().value("logSession").toString();
        QVERIFY(!firstDiagnosticSession.isEmpty()); QVERIFY(!secondDiagnosticSession.isEmpty());
        QVERIFY(firstDiagnosticSession != secondDiagnosticSession);
        const auto firstTriage = n.mmsTriage("IED1", "A", firstDiagnosticSession, "report");
        QCOMPARE(firstTriage.value("applicability").toString(), QString("doesNotHold"));
        QVERIFY(firstTriage.value("reason").toString().contains("12"));
        const auto secondTriage = n.mmsTriage("IED1", "B", secondDiagnosticSession, "report");
        QCOMPARE(secondTriage.value("applicability").toString(), QString("insufficient"));
        const auto wrongTarget = n.mmsTriage("IED1", "B", firstDiagnosticSession, "report");
        QCOMPARE(wrongTarget.value("applicability").toString(), QString("insufficient"));
        QVERIFY(!wrongTarget.value("reason").toString().contains("12"));
        mmsLogs->setEventSearchText("no matching event");
        QCOMPARE(n.mmsTriage("IED1", "A", firstDiagnosticSession, "report").value("reason"), firstTriage.value("reason"));
        QVERIFY(n.navigateMmsEvidence(firstDiagnosticSession, "rcb"));
        QCOMPARE(mmsLogs->selectedEventData().value("session").toString(), firstDiagnosticSession);
        QVERIFY(!n.navigateMmsEvidence("no-such-session", "rcb"));
        QVERIFY(!n.navigateMmsEvidence({}, "rcb"));
        mmsLogs->resetFilters();
        // Snapshots carry increments, while the dialog displays the session total.
        report.submittedCount = 3;
        report.lastSubmittedAt = QDateTime::fromString("2026-10-30T12:35:01.123", Qt::ISODateWithMs);
        traffic.reports[0] = report;
        QVERIFY(QMetaObject::invokeMethod(n.server(), "trafficSnapshot", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ServerTrafficSnapshot, traffic)));
        sessions = n.accessIeds().first().toMap().value("sessions").toList();
        QCOMPARE(sessions[0].toMap().value("submitted").toULongLong(), qulonglong(15));
        QCOMPARE(sessions[0].toMap().value("lastAt").toString(), QString("2026-10-30 12:35:01.123"));
        QCOMPARE(sessions[1].toMap().value("submitted").toULongLong(), qulonglong(0));
        {
            // Render the same live snapshots used above, including per-session RCB state.
            WorkflowState workflow; workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
            QQmlApplicationEngine engine;
            engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
            engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
            QVERIFY(showNetworkPage(window, workflow));
            auto *button = find(window->contentItem(), "btn_network_sessions"); QVERIFY(button);
            QTRY_VERIFY(button->isVisible() && button->width() > 0);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
            auto *loader = window->findChild<QObject *>("loader_mms_diagnostics"); QVERIFY(loader);
            QQuickWindow *diagnostics = nullptr;
            QTRY_VERIFY((diagnostics = qobject_cast<QQuickWindow *>(loader->property("item").value<QObject *>())) != nullptr);
            QTRY_VERIFY(diagnostics->isVisible());
            QVERIFY(diagnostics->setProperty("network", QVariant::fromValue(&n)));
            auto *dialog = find(diagnostics->contentItem(), "pnl_network_sessions"); QVERIFY(dialog);
            auto *detailsTab = find(diagnostics->contentItem(), "btn_network_sessions_details_tab"); QVERIFY(detailsTab);
            auto *eventsTab = find(diagnostics->contentItem(), "btn_network_sessions_events_tab"); QVERIFY(eventsTab);
            auto *events = find(diagnostics->contentItem(), "pnl_network_61850_events"); QVERIFY(events);
            QVERIFY(!events->isVisible());
            QTest::mouseClick(diagnostics, Qt::LeftButton, Qt::NoModifier,
                eventsTab->mapToScene(QPointF(eventsTab->width() / 2, eventsTab->height() / 2)).toPoint());
            QTRY_VERIFY(events->isVisible());
            QVERIFY(events->property("active").toBool());
            QCOMPARE(events->property("logController").value<QObject *>(), static_cast<QObject *>(mmsLogs));
            auto *hint = find(diagnostics->contentItem(), "lbl_network_61850_events_hint"); QVERIFY(hint);
            QVERIFY(hint->property("text").toString().contains("不代表"));
            QVERIFY(find(events, "lsv_communicationlog_events"));
            auto *frames = find(events, "lsv_communicationlog_frames");
            QVERIFY(!frames || !frames->isVisible());
            auto *triage = find(events, "btn_communicationlog_triage");
            QVERIFY(!triage || !triage->isVisible());
            auto *connectionChanges = find(events, "chk_communicationlog_connectionchanges"); QVERIFY(connectionChanges);
            auto *serviceEvents = find(events, "chk_communicationlog_serviceevents"); QVERIFY(serviceEvents);
            QVERIFY(!serviceEvents->isVisible());
            mmsLogs->setEventConnectionChangesOnly(true);
            QTRY_VERIFY(serviceEvents->isVisible());
            mmsLogs->setEventConnectionChangesOnly(false);
            mmsLogs->setChannelFilter("IED1 · A网");
            QTRY_VERIFY(connectionChanges->isVisible() && serviceEvents->isVisible());
            QTest::mouseClick(diagnostics, Qt::LeftButton, Qt::NoModifier,
                connectionChanges->mapToScene(QPointF(connectionChanges->width() / 2, connectionChanges->height() / 2)).toPoint());
            QVERIFY(mmsLogs->eventConnectionChangesOnly());
            QTest::mouseClick(diagnostics, Qt::LeftButton, Qt::NoModifier,
                serviceEvents->mapToScene(QPointF(serviceEvents->width() / 2, serviceEvents->height() / 2)).toPoint());
            QVERIFY(mmsLogs->includeServiceEvents());
            const auto capture61850 = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
            if (!capture61850.isEmpty()) {
                diagnostics->resize(1600, 900); QTest::qWait(150);
                QVERIFY(diagnostics->grabWindow().save(capture61850 + ".61850-events-wide.png"));
                diagnostics->resize(900, 700); QTest::qWait(150);
                QVERIFY(diagnostics->grabWindow().save(capture61850 + ".61850-events-narrow.png"));
                auto *exportButton = find(events, "btn_communicationlog_export"); QVERIFY(exportButton);
                QTest::mouseClick(diagnostics, Qt::LeftButton, Qt::NoModifier,
                    exportButton->mapToScene(QPointF(exportButton->width() / 2, exportButton->height() / 2)).toPoint());
                QTest::qWait(150);
                QVERIFY(diagnostics->grabWindow().save(capture61850 + ".61850-export-menu.png"));
                QTest::keyClick(diagnostics, Qt::Key_Escape);
                diagnostics->resize(1600, 900); QTest::qWait(150);
            }
            mmsLogs->setEventConnectionChangesOnly(false);
            mmsLogs->setIncludeServiceEvents(false);
            mmsLogs->setEventSearchText("接收方已接入");
            QTRY_COMPARE(mmsLogs->eventCount(), 1);
            QVERIFY(QMetaObject::invokeMethod(events, "selectEvent", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0)));
            const auto contextValue = [&](const QString &name) {
                return find(events, "txb_communicationlog_event_context_" + name);
            };
            QTRY_VERIFY(contextValue("ied"));
            QTRY_VERIFY(contextValue("networkLeg"));
            QTRY_VERIFY(contextValue("accessPoint"));
            QTRY_VERIFY(contextValue("associationId"));
            QCOMPARE(contextValue("ied")->property("text").toString(), QString("IED1"));
            QCOMPARE(contextValue("networkLeg")->property("text").toString(), QString("A"));
            QCOMPARE(contextValue("accessPoint")->property("text").toString(), QString("S1"));
            QCOMPARE(contextValue("associationId")->property("text").toString(), QString("1"));
            mmsLogs->setChannelFilter({});
            mmsLogs->setEventSearchText("网络准备失败");
            QTRY_COMPARE(mmsLogs->eventCount(), 1);
            QVERIFY(QMetaObject::invokeMethod(events, "selectEvent", Q_ARG(QVariant, 0), Q_ARG(QVariant, 0)));
            QTRY_VERIFY(!contextValue("ied") && !contextValue("networkLeg")
                && !contextValue("accessPoint") && !contextValue("associationId"));
            mmsLogs->resetFilters();
            QVERIFY(events->setProperty("detailsExpanded", false));
            QTest::mouseClick(diagnostics, Qt::LeftButton, Qt::NoModifier,
                detailsTab->mapToScene(QPointF(detailsTab->width() / 2, detailsTab->height() / 2)).toPoint());
            QTRY_VERIFY(!events->isVisible());
            QVERIFY(!events->property("active").toBool());
            QTRY_VERIFY(find(diagnostics->contentItem(), "btn_network_sessions_session_1"));
            QTRY_VERIFY(find(diagnostics->contentItem(), "btn_network_sessions_session_2"));
            auto *firstButton = find(diagnostics->contentItem(), "btn_network_sessions_session_1"); QVERIFY(firstButton);
            QTest::mouseClick(diagnostics, Qt::LeftButton, Qt::NoModifier,
                firstButton->mapToScene(QPointF(firstButton->width() / 2, firstButton->height() / 2)).toPoint());
            auto *count = find(diagnostics->contentItem(), "lbl_network_sessions_report_count"); QVERIFY(count);
            QCOMPARE(count->property("text").toString(), QString("15 次"));
            auto *last = find(diagnostics->contentItem(), "lbl_network_sessions_report_last"); QVERIFY(last);
            QCOMPARE(last->property("text").toString(), QString("2026-10-30 12:35:01.123"));
            QTRY_VERIFY(find(diagnostics->contentItem(), "lbl_network_sessions_rcb_state_0"));
            QCOMPARE(find(diagnostics->contentItem(), "lbl_network_sessions_rcb_reference_0")->property("text").toString(), QString("IED1/LLN0.RP.one"));
            QCOMPARE(find(diagnostics->contentItem(), "lbl_network_sessions_rcb_state_0")->property("text").toString(), QString("已启用 · 1"));
            QCOMPARE(find(diagnostics->contentItem(), "lbl_network_sessions_rcb_state_1")->property("text").toString(), QString("已停用 · 0"));
            auto *search = find(diagnostics->contentItem(), "le_network_sessions_search"); QVERIFY(search);
            QVERIFY(dialog->setProperty("manualSelection", false));
            QVERIFY(search->setProperty("text", "203.0.113.30"));
            QTRY_COMPARE(dialog->property("currentSession").toMap().value("id").toString(), QString("2"));
            auto *empty = find(diagnostics->contentItem(), "lbl_network_sessions_rcb_empty"); QVERIFY(empty);
            QTRY_VERIFY(empty->isVisible());
            QCOMPARE(count->property("text").toString(), QString("0 次"));
            QVERIFY(search->setProperty("text", "203.0.113.31"));
            QTRY_VERIFY(!dialog->property("currentIed").isValid() || dialog->property("currentIed").isNull());
            auto third = first; third.associationId = 3; third.remoteIp = "203.0.113.31";
            QVERIFY(associationEvent("associationConnected", third));
            QTRY_COMPARE(dialog->property("currentSession").toMap().value("id").toString(), QString("3"));
            auto *secondButton = find(diagnostics->contentItem(), "btn_network_sessions_session_2"); QVERIFY(secondButton);
            QTest::mouseClick(diagnostics, Qt::LeftButton, Qt::NoModifier,
                secondButton->mapToScene(QPointF(secondButton->width() / 2, secondButton->height() / 2)).toPoint());
            QTRY_COMPARE(dialog->property("currentSession").toMap().value("id").toString(), QString("2"));
            QVERIFY(QMetaObject::invokeMethod(n.server(), "trafficSnapshot", Qt::DirectConnection,
                Q_ARG(PowerComm::Iec61850::ServerTrafficSnapshot, traffic)));
            QCOMPARE(dialog->property("currentSession").toMap().value("id").toString(), QString("2"));
            QVERIFY(associationEvent("associationDisconnected", third));
            QVERIFY(search->setProperty("text", "not-a-match"));
            QTRY_VERIFY(!dialog->property("currentIed").isValid() || dialog->property("currentIed").isNull());
            diagnostics->close();
        }
        QVERIFY(associationEvent("associationDisconnected", first));
        QTRY_COMPARE(eventCountFor("association", "1"), 2);
        QTRY_COMPARE(eventCountFor("report", "1"), 1);
        QCOMPARE(eventCountFor("rcb", "1"), 2);
        bool sawUnknownDisconnectReason = false;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->metadata.value("associationId").toString() == "1"
                && record->metadata.value("eventKind").toString() == "associationDisconnected") {
                sawUnknownDisconnectReason = record->detail.contains("未由公共接口提供");
            }
        }
        QVERIFY(sawUnknownDisconnectReason);
        bool sawReportSummary = false;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->categoryKey != "report" || record->metadata.value("associationId").toString() != "1") continue;
            sawReportSummary = true;
            QVERIFY(record->summary.contains("当前统计段内"));
            QVERIFY(record->summary.contains("18"));
            QVERIFY(record->detail.contains("不能证明对端收到"));
            QCOMPARE(record->remoteEndpoint, QString("192.0.2.21"));
            QCOMPARE(record->channelId, QString("IED1 · A网"));
            QVERIFY(record->observedAtUtc.isValid());
        }
        QVERIFY(sawReportSummary);
        // Disconnected sessions remain searchable and exportable in the event history.
        QString sessionId;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->metadata.value("associationId").toString() == "1") { sessionId = record->sessionId; break; }
        }
        QVERIFY(!sessionId.isEmpty());
        mmsLogs->setSessionFilter(sessionId);
        QVERIFY(mmsLogs->eventCount() >= 5);
        for (int i = 0; i < mmsLogs->eventCount(); ++i)
            QCOMPARE(mmsLogs->eventModelObject()->recordAt(i)->sessionId, sessionId);
        mmsLogs->setEventConnectionChangesOnly(true);
        QCOMPARE(mmsLogs->eventCount(), 2);
        mmsLogs->setIncludeServiceEvents(true);
        QVERIFY(mmsLogs->eventCount() > 2);
        mmsLogs->setEventSearchText("网络准备失败");
        QCOMPARE(mmsLogs->eventCount(), 1);
        QCOMPARE(mmsLogs->eventModelObject()->recordAt(0)->metadata.value("eventScope").toString(), QString("service"));
        mmsLogs->setIncludeServiceEvents(false);
        QCOMPARE(mmsLogs->eventCount(), 0);
        mmsLogs->setEventConnectionChangesOnly(false);
        mmsLogs->setEventSearchText("192.0.2.21");
        QVERIFY(mmsLogs->eventCount() > 0);
        const QString eventExport = f.directory.filePath("mms-events.json");
        QVERIFY(mmsLogs->exportCurrent("events", QUrl::fromLocalFile(eventExport), "json"));
        QTRY_VERIFY(!mmsLogs->exporting());
        QFile exportedEvents(eventExport); QVERIFY(exportedEvents.open(QIODevice::ReadOnly));
        const auto exported = QJsonDocument::fromJson(exportedEvents.readAll()).object();
        QVERIFY(!exported.value("events").toArray().isEmpty());
        QVERIFY(exported.value("frames").toArray().isEmpty());
        for (const auto &value : exported.value("events").toArray()) {
            const auto event = value.toObject();
            QCOMPARE(event.value("sessionId").toString(), sessionId);
            QCOMPARE(event.value("remoteEndpoint").toString(), QString("192.0.2.21"));
        }
        mmsLogs->resetFilters();
        QCOMPARE(n.sessions().size(), 1);
        QCOMPARE(n.accessIeds().first().toMap().value("sessions").toList().first().toMap().value("id").toString(), QString("2"));
        // Late RCB notifications for a closed association must not reappear on reconnection.
        QVERIFY(QMetaObject::invokeMethod(n.server(), "reportControlStateChanged", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ReportControlState, rcb)));
        QTest::qWait(50);
        QCOMPARE(eventCountFor("rcb", "1"), 2);
        QVERIFY(associationEvent("associationConnected", first));
        QVERIFY(n.sessions().first().toMap().value("rcbs").toList().isEmpty());
        QCOMPARE(n.sessions().first().toMap().value("submitted").toULongLong(), qulonglong(0));
        QTRY_COMPARE(eventCountFor("association", "1"), 3);
        QString reconnectedSession;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->categoryKey == "association" && record->metadata.value("associationId").toString() == "1"
                && record->summary == "接收方已接入") reconnectedSession = record->sessionId;
        }
        QVERIFY(!reconnectedSession.isEmpty()); QVERIFY(reconnectedSession != sessionId);
        {
            // Reused protocol IDs and remote addresses must remain distinguishable in the session picker.
            WorkflowState workflow; workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
            QQmlApplicationEngine engine;
            engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
            engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
            network(imports)->showMmsDiagnostics();
            auto *loader = window->findChild<QObject *>("loader_mms_diagnostics"); QVERIFY(loader);
            QQuickWindow *diagnostics = nullptr;
            QTRY_VERIFY((diagnostics = qobject_cast<QQuickWindow *>(loader->property("item").value<QObject *>())) != nullptr);
            QVERIFY(diagnostics->setProperty("network", QVariant::fromValue(&n)));
            QVERIFY(diagnostics->setProperty("selectedIed", "IED1"));
            QVERIFY(diagnostics->setProperty("selectedLeg", "A"));
            auto *picker = find(diagnostics->contentItem(), "cmb_mms_session"); QVERIFY(picker);
            QTRY_VERIFY(picker->property("count").toInt() >= 3);
            QString oldLabel, newLabel;
            for (int index = 1; index < picker->property("count").toInt(); ++index) {
                QString label;
                QVERIFY(QMetaObject::invokeMethod(picker, "textAt", Q_RETURN_ARG(QString, label), Q_ARG(int, index)));
                if (label.contains(firstDiagnosticSession.left(8))) oldLabel = label;
                if (label.contains(reconnectedSession.left(8))) newLabel = label;
            }
            QVERIFY(oldLabel.contains("192.0.2.21 · 会话 1 · 接入 "));
            QVERIFY(newLabel.contains("192.0.2.21 · 会话 1 · 接入 "));
            QVERIFY(oldLabel.contains(firstDiagnosticSession.left(8)));
            QVERIFY(newLabel.contains(reconnectedSession.left(8)));
            QVERIFY(oldLabel != newLabel);
            diagnostics->close();
        }
        const auto oldSessionVerdict = n.mmsTriage("IED1", "A", firstDiagnosticSession, "disconnect");
        QCOMPARE(oldSessionVerdict.value("applicability").toString(), QString("holds"));
        const auto newSessionVerdict = n.mmsTriage("IED1", "A", reconnectedSession, "report");
        QCOMPARE(newSessionVerdict.value("applicability").toString(), QString("insufficient"));
        QVERIFY(!newSessionVerdict.value("reason").toString().contains("15"));
        QVERIFY(QMetaObject::invokeMethod(n.server(), "trafficSnapshot", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ServerTrafficSnapshot, traffic)));
        QCOMPARE(n.sessions().first().toMap().value("submitted").toULongLong(), qulonglong(3));
        QVERIFY(associationEvent("associationConnected", first));
        QCOMPARE(n.sessions().first().toMap().value("submitted").toULongLong(), qulonglong(0));
        QTRY_COMPARE(eventCountFor("association", "1"), 4);
        QTRY_COMPARE(eventCountFor("report", "1"), 2);
        QString refreshedSession;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->categoryKey == "association" && record->metadata.value("associationId").toString() == "1"
                && record->summary == "接收方接入状态已刷新") {
                refreshedSession = record->sessionId;
                QVERIFY(record->detail.contains("统计段已重置"));
            }
        }
        QCOMPARE(refreshedSession, reconnectedSession);
        // A prior summary for the same association is not evidence for the reset segment.
        QVERIFY(!n.navigateMmsEvidence(refreshedSession, "report"));
        QVERIFY(QMetaObject::invokeMethod(n.server(), "trafficSnapshot", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ServerTrafficSnapshot, traffic)));
        const CommunicationEventRecord *previousSummary = nullptr;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->categoryKey == "report" && record->sessionId == refreshedSession) previousSummary = record;
        }
        QVERIFY(previousSummary);
        auto currentSummary = *previousSummary;
        currentSummary.sequence = 0;
        currentSummary.metadata.insert("statisticsSegment", n.sessions().first().toMap().value("statisticsSegment"));
        QVERIFY(mmsLogs->enqueueEvent(currentSummary));
        QTRY_VERIFY(n.navigateMmsEvidence(refreshedSession, "report"));
        mmsLogs->resetFilters();
        auto changedIdentity = first; changedIdentity.remoteIp = "192.0.2.22";
        QVERIFY(associationEvent("associationConnected", changedIdentity));
        QTRY_COMPARE(eventCountFor("association", "1"), 5);
        QTRY_COMPARE(eventCountFor("report", "1"), 4);
        const CommunicationEventRecord *lastRefreshedSummary = nullptr;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->categoryKey == "report" && record->sessionId == refreshedSession)
                lastRefreshedSummary = record;
        }
        QVERIFY(lastRefreshedSummary);
        QVERIFY(lastRefreshedSummary->summary.contains("当前统计段内"));
        QVERIFY(lastRefreshedSummary->summary.contains("3 次"));
        QString changedSession;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            if (record->categoryKey == "association" && record->remoteEndpoint == "192.0.2.22") changedSession = record->sessionId;
        }
        QVERIFY(!changedSession.isEmpty()); QVERIFY(changedSession != reconnectedSession);
        // Delayed observations from the old identity cannot alter the reused association ID.
        QVERIFY(QMetaObject::invokeMethod(n.server(), "associationDisconnected", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::AssociationInfo, first)));
        QVERIFY(QMetaObject::invokeMethod(n.server(), "reportControlStateChanged", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ReportControlState, rcb)));
        QVERIFY(QMetaObject::invokeMethod(n.server(), "trafficSnapshot", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::ServerTrafficSnapshot, traffic)));
        const auto currentIdentity = n.sessions().first().toMap();
        QCOMPARE(currentIdentity.value("logSession").toString(), changedSession);
        QCOMPARE(currentIdentity.value("remoteIp").toString(), QString("192.0.2.22"));
        QVERIFY(currentIdentity.value("rcbs").toList().isEmpty());
        QCOMPARE(currentIdentity.value("submitted").toULongLong(), qulonglong(0));
        QVERIFY(associationEvent("associationDisconnected", changedIdentity));
        QCOMPARE(n.serverConnectionStatus(), QString("已连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("connected"));
        PowerComm::Error error;
        error.domain = PowerComm::ErrorDomain::Iec61850; error.code = PowerComm::ErrorCode::InvalidArgument;
        error.message = "测试注入的模型错误，不改变 MMS 连接状态。";
        error.context.insert("operation", "test-error-context");
        QVERIFY(QMetaObject::invokeMethod(n.server(), "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QCOMPARE(n.serverMessage(), error.message);
        QCOMPARE(n.serverConnectionStatus(), QString("已连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("connected"));
        QTRY_VERIFY(mmsLogs->eventCount() > 0);
        mmsLogs->setEventSearchText(error.message);
        QTRY_COMPARE(mmsLogs->eventCount(), 1);
        const auto *errorEvent = mmsLogs->eventModelObject()->recordAt(0); QVERIFY(errorEvent);
        QCOMPARE(errorEvent->metadata.value("errorDomain").toInt(), int(error.domain));
        QCOMPARE(errorEvent->metadata.value("errorCode").toInt(), int(error.code));
        QCOMPARE(errorEvent->metadata.value("errorContext").toMap().value("operation").toString(), QString("test-error-context"));
        QVERIFY(errorEvent->detail.contains("Iec61850"));
        QVERIFY(errorEvent->detail.contains("InvalidArgument"));
        QVERIFY(errorEvent->detail.contains("test-error-context"));
        mmsLogs->selectEventRow(0);
        QVERIFY(mmsLogs->selectedEventData().value("fullTimestamp").toString().contains('T'));
        QVERIFY(!mmsLogs->retainedEventTimeRange().isEmpty());
        mmsLogs->setPaused(true);
        error.message = "暂停时产生的服务错误";
        QVERIFY(QMetaObject::invokeMethod(n.server(), "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QCOMPARE(mmsLogs->pendingEventCount(), 1);
        QVERIFY(mmsLogs->captureSnapshot());
        QVERIFY(mmsLogs->snapshotSummary().contains("包含待刷新记录"));
        const QString snapshotPath = f.directory.filePath("mms-snapshot.json");
        QVERIFY(mmsLogs->exportSnapshot(QUrl::fromLocalFile(snapshotPath)));
        QTRY_VERIFY(!mmsLogs->exporting());
        QFile snapshotFile(snapshotPath); QVERIFY(snapshotFile.open(QIODevice::ReadOnly));
        const auto snapshotJson = QJsonDocument::fromJson(snapshotFile.readAll()).object();
        bool sawPendingError = false;
        for (const auto &value : snapshotJson.value("events").toArray())
            if (value.toObject().value("detail").toString().contains(error.message)) sawPendingError = true;
        QVERIFY(sawPendingError);
        QCOMPARE(mmsLogs->pendingEventCount(), 1);
        mmsLogs->setPaused(false);
        mmsLogs->resetFilters();
        QVERIFY(associationEvent("associationDisconnected", second));
        QVERIFY(n.sessions().isEmpty());
        QCOMPARE(n.serverConnectionStatus(), QString("未连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QVERIFY(QMetaObject::invokeMethod(n.server(), "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QCOMPARE(n.serverConnectionStatus(), QString("未连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QVERIFY(associationEvent("associationConnected", first));
        using namespace PowerComm::Iec61850;
        const auto diagnosticTime = QDateTime::fromString("2026-10-30T04:12:34Z", Qt::ISODate);
        AssociationDiagnostic rejected{AssociationDiagnosticKind::ConnectionRejected,
            AssociationDiagnosticReason::LocalAddressMismatch,
            {0, "203.0.113.5", "192.0.2.99", {}, {}, {}}, diagnosticTime};
        AssociationDiagnostic abort{AssociationDiagnosticKind::LocalAbortRequested,
            AssociationDiagnosticReason::NetworkDisabled, first, diagnosticTime};
        AssociationDiagnostic indication{AssociationDiagnosticKind::DisconnectIndication,
            AssociationDiagnosticReason::AcseAbortIndication, first, diagnosticTime};
        AssociationDiagnostic omitted;
        omitted.kind = AssociationDiagnosticKind::RejectionsOmitted;
        omitted.omittedCount = 12; omitted.observedAt = diagnosticTime;
        for (const auto &diagnostic : {rejected, abort, indication, omitted})
            QVERIFY(QMetaObject::invokeMethod(n.server(), "associationDiagnostic", Qt::DirectConnection,
                Q_ARG(PowerComm::Iec61850::AssociationDiagnostic, diagnostic)));
        QTRY_VERIFY(eventCountFor("association", "0") >= 1);
        QTRY_VERIFY(eventCountFor("association", "1") >= 5);
        bool sawRejected = false, sawAbort = false, sawIndication = false, sawOmitted = false;
        for (int i = 0; i < mmsLogs->eventCount(); ++i) {
            const auto *record = mmsLogs->eventModelObject()->recordAt(i);
            const auto kind = record->metadata.value("eventKind").toString();
            if (kind == "associationRejected") {
                sawRejected = true;
                QVERIFY(record->sessionId.isEmpty());
                QCOMPARE(record->remoteEndpoint, QString("203.0.113.5"));
                QCOMPARE(record->localEndpoint, QString("192.0.2.99"));
                QCOMPARE(record->metadata.value("reason").toString(), QString("localAddressMismatch"));
                QCOMPARE(record->observedAtUtc.toUTC(), diagnosticTime);
            } else if (kind == "rejectionsOmitted") {
                sawOmitted = true;
                QVERIFY(record->sessionId.isEmpty());
                QCOMPARE(record->metadata.value("omittedCount").toString(), QString("12"));
                QCOMPARE(record->metadata.value("eventScope").toString(), QString("service"));
            } else if (kind == "localAbortRequested") {
                sawAbort = true;
                QVERIFY(!record->sessionId.isEmpty());
                QVERIFY(record->detail.contains("不代表连接已断开"));
                QCOMPARE(record->metadata.value("reason").toString(), QString("networkDisabled"));
            } else if (kind == "disconnectIndication") {
                sawIndication = true;
                QVERIFY(!record->sessionId.isEmpty());
                QVERIFY(record->detail.contains("不能据此判定主动方或根因"));
            }
        }
        QVERIFY(sawRejected); QVERIFY(sawAbort); QVERIFY(sawIndication); QVERIFY(sawOmitted);
        auto targetedReject = rejected;
        targetedReject.association.iedName = "IED1";
        targetedReject.association.networkLeg = "A";
        QVERIFY(QMetaObject::invokeMethod(n.server(), "associationDiagnostic", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::AssociationDiagnostic, targetedReject)));
        const auto stepText = [](const QVariantMap &verdict) {
            QStringList result;
            for (const auto &step : verdict.value("steps").toList()) result << step.toMap().value("text").toString();
            return result.join('\n');
        };
        const QString currentDiagnosticSession = n.sessions().first().toMap().value("logSession").toString();
        const auto accessEvidence = stepText(n.mmsTriage("IED1", "A", {}, "access"));
        QVERIFY(accessEvidence.contains("本地目标地址未匹配"));
        QVERIFY(!stepText(n.mmsTriage("IED1", "B", {}, "access")).contains("本地目标地址未匹配"));
        const auto disconnectEvidence = stepText(n.mmsTriage("IED1", "A", currentDiagnosticSession, "disconnect"));
        QVERIFY(disconnectEvidence.contains("请求中止"));
        QVERIFY(disconnectEvidence.contains("Abort"));
        QVERIFY(!stepText(n.mmsTriage("IED1", "A", firstDiagnosticSession, "disconnect")).contains("请求中止"));
        mmsLogs->setEventSearchText("unrelated search");
        QCOMPARE(stepText(n.mmsTriage("IED1", "A", currentDiagnosticSession, "disconnect")), disconnectEvidence);
        mmsLogs->resetFilters();
        QCOMPARE(n.sessions().size(), 1); // A request and indication do not themselves remove the session.
        const auto channels = n.channels(); const auto fields = n.fields();
        n.removeChannel(0); QCOMPARE(n.channelCount(), 2); QCOMPARE(n.channels(), channels); QCOMPARE(n.fields(), fields);
        n.stopServer();
        QCOMPARE(n.accessServiceState(), QString("stopping"));
        QCOMPARE(n.serverConnectionStatus(), QString("停止中"));
        QCOMPARE(n.serverConnectionPhase(), QString("pending"));
        QTRY_VERIFY(!n.activeServer()); QTRY_VERIFY(n.sessions().isEmpty());
        QCOMPARE(n.accessServiceState(), QString("stopped"));
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        n.removeChannel(0); QCOMPARE(n.channelCount(), 1);
        error.message = "测试注入的停止后迟到模型错误。";
        QVERIFY(QMetaObject::invokeMethod(n.server(), "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));

        const auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        QFile configuredScd(snapshot.server.scdFile); QVERIFY(configuredScd.open(QIODevice::ReadOnly));
        const auto validModel = configuredScd.readAll(); configuredScd.close(); QVERIFY(!validModel.isEmpty());
        const auto writeModel = [&](const QByteArray &contents) {
            if (!configuredScd.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            const bool saved = configuredScd.write(contents) == contents.size() && configuredScd.flush();
            configuredScd.close(); return saved;
        };
        for (int attempt = 0; attempt < 2; ++attempt) {
            // Break only the temporary imported model to exercise a real asynchronous startup failure.
            QVERIFY(writeModel("<SCL>"));
            QSignalSpy startupErrors(n.server(), &Server::errorOccurred);
            n.startServer(); QTRY_VERIFY(!n.busy()); QVERIFY(!n.preview().isEmpty());
            n.confirmNetwork(true);
            QVERIFY(n.serverStarting()); QVERIFY(n.busy());
            QCOMPARE(n.serverConnectionStatus(), QString("启动中"));
            QCOMPARE(n.serverConnectionPhase(), QString("pending"));
            QTRY_VERIFY(!n.busy() && n.server()->state() == Server::Stopped && !startupErrors.isEmpty());
            QVERIFY(!n.serverStarting());
            QCOMPARE(startupErrors.first().first().value<PowerComm::Error>().code, PowerComm::ErrorCode::ParseError);
            QVERIFY(n.sessions().isEmpty());
            QCOMPARE(n.serverConnectionStatus(), QString("启动失败"));
            QCOMPARE(n.serverConnectionPhase(), QString("failed"));
            QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
            if (attempt == 0) {
                QVERIFY(writeModel(validModel)); n.startServer();
                QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
                QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
                QTRY_VERIFY(!n.busy()); QVERIFY(!n.preview().isEmpty()); n.confirmNetwork(false);
                QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
                QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
            }
        }
        QTRY_VERIFY(mmsLogs->eventTotalCount() > 0);
        QTRY_COMPARE(mmsLogs->pendingEventCount(), 0);
        const int retainedCount = mmsLogs->eventTotalCount();
        imports.refresh(); QTRY_VERIFY(!imports.busy() && n.ready());
        QCOMPARE(mmsLogs->eventTotalCount(), retainedCount);
        auto *oldServer = n.server(); QVERIFY(oldServer);
        imports.closeProject(); QVERIFY(!imports.hasProject());
        QCOMPARE(mmsLogs->eventTotalCount(), 0);
        error.message = "关闭工程后迟到的服务错误";
        QVERIFY(QMetaObject::invokeMethod(oldServer, "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QVERIFY(QMetaObject::invokeMethod(oldServer, "associationConnected", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::AssociationInfo, first)));
        QTest::qWait(100);
        QCOMPARE(mmsLogs->eventTotalCount(), 0);
        QVERIFY(n.sessions().isEmpty());
        ProjectFixture another; QVERIFY(configure(another));
        imports.openProject(QUrl::fromLocalFile(another.directory.path())); QTRY_VERIFY(n.ready());
        const auto messageBeforeLateError = n.serverMessage();
        QVERIFY(QMetaObject::invokeMethod(oldServer, "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QVERIFY(QMetaObject::invokeMethod(oldServer, "associationConnected", Qt::DirectConnection,
            Q_ARG(PowerComm::Iec61850::AssociationInfo, second)));
        QTest::qWait(100);
        QCOMPARE(mmsLogs->eventTotalCount(), 0);
        QVERIFY(n.sessions().isEmpty());
        QCOMPARE(n.serverMessage(), messageBeforeLateError);
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
    }
#endif
    void masterMatchSavedChannelNormalization_data()
    {
        QTest::addColumn<int>("savedActive");
        QTest::addColumn<int>("retainedIndex");
        QTest::addColumn<bool>("retainedEnabled");
        QTest::newRow("first") << 0 << 0 << true;
        QTest::newRow("third") << 2 << 2 << true;
        QTest::newRow("negative-active") << -1 << 0 << true;
        QTest::newRow("overflow-active") << 4 << 3 << true;
        QTest::newRow("disabled-current") << 2 << 2 << false;
    }
    void masterMatchSavedChannelNormalization()
    {
        QFETCH(int, savedActive); QFETCH(int, retainedIndex); QFETCH(bool, retainedEnabled);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        snapshot.client.remotePort = server.serverPort(); snapshot.client.activeChannel = savedActive;
        snapshot.client.remoteIp = "127.0.0.9";
        snapshot.client.channels = {{"127.0.0.1", true}, {"127.0.0.2", true}, {"127.0.0.3", true}, {"127.0.0.4", true}};
        snapshot.client.channels[retainedIndex].enabled = retainedEnabled;
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), snapshot.client, snapshot.server, false).isEmpty());
        const auto persistedBeforeOpen = f.rows("SELECT * FROM iec104_config");
        const QString retainedIp = snapshot.client.channels[retainedIndex].remoteIp;
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); QTRY_VERIFY(!imports.pointMatchBusy());
        QCOMPARE(n->max104Channels(), 1); QCOMPARE(n->channelCount(), 1);
        QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        const auto channels = n->channels(); QCOMPARE(channels.size(), 4);
        QCOMPARE(channels[0].toMap().value("ip").toString(), retainedIp);
        QCOMPARE(channels[0].toMap().value("enabled").toBool(), retainedEnabled);
        for (int i = 1; i < channels.size(); ++i) {
            QVERIFY(channels[i].toMap().value("ip").toString().isEmpty());
            QVERIFY(!channels[i].toMap().value("enabled").toBool());
        }
        // Opening only normalizes the in-memory view; persistence requires an explicit save.
        QCOMPARE(f.rows("SELECT * FROM iec104_config"), persistedBeforeOpen);
        const auto fields = n->fields();
        n->addChannel();
        for (const int index : {-1, 1, 3, 4}) {
            n->setChannel(index, true, "127.0.0.8");
            n->setField("activeChannel", index);
            QCOMPARE(n->requestInterrogation(index), quint64(0));
        }
        QCOMPARE(n->channelCount(), 1); QCOMPARE(n->channels(), channels); QCOMPARE(n->fields(), fields);
        QCOMPARE(f.rows("SELECT * FROM iec104_config"), persistedBeforeOpen);
        if (!retainedEnabled) {
            n->connect104(); QVERIFY(!n->busy()); QVERIFY(!n->active104());
            QCOMPARE(f.rows("SELECT * FROM iec104_config"), persistedBeforeOpen);
            n->setChannel(0, true, retainedIp);
        }
        n->connect104(); QTRY_VERIFY(server.hasPendingConnections()); QTRY_VERIFY(!n->busy());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QCOMPARE(peer->localAddress().toIPv4Address(), QHostAddress(retainedIp).toIPv4Address());
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(n->currentClient()->isConnected());
        QVERIFY(!server.hasPendingConnections());
        const auto saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.client.activeChannel, 0); QCOMPARE(saved.client.remoteIp, retainedIp);
        QCOMPARE(saved.client.channels.size(), 4);
        QCOMPARE(saved.client.channels[0].remoteIp, retainedIp); QVERIFY(saved.client.channels[0].enabled);
        for (int i = 1; i < saved.client.channels.size(); ++i) {
            QVERIFY(saved.client.channels[i].remoteIp.isEmpty()); QVERIFY(!saved.client.channels[i].enabled);
        }
        n->disconnect104(); QTRY_VERIFY(!n->active104());
        imports.closeProject(); QVERIFY(!imports.hasProject());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 1); QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        QCOMPARE(n->channels()[0].toMap().value("ip").toString(), retainedIp);
        for (int i = 1; i < n->channels().size(); ++i) QVERIFY(!n->channels()[i].toMap().value("enabled").toBool());
    }
    void fixedServerDefaults_data()
    {
        QTest::addColumn<int>("savedPort"); QTest::addColumn<QString>("savedSide");
        QTest::newRow("standard") << 102 << QString("A");
        QTest::newRow("custom-port-single-b") << 8102 << QString("B");
        QTest::newRow("zero-port-empty-side") << 0 << QString();
        QTest::newRow("overflow-port-invalid-side") << 65536 << QString("invalid");
        QTest::newRow("max-port-single-b") << 65535 << QString("B");
    }
    void fixedServerDefaults()
    {
        QFETCH(int, savedPort); QFETCH(QString, savedSide);
        ProjectFixture f; QVERIFY(configure(f));
        auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        snapshot.server.mmsPort = savedPort; snapshot.server.netType = savedSide;
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), snapshot.client, snapshot.server, true).isEmpty());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready());
        QCOMPARE(n->fields().value("port").toInt(), 102);
        QCOMPARE(n->fields().value("side").toString(), QString("A"));
        n->setField("port", 8102); n->setField("side", "B");
        n->setField("dual", true); n->setField("dual", false);
        QCOMPARE(n->fields().value("port").toInt(), 102);
        QCOMPARE(n->fields().value("side").toString(), QString("A"));
        fillServer(n); n->startServer(); QTRY_VERIFY(!n->busy());
        QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        n->confirmNetwork(false);
        const auto saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.server.mmsPort, 102); QCOMPARE(saved.server.netType, QString("A"));
        QVERIFY(!saved.server.dualNetworkEnabled);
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
        n->addChannel(); QCOMPARE(n->channelCount(), 2);
        const auto beforeServerSave = n->channels();
        n->startServer(); QVERIFY(n->busy()); n->removeChannel(0);
        QCOMPARE(n->channelCount(), 2); QCOMPARE(n->channels(), beforeServerSave);
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        QVERIFY(n->protectsProject()); QVERIFY(!n->activeServer());
        const int countBeforePreviewEdit = n->channelCount(); n->addChannel();
        n->removeChannel(0); QCOMPARE(n->channels(), beforeServerSave);
        QCOMPARE(n->channelCount(), countBeforePreviewEdit);
        imports.closeProject(); QVERIFY(imports.hasProject());
        n->confirmNetwork(false); QVERIFY(!n->protectsProject()); QVERIFY(!n->activeServer());
        n->removeChannel(1); QCOMPARE(n->channelCount(), 1);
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
        if (field == "timeout") QVERIFY(n->message().contains("命令确认超时（100–60000 ms）"));
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM iec104_config").toInt(), 0);
    }
    void masterStationTimestampAdaptation_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<bool>("invalid");
        QTest::addColumn<bool>("validDate");
        QTest::addColumn<bool>("completeSource");
        using Kind = PowerComm::Iec104::TimestampKind;
        QTest::newRow("cp56") << int(Kind::Cp56Time2a) << false << true << true;
        QTest::newRow("cp24-placeholder") << int(Kind::Cp24Time2a) << false << true << false;
        QTest::newRow("no-timestamp") << int(Kind::None) << false << true << false;
        QTest::newRow("invalid-cp56") << int(Kind::Cp56Time2a) << true << true << false;
        QTest::newRow("malformed-cp56") << int(Kind::Cp56Time2a) << false << false << false;
    }
    void masterStationTimestampAdaptation()
    {
        QFETCH(int, kind); QFETCH(bool, invalid); QFETCH(bool, validDate); QFETCH(bool, completeSource);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());
        QmlPointMatchTransport adapter(n, &imports);
        QSignalSpy yx(&adapter, &PointMatchTransport::masterStationYxReceived);
        QSignalSpy yc(&adapter, &PointMatchTransport::masterStationYcReceived);
        QSignalSpy legacyYx(&adapter, &PointMatchTransport::yxReceived);
        QSignalSpy legacyYc(&adapter, &PointMatchTransport::ycReceived);
        PowerComm::Iec104::PointSample sample;
        sample.typeId = 30; sample.ioa = 12; sample.singlePoint = true; sample.quality = 0x10;
        sample.timestamp.kind = static_cast<PowerComm::Iec104::TimestampKind>(kind);
        sample.timestamp.date = validDate ? QDate(2000, 1, 1) : QDate();
        sample.timestamp.time = QTime(0, 5, 6, 7); sample.timestamp.invalid = invalid;
        const QDateTime receivedAt(QDate(2026, 10, 9), QTime(12, 30, 0));
        emit n->currentSampleWithReceipt(sample, receivedAt);
        QCOMPARE(yx.size(), 1); QCOMPARE(yc.size(), 0);
        QCOMPARE(yx.first()[0].toUInt(), 12u); QVERIFY(yx.first()[1].toBool());
        QCOMPARE(yx.first()[2].toUInt(), 0x10u);
        const auto source = yx.first()[3].toDateTime();
        QCOMPARE(source.isValid(), completeSource);
        if (completeSource) QCOMPARE(source, QDateTime(sample.timestamp.date, sample.timestamp.time));
        QCOMPARE(yx.first()[4].toDateTime(), receivedAt);

        sample.typeId = 36; sample.measurement = 12.5;
        emit n->currentSampleWithReceipt(sample, receivedAt);
        QCOMPARE(yc.size(), 1); QCOMPARE(yc.first()[1].toFloat(), 12.5f);
        QCOMPARE(yc.first()[3].toDateTime(), source); QCOMPARE(yc.first()[4].toDateTime(), receivedAt);
        emit n->currentYx(12, true, 0, QDateTime(QDate(2000, 1, 1), QTime(0, 5)));
        emit n->currentYc(12, 12.5f, 0, receivedAt);
        QCOMPARE(legacyYx.size(), 0); QCOMPARE(legacyYc.size(), 0);
        QCOMPARE(yx.size(), 1); QCOMPARE(yc.size(), 1);
    }
    void masterStationSampleFiltering()
    {
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());
        QmlPointMatchTransport adapter(n, &imports);
        QSignalSpy yx(&adapter, &PointMatchTransport::masterStationYxReceived);
        QSignalSpy yc(&adapter, &PointMatchTransport::masterStationYcReceived);
        PowerComm::Iec104::PointSample sample;
        sample.typeId = 1; sample.ioa = 1; sample.singlePoint = true;
        const auto receivedAt = QDateTime::currentDateTime();
        sample.test = true; emit n->currentSampleWithReceipt(sample, receivedAt);
        sample.test = false; sample.negative = true; emit n->currentSampleWithReceipt(sample, receivedAt);
        sample.negative = false; sample.typeId = 100; emit n->currentSampleWithReceipt(sample, receivedAt);
        QCOMPARE(yx.size(), 0); QCOMPARE(yc.size(), 0);
        sample.typeId = 3;
        for (quint8 state = 0; state < 4; ++state) {
            sample.doublePoint = state; emit n->currentSampleWithReceipt(sample, receivedAt);
            QCOMPARE(yx.last()[1].toBool(), state == 2);
            QCOMPARE(yx.last()[2].toUInt(), state == 0 || state == 3 ? 0x80u : 0u);
        }
        sample.typeId = 13; sample.measurement = 4.5; sample.qualityPresent = false;
        emit n->currentSampleWithReceipt(sample, receivedAt);
        QCOMPARE(yc.size(), 1); QCOMPARE(yc.last()[2].toUInt(), 0x80u);
        sample.typeId = 21; emit n->currentSampleWithReceipt(sample, receivedAt);
        QCOMPARE(yc.size(), 2); QCOMPARE(yc.last()[2].toUInt(), 0u);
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
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());QTRY_VERIFY(!imports.pointMatchBusy());
        QCOMPARE(n->max104Channels(), 4);
        QmlPointMatchTransport adapter(n,&imports);QSignalSpy initialized(&adapter,&PointMatchTransport::initializationComplete);
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor());
        auto *diagnostics = qobject_cast<MasterStationDiagnostics *>(monitor->diagnostics());
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        n->setField("port104", server.serverPort()); n->setField("activeChannel", 2);
        for (int i = 0; i < 4; ++i) n->setChannel(i, true, QString("127.0.0.%1").arg(i + 1));
        QSignalSpy samples(n, &NetworkPageState::currentSample);
        QSignalSpy currentYx(n, &NetworkPageState::currentYx);
        QSignalSpy allYx(n, &NetworkPageState::channelYx);
        QSignalSpy acceptedChannels(&adapter, &PointMatchTransport::channelYxReceived);
        QSignalSpy receivedSamples(n, &NetworkPageState::currentSampleWithReceipt);
        QSignalSpy masterYx(&adapter, &PointMatchTransport::masterStationYxReceived);
        QSignalSpy legacyYx(&adapter, &PointMatchTransport::yxReceived);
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
        const auto beforeReceive = QDateTime::currentDateTime();
        for (auto *peer : peers) { peer->write(QByteArray::fromHex("680e0000000001010300010001000001")); peer->flush(); }
        QTRY_COMPARE(allYx.size(), 4);
        QTRY_COMPARE(acceptedChannels.size(), 4);
        QCOMPARE(adapter.acceptanceChannels().size(), 4);
        for (const auto& entry : adapter.acceptanceChannels()) QVERIFY(entry.toMap().value("connected").toBool());
        QSet<int> sources; for (const auto &event : allYx) sources.insert(event[0].toInt());
        QCOMPARE(sources, QSet<int>({0,1,2,3}));
        QTRY_COMPARE(samples.size(), 1); QCOMPARE(monitor->count(), masterMode ? 1 : 0); QTest::qWait(100); QCOMPARE(samples.size(), 1); QCOMPARE(currentYx.size(), 1);
        QCOMPARE(receivedSamples.size(), 1);
        const auto receivedAt = receivedSamples.first()[1].toDateTime();
        QVERIFY(receivedAt >= beforeReceive); QVERIFY(receivedAt <= QDateTime::currentDateTime());
        QCOMPARE(masterYx.size(), 0);
        QCOMPARE(legacyYx.size(), 1);
        diagnostics->filter("RX", "01 01 03 00 01 00 01 00 00 01");
        QTRY_COMPARE(diagnostics->table()->rowCount(), masterMode ? 1 : 0);
        diagnostics->filter("", "");
        QTcpSocket *current = nullptr;
        for (auto *peer : peers) { peer->readAll(); if (peer->localAddress().toIPv4Address() == QHostAddress("127.0.0.3").toIPv4Address()) current = peer; }
        for(auto *peer:peers){peer->write(QByteArray::fromHex("680e0200000064010a00010000000014"));peer->flush();}
        QTRY_COMPARE(initialized.size(),1);QTest::qWait(30);QCOMPARE(initialized.size(),1);
        QSignalSpy giSamples(&adapter,&PointMatchTransport::interrogationYxReceived);
        QSignalSpy giMeasurements(&adapter,&PointMatchTransport::interrogationYcReceived);
        QSignalSpy giFinished(&adapter,&PointMatchTransport::interrogationFinished);
        QMap<int,quint64> requests;
        QCOMPARE(adapter.requestInterrogation(-1),quint64(0));QCOMPARE(adapter.requestInterrogation(4),quint64(0));
        for(int c=0;c<4;++c){requests[c]=adapter.requestInterrogation(c);QVERIFY(requests[c]);QCOMPARE(adapter.requestInterrogation(c),quint64(0));}
        // 总召只有 COT=20 的遥信样本进入验收流，TEST/无效双点显式标记为坏品质。
        PowerComm::Iec104::PointSample probe;probe.isStatus=true;probe.typeId=1;probe.ioa=1;probe.causeOfTransmission=3;
        emit n->channelSample(0,probe);QCOMPARE(giSamples.size(),0);
        probe.causeOfTransmission=20;probe.test=true;emit n->channelSample(0,probe);
        QCOMPARE(giSamples.size(),1);QVERIFY(giSamples.last()[4].toUInt() & 0x80);
        probe.test=false;probe.typeId=3;probe.doublePoint=0;emit n->channelSample(0,probe);
        QCOMPARE(giSamples.size(),2);QVERIFY(giSamples.last()[4].toUInt() & 0x80);giSamples.clear();
        auto measurement=probe;measurement.isStatus=false;measurement.typeId=13;measurement.measurement=12.99;measurement.quality=0;
        emit n->channelSample(0,measurement);QCOMPARE(giMeasurements.size(),1);QCOMPARE(giMeasurements.last()[3].toDouble(),12.99);QCOMPARE(giMeasurements.last()[1].toULongLong(),requests.value(0));
        measurement.causeOfTransmission=3;emit n->channelSample(0,measurement);QCOMPARE(giMeasurements.size(),1);
        measurement.causeOfTransmission=20;measurement.test=true;emit n->channelSample(0,measurement);QVERIFY(giMeasurements.last()[4].toUInt() & 0x80);
        measurement.test=false;measurement.qualityPresent=false;emit n->channelSample(0,measurement);QVERIFY(giMeasurements.last()[4].toUInt() & 0x80);
        measurement.typeId=21;emit n->channelSample(0,measurement);QCOMPARE(giMeasurements.last()[4].toUInt(),0u);
        for(auto *peer:peers) {
            QTRY_VERIFY(peer->bytesAvailable()>=16);const auto request=peer->readAll();QVERIFY(request.contains(QByteArray::fromHex("64010600010000000014")));
            peer->write(QByteArray::fromHex("680e0400020064010700010000000014"));
            peer->write(QByteArray::fromHex("680e0600020001011400010001000001"));
            peer->write(QByteArray::fromHex("680e0800020064010a00010000000014"));peer->flush();
        }
        QTRY_COMPARE(giSamples.size(),4);QTRY_COMPARE(giFinished.size(),4);
        for(const auto &sample:giSamples){QCOMPARE(sample[1].toULongLong(),requests.value(sample[0].toInt()));QVERIFY(sample[3].toBool());QCOMPARE(sample[4].toUInt(),0u);}
        for(const auto &end:giFinished){QCOMPARE(end[1].toULongLong(),requests.value(end[0].toInt()));QVERIFY(end[2].toBool());}
        emit n->channelSample(0,probe);QCOMPARE(giSamples.size(),4);
        QVERIFY(current); QVERIFY(n->currentClient()->sendRemoteControl(1, true)); QTRY_VERIFY(current->bytesAvailable() > 0);
        for (auto *peer : peers) if (peer != current) QCOMPARE(peer->bytesAvailable(), qint64(0));
        QTcpSocket *first=nullptr;for(auto *peer:peers)if(peer->localAddress().toIPv4Address()==QHostAddress("127.0.0.1").toIPv4Address())first=peer;
        QVERIFY(first);const auto released=adapter.requestInterrogation(0);QVERIFY(released);
        QTRY_VERIFY(first->bytesAvailable()>=16);first->readAll();adapter.releaseInterrogation(0,released);
        QCOMPARE(adapter.requestInterrogation(0),quint64(0)); // 取消订阅不能绕过线上总召互斥
        QSignalSpy wireEnd(n,&NetworkPageState::channelInterrogationFinished);
        first->write(QByteArray::fromHex("680e0a00040064014700010000000014"));first->flush();
        QTRY_COMPARE(wireEnd.size(),1);QVERIFY(!wireEnd[0][2].toBool());QCOMPARE(giFinished.size(),4);
        QVERIFY(adapter.requestInterrogation(0));
        current->disconnectFromHost(); QTRY_VERIFY(!n->currentClient()->isConnected()); QVERIFY(n->active104());
        QVERIFY(!n->currentClient()->sendRemoteControl(1, true));
        n->disconnect104(); QTRY_VERIFY(!n->active104());
        if (masterMode) { QVERIFY(diagnostics->count()>0); n->setField("activeChannel", 0); QCOMPARE(diagnostics->count(), 0); }
        const auto saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.client.ip.isEmpty()); QCOMPARE(saved.client.channels.size(), 4);
    }
    void masterMatchReconnectsAfterLost104AndStopsOnRequest()
    {
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); QTRY_VERIFY(!imports.pointMatchBusy());
        n->setField("port104", server.serverPort()); n->setChannel(0, true, "127.0.0.1"); n->connect104();
        QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6); peer->readAll();
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(n->currentClient()->isConnected());
        n->currentClient()->setReconnectIntervalMs(100);
        server.close(); peer->abort();
        QTRY_COMPARE(n->channels()[0].toMap().value("status").toString(), QString("正在重连"));
        QVERIFY(n->active104());
        QTRY_VERIFY(!channelDiagnostic(n, 0).value("error").toString().isEmpty());
        const auto port = n->fields().value("port104").toUInt();
        QVERIFY(server.listen(QHostAddress::LocalHost, quint16(port)));
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
        auto *reconnected = server.nextPendingConnection(); QVERIFY(reconnected);
        QTRY_VERIFY(reconnected->bytesAvailable() >= 6); reconnected->readAll();
        reconnected->write(QByteArray::fromHex("68040b000000")); reconnected->flush();
        QTRY_VERIFY(n->currentClient()->isConnected());
        QCOMPARE(n->channels()[0].toMap().value("status").toString(), QString("已连接"));
        reconnected->abort(); QTRY_COMPARE(n->channels()[0].toMap().value("status").toString(), QString("正在重连"));
        n->finishStopServices(); QTRY_VERIFY(!n->active104());
        QTest::qWait(350); QVERIFY(!server.hasPendingConnections());
    }
    void connectionTimeFollowsActual104Session()
    {
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); QTRY_VERIFY(!imports.pointMatchBusy());
        for (const auto &channel : n->channels()) QVERIFY(channel.toMap().value("connectedAt").toString().isEmpty());
        n->setField("port104", server.serverPort());
        n->setChannel(0, true, "999.0.0.1"); n->connect104();
        QVERIFY(!n->active104()); QVERIFY(!n->busy());
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        fillServer(n); n->setField("sync", false);
        n->setChannel(0, true, "127.0.0.1"); n->connect104();
        QTRY_VERIFY(server.hasPendingConnections()); QTRY_VERIFY(!n->busy());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        QCOMPARE(n->channels()[0].toMap().value("status").toString(), QString("连接中"));
        QVERIFY(!n->channels()[0].toMap().value("connected").toBool());
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        const auto beforeConnect = QDateTime::currentDateTime();
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(n->channels()[0].toMap().value("connected").toBool());
        const auto afterConnect = QDateTime::currentDateTime();
        const auto connectedAt = n->channels()[0].toMap().value("connectedAt").toString();
        QVERIFY(QTime::fromString(connectedAt, "HH:mm:ss").isValid());
        QStringList possibleTimes;
        for (auto second = beforeConnect.toSecsSinceEpoch(); second <= afterConnect.toSecsSinceEpoch(); ++second)
            possibleTimes.append(QDateTime::fromSecsSinceEpoch(second).toLocalTime().toString("HH:mm:ss"));
        QVERIFY(possibleTimes.contains(connectedAt));

        WorkflowState workflow; workflow.setNavigation(imports.workflowNavigation());
        auto navigation = workflow.navigation();
        auto networkPage = navigation[2].toMap(); networkPage.insert("available", true); navigation[2] = networkPage;
        workflow.setNavigation(navigation); // This test exercises the session clock, not import prerequisites.
        workflow.setCurrentPage(2); QCOMPARE(workflow.currentPage(), 2);
        workflow.setCurrentPage(0); workflow.setCurrentPage(2); QCOMPARE(workflow.currentPage(), 2);
        QCOMPARE(n->channels()[0].toMap().value("connectedAt").toString(), connectedAt);
        // Later notifications and an asynchronous server-config save must not start a new session clock.
        QTRY_VERIFY_WITH_TIMEOUT(QDateTime::currentDateTime().toString("HH:mm:ss") != connectedAt, 2000);
        n->refreshRecovery();
        QCOMPARE(n->channels()[0].toMap().value("connectedAt").toString(), connectedAt);
        n->startServer(); QVERIFY(n->busy()); QTRY_VERIFY(!n->busy());
        QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        QCOMPARE(n->channels()[0].toMap().value("connectedAt").toString(), connectedAt);
        n->confirmNetwork(false);
        QCOMPARE(n->channels()[0].toMap().value("connectedAt").toString(), connectedAt);

        n->currentClient()->setReconnectIntervalMs(100);
        const auto port = server.serverPort();
        server.close(); peer->abort();
        QTRY_COMPARE(n->channels()[0].toMap().value("status").toString(), QString("正在重连"));
        QVERIFY(n->active104());
        QVERIFY(!n->channels()[0].toMap().value("connected").toBool());
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        QVERIFY(server.listen(QHostAddress::LocalHost, port));
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000); QTRY_VERIFY(!n->busy());
        auto *reconnectedPeer = server.nextPendingConnection(); QVERIFY(reconnectedPeer);
        QTRY_VERIFY(reconnectedPeer->bytesAvailable() >= 6);
        QCOMPARE(reconnectedPeer->read(6), QByteArray::fromHex("680407000000"));
        QCOMPARE(n->channels()[0].toMap().value("status").toString(), QString("正在重连"));
        QVERIFY(!n->channels()[0].toMap().value("connected").toBool());
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        reconnectedPeer->write(QByteArray::fromHex("68040b000000")); reconnectedPeer->flush();
        QTRY_VERIFY(n->channels()[0].toMap().value("connected").toBool());
        const auto reconnectedAt = n->channels()[0].toMap().value("connectedAt").toString();
        QVERIFY(QTime::fromString(reconnectedAt, "HH:mm:ss").isValid()); QVERIFY(reconnectedAt != connectedAt);
        n->finishStopServices(); QTRY_VERIFY(!n->active104());
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        imports.closeProject(); QVERIFY(!imports.hasProject());
        for (const auto &channel : n->channels()) QVERIFY(channel.toMap().value("connectedAt").toString().isEmpty());
    }
    void masterMatchConfiguredCommonAddressLengthReceivesWireSamples_data()
    {
        QTest::addColumn<int>("length");
        QTest::addColumn<int>("commonAddress");
        QTest::addColumn<QByteArray>("yxFrame");
        QTest::addColumn<QByteArray>("ycFrame");
        // Each APDU has COT=3, IOA 0x010203 / 0x004002, and values 1 / 12.5.
        QTest::newRow("one-byte-ca") << 1 << 1
            << QByteArray::fromHex("680d00000000010103000103020101")
            << QByteArray::fromHex("6811020000000d010300010240000000484100");
        QTest::newRow("two-byte-ca") << 2 << 0x1234
            << QByteArray::fromHex("680e0000000001010300341203020101")
            << QByteArray::fromHex("6812020000000d01030034120240000000484100");
    }
    void masterMatchConfiguredCommonAddressLengthReceivesWireSamples()
    {
        QFETCH(int, length); QFETCH(int, commonAddress);
        QFETCH(QByteArray, yxFrame); QFETCH(QByteArray, ycFrame);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready() && !imports.pointMatchBusy());
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *section = find(window->contentItem(), "btn_network_protocol"); QVERIFY(section);
        QVERIFY(section->setProperty("expanded", true));
        auto *selector = find(window->contentItem(), "cmb_network_ca_length"); QVERIFY(selector);
        QVERIFY(selector->setProperty("currentIndex", length - 1));
        QVERIFY(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, length - 1)));
        QCOMPARE(n->fields().value("commonAddressSize").toInt(), length);
        n->setField("asdu", commonAddress);
        n->setField("port104", server.serverPort());
        n->setChannel(0, true, "127.0.0.1");
        QmlPointMatchTransport adapter(n, &imports);
        QSignalSpy yx(&adapter, &PointMatchTransport::masterStationYxReceived);
        QSignalSpy yc(&adapter, &PointMatchTransport::masterStationYcReceived);
        n->connect104();
        QTRY_VERIFY(server.hasPendingConnections()); QTRY_VERIFY(!n->busy());
        auto saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.client.commonAddressSize, length); QCOMPARE(saved.client.asdu, commonAddress);
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6);
        QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(n->currentClient()->isConnected());
        const auto channelSnapshot = adapter.acceptanceChannels().first().toMap();
        if (length == 1)
            QCOMPARE(channelSnapshot.value("commonAddressSize").toInt(), 1);
        else
            QVERIFY(!channelSnapshot.contains("commonAddressSize"));
        peer->write(yxFrame); peer->write(ycFrame); peer->flush();
        QTRY_COMPARE(yx.size(), 1); QTRY_COMPARE(yc.size(), 1);
        QCOMPARE(yx.first()[0].toUInt(), 0x010203u); QVERIFY(yx.first()[1].toBool());
        QCOMPARE(yx.first()[2].toUInt(), 0u);
        QCOMPARE(yc.first()[0].toUInt(), 0x004002u); QCOMPARE(yc.first()[1].toFloat(), 12.5f);
        QCOMPARE(yc.first()[2].toUInt(), 0u);
        const QByteArray expectedGi = QByteArray::fromHex(length == 1
            ? "640106000100000014" : "64010600341200000014");
        QVERIFY(n->requestInterrogation(0));
        QByteArray received;
        QTRY_VERIFY(([&] { received += peer->readAll(); return received.contains(expectedGi); })());
        n->finishStopServices(); QTRY_VERIFY(!n->active104());
    }

    void masterMatchSingleRealConnectionReceivesInitializationAndSamples()
    {
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        snapshot.client.remotePort = server.serverPort(); snapshot.client.activeChannel = 2;
        snapshot.client.channels = {{"127.0.0.1", true}, {"127.0.0.2", true}, {"127.0.0.3", true}, {"127.0.0.4", true}};
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), snapshot.client, snapshot.server, false).isEmpty());
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); QTRY_VERIFY(!imports.pointMatchBusy());
        QCOMPARE(n->max104Channels(), 1); QCOMPARE(n->channelCount(), 1);
        QmlPointMatchTransport adapter(n, &imports);
        QSignalSpy initialized(&adapter, &PointMatchTransport::initializationComplete);
        QSignalSpy samples(n, &NetworkPageState::currentSample);
        QSignalSpy receivedSamples(n, &NetworkPageState::currentSampleWithReceipt);
        QSignalSpy allYx(n, &NetworkPageState::channelYx);
        QSignalSpy acceptedChannels(&adapter, &PointMatchTransport::channelYxReceived);
        QSignalSpy masterYx(&adapter, &PointMatchTransport::masterStationYxReceived);
        QSignalSpy legacyYx(&adapter, &PointMatchTransport::yxReceived);
        n->connect104(); QTRY_VERIFY(!n->busy());
        QList<QTcpSocket *> peers;
        QTRY_VERIFY_WITH_TIMEOUT(([&] { while (server.hasPendingConnections()) peers << server.nextPendingConnection(); return peers.size() == 1; })(), 5000);
        QTest::qWait(100);
        while (server.hasPendingConnections()) peers << server.nextPendingConnection();
        QCOMPARE(peers.size(), 1);
        auto *peer = peers.first();
        QCOMPARE(peer->localAddress().toIPv4Address(), QHostAddress("127.0.0.3").toIPv4Address());
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(n->currentClient()->isConnected());
        QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        n->setField("activeChannel", 2); QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        imports.closeProject(); QVERIFY(imports.hasProject());
        const auto beforeReceive = QDateTime::currentDateTime();
        peer->write(QByteArray::fromHex("680e0000000001010300010001000001")); peer->flush();
        QTRY_COMPARE(allYx.size(), 1); QCOMPARE(allYx.first()[0].toInt(), 0);
        QTRY_COMPARE(acceptedChannels.size(), 1); QCOMPARE(acceptedChannels.first()[0].toInt(), 0);
        QCOMPARE(adapter.acceptanceChannels().size(), 1);
        QCOMPARE(adapter.acceptanceChannels().first().toMap().value("channel").toInt(), 0);
        QVERIFY(adapter.acceptanceChannels().first().toMap().value("connected").toBool());
        QTRY_COMPARE(samples.size(), 1); QCOMPARE(receivedSamples.size(), 1);
        QTRY_COMPARE(masterYx.size(), 1); QCOMPARE(legacyYx.size(), 0);
        const auto receivedAt = receivedSamples.first()[1].toDateTime();
        QVERIFY(receivedAt >= beforeReceive); QVERIFY(receivedAt <= QDateTime::currentDateTime());
        QVERIFY(!masterYx.first()[3].toDateTime().isValid());
        QCOMPARE(masterYx.first()[4].toDateTime(), receivedAt);
        peer->readAll();
        peer->write(QByteArray::fromHex("680e0200000064010a00010000000014")); peer->flush();
        QTRY_COMPARE(initialized.size(), 1);
        QSignalSpy giSamples(&adapter, &PointMatchTransport::interrogationYxReceived);
        QSignalSpy giFinished(&adapter, &PointMatchTransport::interrogationFinished);
        QCOMPARE(adapter.requestInterrogation(-1), quint64(0));
        for (int i = 1; i <= 4; ++i) {
            QCOMPARE(n->requestInterrogation(i), quint64(0));
            QCOMPARE(adapter.requestInterrogation(i), quint64(0));
        }
        const auto request = adapter.requestInterrogation(0); QVERIFY(request);
        QCOMPARE(adapter.requestInterrogation(0), quint64(0));
        QTRY_VERIFY(peer->bytesAvailable() >= 16);
        QVERIFY(peer->readAll().contains(QByteArray::fromHex("64010600010000000014")));
        peer->write(QByteArray::fromHex("680e0400020064010700010000000014"));
        peer->write(QByteArray::fromHex("680e0600020001011400010001000001"));
        peer->write(QByteArray::fromHex("680e0800020064010a00010000000014")); peer->flush();
        QTRY_COMPARE(giSamples.size(), 1); QTRY_COMPARE(giFinished.size(), 1);
        QCOMPARE(giSamples.first()[0].toInt(), 0); QCOMPARE(giSamples.first()[1].toULongLong(), request);
        QVERIFY(giSamples.first()[3].toBool()); QCOMPARE(giSamples.first()[4].toUInt(), 0u);
        QCOMPARE(giFinished.first()[0].toInt(), 0); QCOMPARE(giFinished.first()[1].toULongLong(), request);
        QVERIFY(giFinished.first()[2].toBool());
        n->disconnect104(); QTRY_VERIFY(!n->active104());
        QCOMPARE(n->requestInterrogation(0), quint64(0));
        imports.closeProject(); QVERIFY(!imports.hasProject());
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
    void sourceFilesAreNotLoaded()
    {
        ProjectFixture f;
        QVERIFY(!f.master().isEmpty()); QVERIFY(!f.rcd().isEmpty());
        const auto missing = MasterStationPointImport::readProject(f.directory.path());
        QVERIFY(!missing.error.isEmpty()); QVERIFY(missing.points.isEmpty());
        QVERIFY(!QFileInfo::exists(f.directory.filePath("project.db")));
        QVERIFY(f.init());
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        // Neither a source file nor unregistered rows count as a committed import.
        QVERIFY(query.exec("INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa) VALUES(1,1,'unregistered',1,7)"));
        const auto unregistered = MasterStationPointImport::readProject(f.directory.path());
        QVERIFY(unregistered.error.contains("数据导入")); QVERIFY(unregistered.points.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM project_file").toInt(), 0);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_point").toInt(), 1);
        const auto &meta = MasterStationMonitor::staticMetaObject;
        QCOMPARE(meta.indexOfMethod("loadPointTable(QUrl)"), -1);
        QCOMPARE(meta.indexOfMethod("loadProjectPointTable(int)"), -1);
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
    void importedPointTableSession()
    {
        ProjectFixture f; QVERIFY(f.init());
        ChannelConfigStore configs; configs.setDatabase(f.db); configs.createTables();
        QSqlQuery q(f.db); QVERIFY(q.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready());
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor()); QVERIFY(monitor);
        QTRY_VERIFY(!imports.busy());
        QCOMPARE(monitor->count(), 0); QVERIFY(monitor->source().isEmpty());
        QVERIFY(monitor->message().contains("数据导入"));
        QVERIFY(imports.canImportPointTable()); QVERIFY(!imports.canImportCime());
        imports.prepareImport(2, QUrl::fromLocalFile(f.rcd()));
        QTRY_VERIFY(imports.awaitingConfirmation()); imports.confirmImport({}, {10,20,30,40});
        QTRY_VERIFY(!imports.busy() && !monitor->loading());
        QCOMPARE(monitor->count(), 0); QVERIFY(monitor->source().isEmpty());
        imports.prepareImport(4, QUrl::fromLocalFile(f.master()));
        QTRY_VERIFY(imports.awaitingConfirmation()); imports.confirmImport({}, {100,200,300});
        QTRY_VERIFY(!imports.busy() && !monitor->loading()); QTRY_COMPARE(monitor->count(), 3);
        QVERIFY(monitor->source().contains("主站点表"));
        QCOMPARE(monitor->table()->data(monitor->table()->index(0,0), Qt::UserRole+2).toUInt(), 101u);
        monitor->search("遥测信号"); QCOMPARE(monitor->table()->rowCount(), 1); monitor->search("");
        const auto files = f.rows("SELECT * FROM project_file ORDER BY id");
        const auto points = f.rows("SELECT * FROM master_point ORDER BY id");
        imports.prepareImport(4, QUrl::fromLocalFile(f.write("empty.xlsx", {})));
        QTRY_VERIFY(!imports.busy()); QVERIFY(!imports.awaitingConfirmation()); QVERIFY(!imports.error().isEmpty());
        QCOMPARE(monitor->count(), 3); QCOMPARE(f.rows("SELECT * FROM project_file ORDER BY id"), files);
        // Changing or deleting the original file cannot alter the saved definitions.
        QVERIFY(!f.write("master.xlsx", "corrupt source").isEmpty());
        imports.refresh(); QTRY_VERIFY(!imports.busy() && !monitor->loading()); QTRY_COMPARE(monitor->count(), 3);
        monitor->clear(); QCOMPARE(monitor->count(), 3);
        QCOMPARE(f.rows("SELECT * FROM master_point ORDER BY id"), points);
        QCOMPARE(f.rows("SELECT * FROM project_file ORDER BY id"), files);
        // A replacement can change definitions only after the data import commits.
        imports.prepareImport(4, QUrl::fromLocalFile(f.master()));
        QTRY_VERIFY(imports.awaitingConfirmation()); QCOMPARE(monitor->count(), 3);
        QCOMPARE(monitor->table()->data(monitor->table()->index(0,0), Qt::UserRole+2).toUInt(), 101u);
        imports.confirmImport({}, {50,60,70});
        QTRY_VERIFY(!imports.busy() && !monitor->loading());
        QTRY_COMPARE(monitor->table()->data(monitor->table()->index(0,0), Qt::UserRole+2).toUInt(), 51u);
        imports.closeProject(); QVERIFY(!imports.hasProject());
        QTRY_VERIFY(!monitor->loading()); QCOMPARE(monitor->count(), 0); QVERIFY(monitor->source().isEmpty());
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
        workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QTRY_VERIFY(find(window->contentItem(), "page_master_monitor"));
        QVERIFY(!find(window->contentItem(), "btn_master_import"));
        QVERIFY(!find(window->contentItem(), "btn_master_project_points"));
        QVERIFY(find(window->contentItem(), "btn_master_data_import"));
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
#ifdef Q_OS_LINUX
    void directNetworkHelperDisablesTimeSync()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        QJsonObject request; QString readError; int launches = 0;
        NetworkInterfaceInfo carrier; carrier.name = "eth0"; carrier.ip = "192.0.2.19"; carrier.netmask = "255.255.255.128";
        NetworkInterfaceInfo other; other.name = "eth1"; other.ip = "192.0.2.20"; other.netmask = "255.255.255.0";
        NetworkPageState n(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                ++launches;
                QFile file(path);
                if (!file.open(QIODevice::ReadOnly)) readError = file.errorString();
                else request = QJsonDocument::fromJson(file.readAll()).object();
                process->start(QCoreApplication::applicationFilePath(),
                               {"--fake-network-helper", "failure", path});
            }, [carrier, other] { return QVector<NetworkInterfaceInfo>{carrier, other}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n.ready() && !n.parametersFrozen());
        fillServer(&n); n.setReceiver(1, "ip", "192.0.2.22");
        n.setReceiver(0, "directInterface", "eth0"); n.setReceiver(1, "directInterface", "eth1");
        n.setField("sync", true); n.setField("sntpIp", "192.0.2.90"); n.setField("sntpCard", "eth1");
        n.setField("directLink", true); n.startServer(); QTRY_VERIFY(!n.busy());
        QVERIFY2(!n.preview().isEmpty(), qPrintable(n.serverMessage()));
        QVERIFY2(!n.parametersFrozen(), qPrintable(n.serverMessage()));
        n.confirmNetwork(true); QTRY_VERIFY(!n.busy());
        QCOMPARE(launches, 1); QVERIFY2(readError.isEmpty(), qPrintable(readError));
        QVERIFY(request.value("plan").toObject().value("direct").toBool());
        ReceiverNetworkPlan plan;
        QVERIFY(ReceiverNetworkPlanPolicy::decode(request.value("plan").toObject(), &plan));
        QCOMPARE(plan.legs.size(), 1); QCOMPARE(plan.legs.first().carrier, QString("eth0"));
        QCOMPARE(plan.legs.first().addresses.first(), QString("192.0.2.19"));
        QCOMPARE(plan.legs.first().mask, QString("255.255.255.128"));
        const auto sync = request.value("timeSync").toObject();
        QVERIFY(sync.contains("enabled")); QVERIFY(!sync.value("enabled").toBool());
        QVERIFY(!n.activeServer());
    }
#endif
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
    void qmlServerStartFeedback_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("station") << QString("station_remote_check");
        QTest::newRow("master-match") << QString("master_station_point_match");
        QTest::newRow("sequence") << QString("sequence_forwarding");
    }
    void qmlServerStartFeedback()
    {
        QFETCH(QString, mode);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        fillServer(n); n->setField("sync", false);
        if (n->channel104Supported()) n->setChannel(0, true, "127.0.0.1");
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *start = find(window->contentItem(), "btn_network_establish"); QVERIFY(start);
        auto *feedback = find(window->contentItem(), "lbl_network_startup_detail"); QVERIFY(feedback);
        auto *bar = find(window->contentItem(), "bar_network_startup"); QVERIFY(bar);
        for (const auto &name : {"btn_network_establish", "btn_network_data_flow", "btn_network_104_details", "btn_network_sessions"}) {
            auto *button = find(window->contentItem(), name); QVERIFY(button);
            if (button->isVisible()) QCOMPARE(button->height(), 36.0);
        }
        auto *channelScroll = find(window->contentItem(), "scv_network_page"); QVERIFY(channelScroll);
        window->resize(1600, 900);
        QTest::qWait(50);
        QCOMPARE(bar->height(), 64.0);
        QTRY_VERIFY(bar->mapToScene(QPointF(0, bar->height())).y() <= channelScroll->mapToScene(QPointF()).y());
        QTRY_VERIFY(qAbs(bar->width() - channelScroll->width()) < 1);
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog);
        auto *invalid = window->findChild<QObject *>("dlg_network_invalid_configuration"); QVERIFY(invalid);
        QQuickItem *invalidMessage = nullptr;
        int savingTransitions = 0; bool savingControlsValid = true, savingFeedbackValid = true;
        connect(n, &NetworkPageState::changed, &engine, [&] {
            if (!n->busy() || n->serverMessage() != QString("正在保存 61850 配置…")) return;
            ++savingTransitions;
            savingControlsValid &= start->isEnabled() && start->property("text").toString() == QString("取消建立");
            savingFeedbackValid &= feedback->isVisible() && feedback->property("text").toString() == n->serverMessage();
        });
        const auto clickStart = [&] {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                start->mapToScene(QPointF(start->width() / 2, start->height() / 2)).toPoint());
        };
        const auto feedbackFits = [&] {
            const QRectF bounds(feedback->mapToScene(QPointF()), QSizeF(feedback->width(), feedback->height()));
            const QRectF barBounds(bar->mapToScene(QPointF()), QSizeF(bar->width(), bar->height()));
            return feedback->isVisible() && feedback->width() > 0 && feedback->height() > 0
                && barBounds.contains(bounds) && bounds.top() >= 0 && bounds.bottom() <= window->height()
                && feedback->property("contentHeight").toReal() <= feedback->height() + 1;
        };
        for (const auto &size : {QSize(1800, 1000), QSize(820, 600)}) {
            window->resize(size); QTest::qWait(50);
            n->setField("netcard", ""); QTRY_VERIFY(start->isEnabled()); clickStart();
            QVERIFY(n->serverMessage().contains("IED 承载网卡"));
            QTRY_VERIFY(invalid->property("visible").toBool());
            invalidMessage = find(window->contentItem(), "lbl_network_invalid_configuration"); QVERIFY(invalidMessage);
            QCOMPARE(invalidMessage->property("text").toString(), n->serverMessage());
            QVERIFY(QMetaObject::invokeMethod(invalid, "accept")); QTRY_VERIFY(!invalid->property("visible").toBool());
            QCOMPARE(feedback->property("text").toString(), n->serverMessage()); QTRY_VERIFY(feedbackFits());
            QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer()); QVERIFY(!n->active104());
            n->setField("netcard", "eth0"); n->setField("ip", "192.0.2.10"); n->setField("mask", "255.255.255.0");
            n->toggleAllIeds(); clickStart(); QVERIFY(n->serverMessage().contains("IED 模拟范围为空"));
            QTRY_VERIFY(invalid->property("visible").toBool());
            QCOMPARE(invalidMessage->property("text").toString(), n->serverMessage());
            QVERIFY(QMetaObject::invokeMethod(invalid, "accept")); QTRY_VERIFY(!invalid->property("visible").toBool());
            QCOMPARE(feedback->property("text").toString(), n->serverMessage()); QTRY_VERIFY(feedbackFits());
            auto *restore = find(window->contentItem(), "btn_network_restore_ieds"); QVERIFY(restore);
            QTRY_VERIFY(restore->isVisible() && restore->hasActiveFocus());
            QVERIFY(QMetaObject::invokeMethod(restore, "clicked"));
            QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size());
        }
        n->setField("ip", "192.0.2.999"); clickStart();
        QVERIFY(n->serverMessage().contains("本机 IPv4 地址"));
        QTRY_VERIFY(invalid->property("visible").toBool());
        QCOMPARE(invalidMessage->property("text").toString(), n->serverMessage());
        QVERIFY(QMetaObject::invokeMethod(invalid, "accept")); QTRY_VERIFY(!invalid->property("visible").toBool());
        QCOMPARE(feedback->property("text").toString(), n->serverMessage()); QTRY_VERIFY(feedbackFits());
        auto *card = find(window->contentItem(), "cmb_network_card_a"); QVERIFY(card); QTRY_VERIFY(card->hasActiveFocus());
        n->setField("ip", "192.0.2.10");
        QCOMPARE(n->fields().value("ip").toString(), QString("192.0.2.10"));
        const int beforeSave = savingTransitions; clickStart();
        QVERIFY(savingTransitions > beforeSave); QVERIFY(savingControlsValid); QVERIFY(savingFeedbackValid);
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->serverMessage()));
        QTRY_VERIFY(dialog->property("visible").toBool()); QVERIFY(!start->isEnabled()); QVERIFY(!n->active104());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(n->preview().isEmpty()); QVERIFY(!n->startupInProgress());
        QTRY_VERIFY(start->isEnabled()); QTRY_VERIFY(feedbackFits());
        const auto saved = f.rows("SELECT * FROM protocol_61850_config"); QVERIFY(!saved.isEmpty());
        const QString injectedError = QString("injected_61850_save_failure：保存失败，请检查数据库后重试。").repeated(4);
        QVERIFY(query.exec(QString("CREATE TRIGGER reject_server_feedback BEFORE UPDATE ON protocol_61850_config "
            "BEGIN SELECT RAISE(ABORT,'%1'); END").arg(injectedError)));
        n->setField("ip", "192.0.2.12"); clickStart(); QTRY_VERIFY(!n->busy());
        QVERIFY(n->serverMessage().contains("injected_61850_save_failure")); QVERIFY(n->startupFailed());
        QVERIFY(feedback->property("text").toString().contains(injectedError)); QTRY_VERIFY(feedbackFits());
        QVERIFY(feedback->property("lineCount").toInt() > 1); QVERIFY(n->preview().isEmpty());
        QVERIFY(!n->activeServer()); QVERIFY(!n->active104()); QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), saved);
        QVERIFY(query.exec("DROP TRIGGER reject_server_feedback"));
        imports.prepareImport(1, QUrl::fromLocalFile(f.scd())); QVERIFY(n->parametersFrozen());
        QTRY_VERIFY(!start->isEnabled()); n->establishChannels();
        QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), saved);
        QTRY_VERIFY(imports.awaitingConfirmation()); imports.cancelImport();
        QTRY_VERIFY(!n->parametersFrozen()); workflow.setCurrentPage(2); QTRY_VERIFY(start->isEnabled());
        QVERIFY(warnings.isEmpty());
    }
    void protocolFeedbackIsolation_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<bool>("client"); QTest::addColumn<bool>("server");
        QTest::newRow("station") << QString("station_remote_check") << true << true;
        QTest::newRow("master-match") << QString("master_station_point_match") << true << true;
        QTest::newRow("master-simulation") << QString("master_station_simulation") << true << false;
        QTest::newRow("sequence") << QString("sequence_forwarding") << false << true;
    }
    void protocolFeedbackIsolation()
    {
        QFETCH(QString, mode); QFETCH(bool, client); QFETCH(bool, server);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *feedback = find(window->contentItem(), "lbl_network_startup_detail"); QVERIFY(feedback);
        QCOMPARE(find(window->contentItem(), "card_network_104")->isVisible(), client);
        QCOMPARE(find(window->contentItem(), "card_network_server")->isVisible(), server);
        QVERIFY(!find(window->contentItem(), "footer_network_client")); QVERIFY(!find(window->contentItem(), "footer_network_server"));
        QString clientError;
        if (client) {
            n->setChannel(0, true, "999.0.2.1"); n->connect104();
            clientError = n->clientMessage(); QVERIFY(clientError.contains("IPv4 地址"));
            QCOMPARE(n->message(), clientError); QVERIFY(n->serverMessage().isEmpty()); QVERIFY(!n->busy()); QVERIFY(!n->active104());
        }
        if (server) {
            fillServer(n); n->setField("sync", false); n->toggleAllIeds(); n->startServer();
            QCOMPARE(n->serverMessage(), QString("当前 IED 模拟范围为空，请恢复工程范围。"));
            QCOMPARE(n->message(), n->serverMessage()); QCOMPARE(n->clientMessage(), clientError);
            QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer());
        }
        QTcpServer peerServer;
        if (client) {
            const QString retainedServerMessage = n->serverMessage();
            QVERIFY(peerServer.listen(QHostAddress::LocalHost, 0));
            n->setField("port104", peerServer.serverPort()); n->setChannel(0, true, "127.0.0.1");
            n->connect104(); QTRY_VERIFY(!n->busy()); QTRY_VERIFY(peerServer.hasPendingConnections());
            auto *peer = peerServer.nextPendingConnection(); QVERIFY(peer); QTRY_VERIFY(peer->bytesAvailable() >= 6);
            QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
            QTRY_VERIFY(n->currentClient() && n->currentClient()->isConnected());
            QCOMPARE(n->serverMessage(), retainedServerMessage);
            PowerComm::Error error; error.message = QString("测试注入的 104 异步错误，61850 配置提示应保持不变。").repeated(8);
            QVERIFY(QMetaObject::invokeMethod(n->currentClient(), "errorOccurred", Qt::QueuedConnection, Q_ARG(PowerComm::Error, error)));
            QTRY_COMPARE(n->clientMessage(), QString("104 通道 1：") + error.message);
            QCOMPARE(n->message(), n->clientMessage()); QCOMPARE(n->serverMessage(), retainedServerMessage);
        }
        n->finishStopServices(); QTRY_VERIFY(!n->active104()); imports.closeProject(); QVERIFY(!imports.hasProject());
        QVERIFY(n->clientMessage().isEmpty()); QVERIFY(n->serverMessage().isEmpty()); QVERIFY(n->message().isEmpty());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QVERIFY(n->clientMessage().isEmpty()); QVERIFY(n->serverMessage().isEmpty());
        imports.closeProject();
        const auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        auto corruptServer = snapshot.server; corruptServer.receiverNetworkJson = "invalid receiver configuration";
        ChannelConfigStore configs; configs.setDatabase(f.db); QString saveError;
        QVERIFY2(configs.saveProtocol61850Config(1, corruptServer, &saveError), qPrintable(saveError));
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(imports.hasProject() && !imports.busy() && !n->busy());
        QVERIFY(!n->ready()); QVERIFY(n->message().contains("接收方配置损坏"));
        workflow.setCurrentPage(2); QTRY_COMPARE(feedback->property("text").toString(), n->message());
        if (client) QCOMPARE(n->clientMessage(), n->message()); else QVERIFY(n->clientMessage().isEmpty());
        if (server) QCOMPARE(n->serverMessage(), n->message()); else QVERIFY(n->serverMessage().isEmpty());
        imports.closeProject(); QVERIFY(n->message().isEmpty()); QVERIFY(warnings.isEmpty());
    }
    void qmlPage()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());
        fillServer(n); workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *sntp = find(window->contentItem(), "btn_network_sntp"); QVERIFY(sntp);
        auto *sntpDetails = find(window->contentItem(), "grp_network_sntp_details"); QVERIFY(sntpDetails);
        QVERIFY(sntp->property("expanded").toBool()); QVERIFY(sntpDetails->isVisible());
        QVERIFY(QMetaObject::invokeMethod(sntp, "clicked")); QVERIFY(!sntpDetails->isVisible());
        n->setField("sync", true);
        QVERIFY(!sntpDetails->isVisible());
        QVERIFY(QMetaObject::invokeMethod(sntp, "clicked")); QVERIFY(sntpDetails->isVisible());
        QVERIFY(QMetaObject::invokeMethod(sntp, "clicked")); QVERIFY(!sntpDetails->isVisible());
        QVERIFY(n->fields().value("sync").toBool());
        n->setField("sync", false);
        auto *addChannel = find(window->contentItem(), "btn_network_add_channel"); QVERIFY(addChannel);
        auto *active = find(window->contentItem(), "cmb_network_active"); QVERIFY(active);
        auto *activeSection = find(window->contentItem(), "grp_network_active"); QVERIFY(activeSection);
        QTRY_COMPARE(active->property("count").toInt(), 1);
        QVERIFY(!activeSection->isVisible()); QVERIFY(!active->isVisible());
        QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        QVERIFY(!find(window->contentItem(), "le_network_104_1"));
        for (int count = 2; count <= 4; ++count) {
            QVERIFY(QMetaObject::invokeMethod(addChannel, "clicked"));
            QTRY_COMPARE(active->property("count").toInt(), count);
            QVERIFY(activeSection->isVisible()); QVERIFY(active->isVisible());
            QVERIFY(find(window->contentItem(), QString("le_network_104_%1").arg(count - 1)));
        }
        QVERIFY(!addChannel->isVisible());
        auto *dual = find(window->contentItem(), "btn_network_dual"); QVERIFY(dual);
        QVERIFY(QMetaObject::invokeMethod(dual, "clicked")); QVERIFY(n->fields().value("dual").toBool());
        QVERIFY(find(window->contentItem(), "cmb_network_card_b")->isVisible());
        auto *single = find(window->contentItem(), "btn_network_single"); QVERIFY(single);
        QVERIFY(QMetaObject::invokeMethod(single, "clicked")); QVERIFY(!n->fields().value("dual").toBool());
        QVERIFY(!find(window->contentItem(), "cmb_network_card_b")->isVisible());
        auto *protocol = find(window->contentItem(), "btn_network_protocol"); QVERIFY(protocol); QVERIFY(!protocol->property("expanded").toBool());
        auto *pageScroll = find(window->contentItem(), "scv_network_page"); QVERIFY(pageScroll);
        auto *clientScroll = find(window->contentItem(), "scv_network_client"); QVERIFY(clientScroll);
        auto *pageFlick = qobject_cast<QQuickItem *>(pageScroll->property("contentItem").value<QObject *>()); QVERIFY(pageFlick);
        auto *clientFlick = qobject_cast<QQuickItem *>(clientScroll->property("contentItem").value<QObject *>()); QVERIFY(clientFlick);
        auto *clientCard = find(window->contentItem(), "card_network_104"); QVERIFY(clientCard);
        QTRY_VERIFY(pageFlick->width() > 0 && pageFlick->height() > 0 && clientFlick->width() > 0 && clientFlick->height() > 0);
        QVERIFY(showNetworkCard(pageFlick, clientCard));
        QVERIFY(showNetworkCard(clientFlick, protocol));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          protocol->mapToScene(QPointF(protocol->width() / 2, protocol->height() / 2)).toPoint());
        QTRY_VERIFY(protocol->property("expanded").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          protocol->mapToScene(QPointF(protocol->width() - 6, protocol->height() / 2)).toPoint());
        QTRY_VERIFY(!protocol->property("expanded").toBool());
        auto *add = find(window->contentItem(), "btn_network_add_receiver"); QVERIFY(add); QVERIFY(QMetaObject::invokeMethod(add, "clicked"));
        QCOMPARE(n->receivers().size(), 3);
        auto *remove = find(window->contentItem(), "btn_network_remove_receiver_2"); QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked")); QCOMPARE(n->receivers().size(), 2);
        window->resize(1200, 650);
        QVERIFY(protocol->setProperty("expanded", true));
        auto *iedCount = find(window->contentItem(), "lbl_network_ied_count"); QVERIFY(iedCount);
        QVERIFY(iedCount->isVisible());
        QCOMPARE(iedCount->property("text").toString(), QString::number(n->ieds().size()) + " 台");
        auto *serverScroll = find(window->contentItem(), "scv_network_server"); QVERIFY(serverScroll);
        auto *bar = find(window->contentItem(), "bar_network_startup"); QVERIFY(bar);
        auto *start = find(window->contentItem(), "btn_network_establish"); QVERIFY(start);
        QCoreApplication::processEvents();
        auto *serverFlick = qobject_cast<QQuickItem *>(serverScroll->property("contentItem").value<QObject *>()); QVERIFY(serverFlick);
        const auto barPosition = bar->mapToScene(QPointF());
        QVERIFY(clientFlick->setProperty("contentY", 80)); QVERIFY(serverFlick->setProperty("contentY", 100));
        QCoreApplication::processEvents(); QCOMPARE(bar->mapToScene(QPointF()), barPosition);
        QVERIFY(!find(window->contentItem(), "bar_workflow_status")->isVisible());
        for (const auto &size : {QSize(1920, 1000), QSize(1100, 650), QSize(820, 600)}) {
            window->resize(size); QTest::qWait(50);
            const QRectF bounds(start->mapToScene(QPointF()), QSizeF(start->width(), start->height()));
            QVERIFY(start->isVisible()); QVERIFY(QRectF(QPointF(), size).contains(bounds));
        }
        QVERIFY(protocol->setProperty("expanded", false));
        window->resize(1440, 900);
        n->toggleAllIeds();
        QCOMPARE(n->fields().value("selectedCount").toInt(), 0);
        auto *restore = find(window->contentItem(), "btn_network_restore_ieds"); QVERIFY(restore); QVERIFY(restore->isVisible());
        QVERIFY(QMetaObject::invokeMethod(restore, "clicked"));
        QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size());
        QVERIFY(!restore->isVisible());
        QVERIFY(n->ieds().size() > 1);
        n->selectIed(n->ieds().first().toMap().value("name").toString(), false);
        QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size() - 1);
        QVERIFY(!restore->isVisible());
        n->toggleAllIeds();
        QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size());
        for (int i = 0; i < n->channelCount(); ++i) n->setChannel(i, true, QString("127.0.0.%1").arg(i + 1));
        QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog); QVERIFY(dialog->property("visible").toBool());
        auto *cancel = find(window->contentItem(), "btn_network_preview_cancel"); QVERIFY(cancel);
        auto *confirm = find(window->contentItem(), "btn_network_preview_confirm"); QVERIFY(confirm);
        auto *details = find(window->contentItem(), "txb_network_preview"); QVERIFY(details);
        QVERIFY(details->property("text").toString().contains("为什么需要这些网络配置"));
        QCOMPARE(confirm->property("text").toString(), QString("确认并建立通道"));
        QVERIFY(cancel->mapToScene(QPointF()).x() > window->width() / 2);
        const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
        if (!capture.isEmpty()) {
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".applydialog.png"));
            workflow.setTheme(1); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + ".applydialog.light.png"));
            workflow.setTheme(0);
        }
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked")); QVERIFY(n->preview().isEmpty());
        workflow.setTheme(2); QCoreApplication::processEvents(); workflow.setTheme(0);
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        workflow.setCurrentPage(2);
        QCOMPARE(n->channelCount(), 1);
        QVERIFY(!activeSection->isVisible()); QVERIFY(!active->isVisible());
        if (!capture.isEmpty()) {
            workflow.setTheme(1); window->resize(1440,900);
            n->setChannel(0, true, "192.0.2.21");
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".manual.single.png"));
            n->setField("dual", true);
            serverFlick->setProperty("contentY", 0);
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".manual.dual.png"));
            n->setField("dual", false);
            workflow.setTheme(0);
            window->resize(1920,1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture));
            QVERIFY(protocol->setProperty("expanded", true));
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".protocol.png"));
            QVERIFY(protocol->setProperty("expanded", false));
            window->resize(1440,650); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".short.png"));
            window->resize(1920,1000);
            serverFlick->setProperty("contentY", 0);
            auto *iedDetails = find(window->contentItem(), "btn_network_ieds"); QVERIFY(iedDetails);
            QVERIFY(iedDetails->setProperty("expanded", true));
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".ieds.png"));
            QVERIFY(sntp->setProperty("expanded", true));
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".sntp.png"));
            QVERIFY(sntp->setProperty("expanded", false));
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
