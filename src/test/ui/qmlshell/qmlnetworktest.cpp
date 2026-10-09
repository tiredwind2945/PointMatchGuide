#include <QStandardPaths>
#include "platform/network/common/networkinterfacequery.h"
#include <QSet>
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/networkpagestate.h"
#include "ui/qml/qmlpointmatchtransport.h"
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
        n.restoreNetwork(); QVERIFY(n.recoveryPreview()); QVERIFY(n.preview().contains("192.0.2.11"));
        n.confirmNetwork(false); QVERIFY(n.preview().isEmpty()); QCOMPARE(launches, 0);
        QVERIFY(n.message().contains("已取消清理")); QVERIFY(n.recoveryPending());
        n.restoreNetwork(); snapshot.resources.append("回程路由：203.0.113.30 · 网卡 eth0");
        n.confirmNetwork(true); QCOMPARE(launches, 0); QVERIFY(n.preview().contains("203.0.113.30"));
        QVERIFY(n.message().contains("范围已变化"));
        n.confirmNetwork(true); QCOMPARE(launches, 1); QVERIFY(n.serverStatus().contains("正在清理"));
        QTRY_VERIFY(!n.busy()); QVERIFY(n.serverStatus().contains("清理失败")); QVERIFY(n.recoveryPending()); QVERIFY(!n.activeServer());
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
        QVERIFY(n.preview().contains("保留原有网络配置"));
        if (!capture.isEmpty()) { QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".cleanupdialog.png")); }
        snapshot.resources.append("网卡启用状态：eth0");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(dialog->property("visible").toBool()); QVERIFY(n.preview().contains("网卡启用状态"));
        QVERIFY(n.message().contains("范围已变化")); QVERIFY(!n.busy());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject")); QVERIFY(n.preview().isEmpty());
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
        QTest::newRow("station") << QString("station_remote_check") << true << true
            << QString("远动机") << QString("104 主站")
            << QString("连接远动机，接收遥信与遥测") << QString("远动机端口");
        QTest::newRow("master-simulation") << QString("master_station_simulation") << true << false
            << QString("远动机") << QString("104 主站")
            << QString("连接远动机，接收遥信与遥测") << QString("远动机端口");
        QTest::newRow("master-match") << QString("master_station_point_match") << true << true
            << QString("主站对点模块") << QString("104 主站对点接收")
            << QString("连接主站对点模块，接收初始化和测试点位") << QString("主站对点模块端口");
        QTest::newRow("sequence") << QString("sequence_forwarding") << false << true
            << QString() << QString() << QString() << QString();
        QTest::newRow("unknown") << QString("unknown_mode") << false << false
            << QString() << QString() << QString() << QString();
    }
    void modeSpecificNetwork()
    {
        QFETCH(QString, mode); QFETCH(bool, client); QFETCH(bool, server);
        QFETCH(QString, remoteName); QFETCH(QString, headerTitle); QFETCH(QString, headerSubtitle); QFETCH(QString, portLabel);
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
        WorkflowState workflow; workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window); window->resize(1920, 1000);
        auto *clientCard = find(window->contentItem(), "card_network_104"); QVERIFY(clientCard);
        auto *serverCard = find(window->contentItem(), "card_network_server"); QVERIFY(serverCard);
        QTRY_COMPARE(clientCard->isVisible(), client); QTRY_COMPARE(serverCard->isVisible(), server);
        if (client) {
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
            auto *asduHelp = find(window->contentItem(), "lbl_network_104_asdu_help"); QVERIFY(asduHelp);
            auto *shared = find(window->contentItem(), "lbl_network_104_shared"); QVERIFY(shared);
            QVERIFY(!timeout->isVisible()); QVERIFY(!timeoutHelp->isVisible());
            QVERIFY(!asduHelp->isVisible()); QVERIFY(!shared->isVisible());
            QVERIFY(QMetaObject::invokeMethod(protocol, "clicked"));
            QTRY_VERIFY(protocol->property("expanded").toBool());
            QTRY_VERIFY(port->isVisible()); QTRY_VERIFY(asdu->isVisible());
            QTRY_VERIFY(asduHelp->isVisible()); QTRY_VERIFY(shared->isVisible());
            QCOMPARE(timeout->property("label").toString(), QString("命令确认超时（ms）"));
            const bool masterMatch = mode == "master_station_point_match";
            QTRY_COMPARE(timeout->isVisible(), !masterMatch);
            QTRY_COMPARE(timeoutHelp->isVisible(), !masterMatch);
            QCOMPARE(timeoutHelp->property("text").toString(), QString("仅用于遥控/遥调的命令确认，不影响连接或初始化等待。"));
            QCOMPARE(asduHelp->property("text").toString(), masterMatch
                ? QString("公共地址（CA）应与主站对点模块发送的测试数据一致。")
                : QString("公共地址（CA）应与远动机配置一致。"));
            QCOMPARE(shared->property("text").toString(), QString("以下协议参数由全部 104 通道共用。"));
            auto *scope = find(window->contentItem(), "lbl_network_104_channel_scope"); QVERIFY(scope);
            QTRY_VERIFY(scope->isVisible());
            const auto scopeText = scope->property("text").toString();
            QCOMPARE(scopeText, masterMatch
                ? QString("仅当前通道用于接收初始化和测试点位，其他通道不参与本轮转发。")
                : mode == "station_remote_check"
                    ? QString("站内自动策略核对全部已启用的 104 通道；当前操作通道用于普通监视和遥控/遥调。")
                    : QString("人工预验收同时核对全部已启用的 104 通道；当前操作通道用于接收监视和遥控/遥调。"));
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
            QVERIFY(!asduHelp->isVisible()); QVERIFY(!shared->isVisible());
            QVERIFY(scope->isVisible());
            auto *channel = find(window->contentItem(), "chk_network_104_0"); QVERIFY(channel);
            QCOMPARE(channel->property("text").toString(), remoteName + " 1");
            auto *ip = find(window->contentItem(), "le_network_104_0"); QVERIFY(ip);
            QCOMPARE(ip->property("placeholderText").toString(), "填写" + remoteName + " IP 地址");
            auto *add = find(window->contentItem(), "btn_network_add_channel"); QVERIFY(add);
            QCOMPARE(add->property("text").toString(), "添加" + remoteName);
            QVERIFY(QMetaObject::invokeMethod(add, "clicked")); QTRY_COMPARE(n->channelCount(), 2);
            QTRY_VERIFY(activeSection->isVisible()); QTRY_VERIFY(active->isVisible());
            QTRY_COMPARE(active->property("currentText").toString(), remoteName + " 1");
            auto *activeRole = find(window->contentItem(), "lbl_network_active_role"); QVERIFY(activeRole);
            QTRY_VERIFY(activeRole->isVisible());
            QCOMPARE(activeRole->property("text").toString(), masterMatch
                ? QString("当前通道 · 主站数据接收") : QString("当前操作通道 · 接收监视与遥控/遥调"));
            QVERIFY(scope->isVisible()); QCOMPARE(scope->property("text").toString(), scopeText);
            auto *secondChannel = find(window->contentItem(), "chk_network_104_1"); QVERIFY(secondChannel);
            QCOMPARE(secondChannel->property("text").toString(), remoteName + " 2");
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
        QTest::addColumn<bool>("masterMatch");
        QTest::newRow("station") << false << false;
        QTest::newRow("master") << true << false;
        QTest::newRow("master-match") << false << true;
    }
    void fourRealConnectionsIsolateSamplesAndCommands()
    {
        QFETCH(bool, masterMode);QFETCH(bool, masterMatch);
        ProjectFixture f; QVERIFY(configure(f));
        if (masterMode) { QSqlQuery q(f.db); QVERIFY(q.exec("UPDATE project SET point_match_mode='master_station_simulation'")); }
        if(masterMatch){QSqlQuery q(f.db);QVERIFY(q.exec("UPDATE project SET point_match_mode='master_station_point_match'"));}
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());QTRY_VERIFY(!imports.pointMatchBusy());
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
        QCOMPARE(masterYx.size(), masterMatch ? 1 : 0);
        QCOMPARE(legacyYx.size(), masterMatch ? 0 : 1);
        if (masterMatch) {
            QVERIFY(!masterYx.first()[3].toDateTime().isValid());
            QCOMPARE(masterYx.first()[4].toDateTime(), receivedAt);
        }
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
        fillServer(n); workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *sntp = find(window->contentItem(), "btn_network_sntp"); QVERIFY(sntp);
        auto *sntpDetails = find(window->contentItem(), "grp_network_sntp_details"); QVERIFY(sntpDetails);
        QVERIFY(!sntp->property("expanded").toBool()); QVERIFY(!sntpDetails->isVisible());
        QVERIFY(QMetaObject::invokeMethod(sntp, "clicked")); QVERIFY(sntpDetails->isVisible());
        n->setField("sync", true);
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
        QVERIFY(!addChannel->isEnabled());
        auto *dual = find(window->contentItem(), "btn_network_dual"); QVERIFY(dual);
        QVERIFY(QMetaObject::invokeMethod(dual, "clicked")); QVERIFY(n->fields().value("dual").toBool());
        QVERIFY(find(window->contentItem(), "cmb_network_card_b")->isVisible());
        auto *single = find(window->contentItem(), "btn_network_single"); QVERIFY(single);
        QVERIFY(QMetaObject::invokeMethod(single, "clicked")); QVERIFY(!n->fields().value("dual").toBool());
        QVERIFY(!find(window->contentItem(), "cmb_network_card_b")->isVisible());
        auto *protocol = find(window->contentItem(), "btn_network_protocol"); QVERIFY(protocol); QVERIFY(!protocol->property("expanded").toBool());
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
        auto *iedDetails = find(window->contentItem(), "btn_network_ieds"); QVERIFY(iedDetails);
        QVERIFY(iedDetails->setProperty("expanded", true));
        auto *clientScroll = find(window->contentItem(), "scv_network_client"); QVERIFY(clientScroll);
        auto *serverScroll = find(window->contentItem(), "scv_network_server"); QVERIFY(serverScroll);
        auto *clientFooter = find(window->contentItem(), "footer_network_client"); QVERIFY(clientFooter);
        auto *serverFooter = find(window->contentItem(), "footer_network_server"); QVERIFY(serverFooter);
        QCoreApplication::processEvents();
        auto *clientFlick = qobject_cast<QQuickItem *>(clientScroll->property("contentItem").value<QObject *>()); QVERIFY(clientFlick);
        auto *serverFlick = qobject_cast<QQuickItem *>(serverScroll->property("contentItem").value<QObject *>()); QVERIFY(serverFlick);
        QTRY_VERIFY(clientFlick->property("contentHeight").toReal() > clientFlick->height());
        QTRY_VERIFY(serverFlick->property("contentHeight").toReal() > serverFlick->height());
        const auto clientPosition = clientFooter->mapToScene(QPointF());
        const auto serverPosition = serverFooter->mapToScene(QPointF());
        QVERIFY(clientFlick->setProperty("contentY", 80));
        QVERIFY(serverFlick->setProperty("contentY", 100));
        QCoreApplication::processEvents();
        QCOMPARE(clientFooter->mapToScene(QPointF()), clientPosition);
        QCOMPARE(serverFooter->mapToScene(QPointF()), serverPosition);
        QVERIFY(clientFooter->mapToScene(QPointF(0, clientFooter->height())).y() <= window->height());
        QVERIFY(serverFooter->mapToScene(QPointF(0, serverFooter->height())).y() <= window->height());
        QVERIFY(clientFooter->mapToScene(QPointF()).y() >= clientFlick->mapToScene(QPointF(0, clientFlick->height())).y());
        QVERIFY(serverFooter->mapToScene(QPointF()).y() >= serverFlick->mapToScene(QPointF(0, serverFlick->height())).y());
        QVERIFY(protocol->setProperty("expanded", false));
        QVERIFY(iedDetails->setProperty("expanded", false));
        window->resize(1440, 900);
        auto *all = find(window->contentItem(), "btn_network_ied_all"); QVERIFY(all); QVERIFY(QMetaObject::invokeMethod(all, "clicked"));
        QCOMPARE(n->fields().value("selectedCount").toInt(), 0);
        QCOMPARE(all->property("checkState").toInt(), int(Qt::Unchecked));
        QVERIFY(QMetaObject::invokeMethod(all, "clicked"));
        QCOMPARE(all->property("checkState").toInt(), int(Qt::Checked));
        QVERIFY(n->ieds().size() > 1);
        n->selectIed(n->ieds().first().toMap().value("name").toString(), false);
        QCOMPARE(all->property("checkState").toInt(), int(Qt::PartiallyChecked));
        QVERIFY(QMetaObject::invokeMethod(all, "clicked"));
        QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size());
        QCOMPARE(all->property("checkState").toInt(), int(Qt::Checked));
        auto *start = find(window->contentItem(), "btn_network_start_server"); QVERIFY(start); QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog); QVERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject")); QVERIFY(n->preview().isEmpty());
        workflow.setTheme(2); QCoreApplication::processEvents(); workflow.setTheme(0);
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 1);
        QVERIFY(!activeSection->isVisible()); QVERIFY(!active->isVisible());
        const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
        if (!capture.isEmpty()) {
            window->resize(1920,1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture));
            QVERIFY(protocol->setProperty("expanded", true));
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".protocol.png"));
            QVERIFY(protocol->setProperty("expanded", false));
            window->resize(1440,650); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".short.png"));
            window->resize(1920,1000);
            QVERIFY(iedDetails->setProperty("expanded", true));
            serverFlick->setProperty("contentY", 0);
            QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".ieds.png"));
            QVERIFY(iedDetails->setProperty("expanded", false));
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
