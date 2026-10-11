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
        QVERIFY(cancel->mapToScene(QPointF()).x() > window->width() / 2);
        QVERIFY(confirm->mapToScene(QPointF()).x() > cancel->mapToScene(QPointF()).x());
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
            << QString("远动机") << QString("104 主站")
            << QString("连接远动机，接收遥信与遥测") << QString("远动机端口") << 4;
        QTest::newRow("master-simulation") << QString("master_station_simulation") << true << false
            << QString("远动机") << QString("104 主站")
            << QString("连接远动机，接收遥信与遥测") << QString("远动机端口") << 4;
        QTest::newRow("master-match") << QString("master_station_point_match") << true << true
            << QString("主站对点模块") << QString("104 主站对点接收")
            << QString("连接主站对点模块，接收初始化和测试点位") << QString("主站对点模块端口") << 1;
        QTest::newRow("sequence") << QString("sequence_forwarding") << false << true
            << QString() << QString() << QString() << QString() << 0;
        QTest::newRow("unknown") << QString("unknown_mode") << false << false
            << QString() << QString() << QString() << QString() << 0;
    }
    void modeSpecificNetwork()
    {
        QFETCH(QString, mode); QFETCH(bool, client); QFETCH(bool, server);
        QFETCH(QString, remoteName); QFETCH(QString, headerTitle); QFETCH(QString, headerSubtitle); QFETCH(QString, portLabel);
        QFETCH(int, maxChannels);
        ProjectFixture f; QVERIFY(f.init()); ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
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
        auto *clientCard = find(window->contentItem(), "card_network_104"); QVERIFY(clientCard);
        auto *serverCard = find(window->contentItem(), "card_network_server"); QVERIFY(serverCard);
        QTRY_COMPARE(clientCard->isVisible(), client); QTRY_COMPARE(serverCard->isVisible(), server);
        auto *communication = find(window->contentItem(), "lbl_workflow_communication"); QVERIFY(communication);
        const auto communicationText = communication->property("text").toString();
        if (client) QVERIFY(communicationText.contains(QString("104 已连接 0 / %1").arg(maxChannels)));
        else QVERIFY(!communicationText.contains("104 已连接"));
        if (client) {
            const bool masterMatch = mode == "master_station_point_match";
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
            QTRY_VERIFY(asduHelp->isVisible()); QTRY_COMPARE(shared->isVisible(), !masterMatch);
            QCOMPARE(timeout->property("label").toString(), QString("命令确认超时（ms）"));
            QTRY_COMPARE(timeout->isVisible(), !masterMatch);
            QTRY_COMPARE(timeoutHelp->isVisible(), !masterMatch);
            QCOMPARE(timeoutHelp->property("text").toString(), QString("仅用于遥控/遥调的命令确认，不影响连接或点值转发。"));
            QCOMPARE(asduHelp->property("text").toString(), masterMatch
                ? QString("公共地址（CA）应与主站对点模块发送的测试数据一致。")
                : QString("公共地址（CA）应与远动机配置一致。"));
            QCOMPARE(shared->property("text").toString(), QString("以下协议参数由全部 104 通道共用。"));
            auto *scope = find(window->contentItem(), "lbl_network_104_channel_scope"); QVERIFY(scope);
            QTRY_VERIFY(scope->isVisible());
            const auto scopeText = scope->property("text").toString();
            QCOMPARE(scopeText, masterMatch
                ? QString("仅连接 1 个主站对点模块，用于接收初始化和测试点位。")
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
                QCOMPARE(add->property("text").toString(), "添加" + remoteName);
                QVERIFY(add->isVisible()); QVERIFY(add->isEnabled());
                QVERIFY(QMetaObject::invokeMethod(add, "clicked")); QTRY_COMPARE(n->channelCount(), 2);
                QTRY_VERIFY(activeSection->isVisible()); QTRY_VERIFY(active->isVisible());
                QTRY_COMPARE(active->property("currentText").toString(), remoteName + " 1");
                auto *activeRole = find(window->contentItem(), "lbl_network_active_role"); QVERIFY(activeRole);
                QTRY_VERIFY(activeRole->isVisible());
                QCOMPARE(activeRole->property("text").toString(), QString("当前操作通道 · 接收监视与遥控/遥调"));
                auto *secondChannel = find(window->contentItem(), "chk_network_104_1"); QVERIFY(secondChannel);
                QCOMPARE(secondChannel->property("text").toString(), remoteName + " 2");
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
        QCOMPARE(n.serverConnectionStatus(), QString("启动失败"));
        QCOMPARE(n.serverConnectionPhase(), QString("failed"));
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
        auto second = first; second.associationId = 2; second.remoteIp = "203.0.113.30";
        QVERIFY(associationEvent("associationConnected", first));
        QCOMPARE(n.sessions().size(), 1);
        QCOMPARE(n.serverConnectionStatus(), QString("已连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("connected"));
        QVERIFY(associationEvent("associationConnected", second));
        QCOMPARE(n.sessions().size(), 2);
        QVERIFY(associationEvent("associationDisconnected", first));
        QCOMPARE(n.sessions().size(), 1);
        QCOMPARE(n.serverConnectionStatus(), QString("已连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("connected"));
        PowerComm::Error error;
        error.domain = PowerComm::ErrorDomain::Iec61850; error.code = PowerComm::ErrorCode::InvalidArgument;
        error.message = "测试注入的模型错误，不改变 MMS 连接状态。";
        QVERIFY(QMetaObject::invokeMethod(n.server(), "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QCOMPARE(n.serverMessage(), error.message);
        QCOMPARE(n.serverConnectionStatus(), QString("已连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("connected"));
        QVERIFY(associationEvent("associationDisconnected", second));
        QVERIFY(n.sessions().isEmpty());
        QCOMPARE(n.serverConnectionStatus(), QString("未连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QVERIFY(QMetaObject::invokeMethod(n.server(), "errorOccurred", Qt::DirectConnection, Q_ARG(PowerComm::Error, error)));
        QCOMPARE(n.serverConnectionStatus(), QString("未连接"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        QVERIFY(associationEvent("associationConnected", first));
        const auto channels = n.channels(); const auto fields = n.fields();
        n.removeChannel(0); QCOMPARE(n.channelCount(), 2); QCOMPARE(n.channels(), channels); QCOMPARE(n.fields(), fields);
        n.stopServer();
        QCOMPARE(n.serverConnectionStatus(), QString("停止中"));
        QCOMPARE(n.serverConnectionPhase(), QString("pending"));
        QTRY_VERIFY(!n.activeServer()); QTRY_VERIFY(n.sessions().isEmpty());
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
        imports.closeProject(); QVERIFY(!imports.hasProject());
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

        peer->abort(); QTRY_VERIFY(!n->active104());
        QCOMPARE(n->channels()[0].toMap().value("status").toString(), QString("未连接"));
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        n->setChannel(0, true, "999.0.0.1"); n->connect104();
        QVERIFY(!n->active104()); QVERIFY(!n->busy());
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        n->setChannel(0, true, "127.0.0.1"); n->connect104();
        QTRY_VERIFY(server.hasPendingConnections()); QTRY_VERIFY(!n->busy());
        auto *reconnectedPeer = server.nextPendingConnection(); QVERIFY(reconnectedPeer);
        QTRY_VERIFY(reconnectedPeer->bytesAvailable() >= 6);
        QCOMPARE(reconnectedPeer->read(6), QByteArray::fromHex("680407000000"));
        QCOMPARE(n->channels()[0].toMap().value("status").toString(), QString("连接中"));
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
        const int originalTheme = workflow.theme();
        const auto restoreTheme = qScopeGuard([&]{ workflow.setTheme(originalTheme); });
        workflow.setTheme(0);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); QTRY_VERIFY(!n->parametersFrozen());
        QVERIFY(n->serverSupported()); fillServer(n); n->setField("sync", false);
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine,
            [&](const QList<QQmlError> &items){ warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
                                    {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *start = find(window->contentItem(), "btn_network_start_server"); QVERIFY(start);
        auto *feedback = find(window->contentItem(), "lbl_network_message_61850"); QVERIFY(feedback);
        auto *serverCard = find(window->contentItem(), "card_network_server"); QVERIFY(serverCard);
        auto *serverScroll = find(window->contentItem(), "scv_network_server"); QVERIFY(serverScroll);
        auto *serverFooter = find(window->contentItem(), "footer_network_server"); QVERIFY(serverFooter);
        auto *serverDivider = find(window->contentItem(), "sep_network_server_footer"); QVERIFY(serverDivider);
        auto *pageScroll = find(window->contentItem(), "scv_network_page"); QVERIFY(pageScroll);
        auto *pageFlick = qobject_cast<QQuickItem *>(pageScroll->property("contentItem").value<QObject *>()); QVERIFY(pageFlick);
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog);
        QSignalSpy clicks(start, SIGNAL(clicked())); QVERIFY(clicks.isValid());
        int savingTransitions = 0;
        bool savingControlsValid = true;
        bool savingFeedbackValid = true;
        // A fast save can finish while Qt dispatches the mouse click.
        connect(n, &NetworkPageState::changed, &engine, [&] {
            if (!n->busy() || n->serverMessage() != QString("正在保存 61850 配置…")) return;
            ++savingTransitions;
            savingControlsValid = savingControlsValid && !start->isEnabled()
                && start->property("text").toString() == QString("处理中…");
            savingFeedbackValid = savingFeedbackValid && feedback->isVisible()
                && feedback->property("text").toString() == n->serverMessage();
        });
        const auto clickStart = [&] {
            if (!showNetworkCard(pageFlick, serverCard)) return false;
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                start->mapToScene(QPointF(start->width() / 2, start->height() / 2)).toPoint());
            return true;
        };
        const auto feedbackFits = [&] {
            if (!showNetworkCard(pageFlick, serverCard)) return false;
            const QRectF bounds(feedback->mapToScene(QPointF()), QSizeF(feedback->width(), feedback->height()));
            const QRectF cardBounds(serverCard->mapToScene(QPointF()), QSizeF(serverCard->width(), serverCard->height()));
            const QRectF footerBounds(serverFooter->mapToScene(QPointF()), QSizeF(serverFooter->width(), serverFooter->height()));
            return feedback->isVisible() && feedback->width() > 0 && feedback->height() > 0
                && bounds.left() >= 0 && bounds.top() >= 0
                && bounds.right() <= window->width() && bounds.bottom() <= window->height()
                && feedback->property("contentWidth").toReal() <= feedback->width() + 1
                && feedback->property("contentHeight").toReal() <= feedback->height() + 1
                && cardBounds.contains(bounds)
                && cardBounds.contains(footerBounds)
                && bounds.top() >= serverScroll->mapToScene(QPointF(0, serverScroll->height())).y()
                && bounds.bottom() <= serverDivider->mapToScene(QPointF()).y()
                && footerBounds.top() >= serverDivider->mapToScene(QPointF(0, serverDivider->height())).y();
        };
        const auto captureDir = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE_DIR");
        if (!captureDir.isEmpty()) QVERIFY(QDir().mkpath(captureDir));
        const auto capture = [&](const QString &stage) {
            if (!captureDir.isEmpty()) QTest::qWait(50);
            return captureDir.isEmpty() || window->grabWindow().save(
                QDir(captureDir).filePath(mode + "." + stage + ".png"));
        };

        for (const auto &size : {QSize(1800, 1000), QSize(820, 600)}) {
            window->resize(size); QTest::qWait(50);
            n->setField("netcard", ""); QTRY_VERIFY(start->isEnabled());
            const int beforeClick = clicks.size(); QVERIFY(clickStart());
            QCOMPARE(clicks.size(), beforeClick + 1);
            QVERIFY2(n->serverMessage() == QString("请先在左侧配置 A 网 IED 承载网卡，交换机接入共用该网卡"),
                     qPrintable(n->serverMessage()));
            QCOMPARE(feedback->property("text").toString(), n->serverMessage());
            QTRY_VERIFY(feedbackFits());
            QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer());
            QVERIFY(capture(size.width() > 1000 ? "missing-card.wide" : "missing-card.narrow"));
            n->setField("netcard", "eth0");
            n->setField("ip", "192.0.2.10"); n->setField("mask", "255.255.255.0");
            n->toggleAllIeds();
            QCOMPARE(n->fields().value("selectedCount").toInt(), 0);
            QVERIFY(clickStart()); QVERIFY(n->serverMessage().contains("请至少选择一个 IED"));
            QCOMPARE(feedback->property("text").toString(), n->serverMessage()); QTRY_VERIFY(feedbackFits());
            QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer());
            n->toggleAllIeds();
        }

        window->resize(1800, 1000); QTest::qWait(50);
        QVERIFY(showNetworkCard(pageFlick, serverCard));
        auto *details = find(window->contentItem(), "btn_network_ieds"); QVERIFY(details);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            details->mapToScene(QPointF(details->width() / 2, details->height() / 2)).toPoint());
        QTRY_VERIFY(details->property("expanded").toBool());
        std::function<QQuickItem *(QQuickItem *)> addressInput = [&](QQuickItem *item) -> QQuickItem * {
            if (item->property("field").toString() == "ip") {
                for (auto *child : item->childItems())
                    if (child->metaObject()->indexOfSignal("editingFinished()") >= 0) return child;
            }
            for (auto *child : item->childItems()) if (auto *found = addressInput(child)) return found;
            return nullptr;
        };
        auto *ip = addressInput(serverCard); QVERIFY(ip); QVERIFY(ip->isVisible());
        QSignalSpy edited(ip, SIGNAL(editingFinished())); QVERIFY(edited.isValid());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            ip->mapToScene(QPointF(ip->width() / 2, ip->height() / 2)).toPoint());
        QTRY_VERIFY(ip->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const auto character : QString("192.0.2.999")) QTest::keyClick(window, character.toLatin1());
        QCOMPARE(ip->property("text").toString(), QString("192.0.2.999"));
        QCOMPARE(n->fields().value("ip").toString(), QString("192.0.2.999"));
        const int beforeInvalidClick = clicks.size(); QVERIFY(clickStart());
        QTRY_VERIFY(!edited.isEmpty()); QCOMPARE(clicks.size(), beforeInvalidClick + 1);
        QCOMPARE(n->fields().value("ip").toString(), QString("192.0.2.999"));
        QVERIFY(n->serverMessage().contains("本机 IPv4 地址"));
        QCOMPARE(feedback->property("text").toString(), n->serverMessage()); QTRY_VERIFY(feedbackFits());
        QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer());
        QVERIFY(capture("invalid-ip"));
        n->setField("ip", "192.0.2.10");
        QVERIFY(details->setProperty("expanded", false));

        const int beforeSave = savingTransitions; QVERIFY(clickStart());
        QVERIFY(savingTransitions > beforeSave); QVERIFY(savingControlsValid); QVERIFY(savingFeedbackValid);
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->serverMessage()));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(n->serverMessage().contains("配置已保存")); QTRY_VERIFY(feedbackFits());
        QVERIFY(!start->isEnabled()); QVERIFY(!n->activeServer()); QVERIFY(capture("preview.wide"));
        window->resize(820, 600); QTest::qWait(50); QTRY_VERIFY(feedbackFits());
        QVERIFY(capture("preview.narrow"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(n->preview().isEmpty()); QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(n->serverMessage().contains("已取消网络应用")); QVERIFY(!n->activeServer());
        QTRY_VERIFY(start->isEnabled()); QTRY_VERIFY(feedbackFits());
        const auto saved = f.rows("SELECT * FROM protocol_61850_config"); QVERIFY(!saved.isEmpty());

        const auto injectedError = QString("injected_61850_save_failure：测试保存失败，请检查工程目录写入权限和数据库状态，确认后重试。").repeated(4);
        QVERIFY(query.exec(QString("CREATE TRIGGER reject_server_feedback BEFORE UPDATE ON protocol_61850_config "
                           "BEGIN SELECT RAISE(ABORT,'%1'); END").arg(injectedError)));
        n->setField("ip", "192.0.2.12");
        const int beforeFailureSave = savingTransitions; QVERIFY(clickStart());
        QVERIFY(savingTransitions > beforeFailureSave); QVERIFY(savingControlsValid); QVERIFY(savingFeedbackValid);
        QTRY_VERIFY(!n->busy()); QVERIFY(n->serverMessage().contains("injected_61850_save_failure"));
        QCOMPARE(feedback->property("text").toString(), n->serverMessage()); QTRY_VERIFY(feedbackFits());
        QVERIFY(feedback->property("lineCount").toInt() > 1);
        QVERIFY(n->preview().isEmpty()); QVERIFY(!dialog->property("visible").toBool());
        QVERIFY(!n->activeServer()); QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), saved);
        QVERIFY(capture("save-failure.narrow")); QVERIFY(query.exec("DROP TRIGGER reject_server_feedback"));

        imports.prepareImport(1, QUrl::fromLocalFile(f.scd())); QVERIFY(n->parametersFrozen());
        QTRY_VERIFY(!start->isEnabled());
        const auto previousMessage = n->serverMessage(); n->startServer();
        QVERIFY(!n->serverMessage().isEmpty()); QVERIFY(n->serverMessage() != previousMessage);
        QCOMPARE(n->serverMessage(), QString("当前工程有导入或对点任务正在进行，暂不能保存或启动通道。"));
        QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer());
        QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), saved);
        QTRY_VERIFY(imports.awaitingConfirmation()); imports.cancelImport();
        QTRY_VERIFY(!n->parametersFrozen()); workflow.setCurrentPage(2); QTRY_VERIFY(start->isEnabled());
        for (const auto &warning : warnings) qWarning() << warning;
        QCOMPARE(warnings.size(), 0);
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
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        QTcpServer peerServer;
        ImportPageState imports; WorkflowState workflow;
        const int originalTheme = workflow.theme();
        const auto restoreTheme = qScopeGuard([&]{ workflow.setTheme(originalTheme); });
        workflow.setTheme(0);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); QTRY_VERIFY(!n->parametersFrozen());
        QCOMPARE(n->channel104Supported(), client); QCOMPARE(n->serverSupported(), server);
        QVERIFY(n->clientMessage().isEmpty()); QVERIFY(n->serverMessage().isEmpty());
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine,
            [&](const QList<QQmlError> &items){ warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
                                    {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        window->resize(1800, 1000); QTest::qWait(50);
        auto *clientCard = find(window->contentItem(), "card_network_104"); QVERIFY(clientCard);
        auto *serverCard = find(window->contentItem(), "card_network_server"); QVERIFY(serverCard);
        auto *clientScroll = find(window->contentItem(), "scv_network_client"); QVERIFY(clientScroll);
        auto *serverScroll = find(window->contentItem(), "scv_network_server"); QVERIFY(serverScroll);
        auto *clientFooter = find(window->contentItem(), "footer_network_client"); QVERIFY(clientFooter);
        auto *serverFooter = find(window->contentItem(), "footer_network_server"); QVERIFY(serverFooter);
        auto *clientDivider = find(window->contentItem(), "sep_network_client_footer"); QVERIFY(clientDivider);
        auto *serverDivider = find(window->contentItem(), "sep_network_server_footer"); QVERIFY(serverDivider);
        auto *pageScroll = find(window->contentItem(), "scv_network_page"); QVERIFY(pageScroll);
        auto *pageFlick = qobject_cast<QQuickItem *>(pageScroll->property("contentItem").value<QObject *>()); QVERIFY(pageFlick);
        auto *clientFeedback = find(window->contentItem(), "lbl_network_message_104"); QVERIFY(clientFeedback);
        auto *serverFeedback = find(window->contentItem(), "lbl_network_message_61850"); QVERIFY(serverFeedback);
        QVERIFY(!find(window->contentItem(), "lbl_network_message"));
        QCOMPARE(clientCard->isVisible(), client); QCOMPARE(serverCard->isVisible(), server);
        QVERIFY(!clientFeedback->isVisible()); QVERIFY(!serverFeedback->isVisible());
        const qreal emptyClientFormTop = clientScroll->mapToScene(QPointF()).y();
        const qreal emptyServerFormTop = serverScroll->mapToScene(QPointF()).y();
        const qreal emptyClientFormHeight = clientScroll->height(), emptyServerFormHeight = serverScroll->height();
        const auto feedbackFits = [&](QQuickItem *feedback, QQuickItem *card, QQuickItem *scroll) {
            if (!showNetworkCard(pageFlick, card)) return false;
            const QRectF bounds(feedback->mapToScene(QPointF()), QSizeF(feedback->width(), feedback->height()));
            const QRectF cardBounds(card->mapToScene(QPointF()), QSizeF(card->width(), card->height()));
            auto *footer = card == clientCard ? clientFooter : serverFooter;
            auto *divider = card == clientCard ? clientDivider : serverDivider;
            const QRectF footerBounds(footer->mapToScene(QPointF()), QSizeF(footer->width(), footer->height()));
            return feedback->isVisible() && feedback->width() > 0 && feedback->height() > 0
                && bounds.left() >= 0 && bounds.top() >= 0
                && bounds.right() <= window->width() && bounds.bottom() <= window->height()
                && feedback->property("contentWidth").toReal() <= feedback->width() + 1
                && feedback->property("contentHeight").toReal() <= feedback->height() + 1
                && cardBounds.contains(bounds) && cardBounds.contains(footerBounds)
                && bounds.top() >= scroll->mapToScene(QPointF(0, scroll->height())).y()
                && bounds.bottom() <= divider->mapToScene(QPointF()).y()
                && footerBounds.top() >= divider->mapToScene(QPointF(0, divider->height())).y();
        };

        QString clientError;
        if (client) {
            n->setChannel(0, true, "999.0.2.1"); n->connect104();
            clientError = n->clientMessage(); QVERIFY(clientError.contains("IPv4 地址"));
            QCOMPARE(n->message(), clientError); QVERIFY(n->serverMessage().isEmpty());
            QCOMPARE(clientFeedback->property("text").toString(), clientError);
            QTRY_VERIFY(feedbackFits(clientFeedback, clientCard, clientScroll));
            QCOMPARE(clientScroll->mapToScene(QPointF()).y(), emptyClientFormTop); QVERIFY(clientScroll->height() < emptyClientFormHeight);
            QVERIFY(!serverFeedback->isVisible());
            QVERIFY(!n->busy()); QVERIFY(!n->active104());
        }
        if (server) {
            fillServer(n); n->setField("sync", false); n->toggleAllIeds();
            QCOMPARE(n->fields().value("selectedCount").toInt(), 0); n->startServer();
            QCOMPARE(n->serverMessage(), QString("请至少选择一个 IED。"));
            QCOMPARE(n->message(), n->serverMessage()); QCOMPARE(n->clientMessage(), clientError);
            QCOMPARE(serverFeedback->property("text").toString(), n->serverMessage());
            QTRY_VERIFY(feedbackFits(serverFeedback, serverCard, serverScroll));
            QCOMPARE(serverScroll->mapToScene(QPointF()).y(), emptyServerFormTop); QVERIFY(serverScroll->height() < emptyServerFormHeight);
            QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer());
            if (client) QCOMPARE(clientFeedback->property("text").toString(), clientError);
            else QVERIFY(!clientFeedback->isVisible());
        }
        if (client) {
            const QString retainedServerMessage = n->serverMessage();
            QVERIFY(peerServer.listen(QHostAddress::LocalHost, 0));
            n->setField("port104", peerServer.serverPort()); n->setChannel(0, true, "127.0.0.1");
            n->connect104(); QTRY_VERIFY(!n->busy()); QTRY_VERIFY(peerServer.hasPendingConnections());
            auto *peer = peerServer.nextPendingConnection(); QVERIFY(peer);
            QTRY_VERIFY(peer->bytesAvailable() >= 6);
            QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
            QTRY_VERIFY(n->currentClient() && n->currentClient()->isConnected());
            QVERIFY(n->clientMessage().contains("配置已保存"));
            QCOMPARE(n->serverMessage(), retainedServerMessage);
            if (server) QCOMPARE(serverFeedback->property("text").toString(), retainedServerMessage);
            PowerComm::Error error;
            error.domain = PowerComm::ErrorDomain::Iec104; error.code = PowerComm::ErrorCode::Timeout;
            error.message = QString("测试注入的 104 异步错误，61850 配置提示应保持不变。").repeated(8);
            QVERIFY(QMetaObject::invokeMethod(n->currentClient(), "errorOccurred", Qt::QueuedConnection,
                Q_ARG(PowerComm::Error, error)));
            QTRY_COMPARE(n->clientMessage(), QString("104 通道 1：") + error.message);
            QCOMPARE(n->message(), n->clientMessage()); QCOMPARE(n->serverMessage(), retainedServerMessage);
            QCOMPARE(clientFeedback->property("text").toString(), n->clientMessage());
            if (server) QCOMPARE(serverFeedback->property("text").toString(), retainedServerMessage);
            else QVERIFY(!serverFeedback->isVisible());
        }

        const auto captureDir = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE_DIR");
        if (!captureDir.isEmpty()) QVERIFY(QDir().mkpath(captureDir));
        const auto capture = [&](const QString &suffix) {
            if (!captureDir.isEmpty()) QTest::qWait(50);
            return captureDir.isEmpty() || window->grabWindow().save(QDir(captureDir).filePath(mode + suffix));
        };
        for (const auto &size : {QSize(1800, 1000), QSize(820, 600)}) {
            window->resize(size); QTest::qWait(50);
            if (client) {
                QTRY_VERIFY(feedbackFits(clientFeedback, clientCard, clientScroll));
                QVERIFY(clientFeedback->property("lineCount").toInt() > 1);
                if (size.width() < 1000) QVERIFY(capture(".messages.104.narrow.png"));
            } else QVERIFY(!clientFeedback->isVisible());
            if (server) {
                QTRY_VERIFY(feedbackFits(serverFeedback, serverCard, serverScroll));
                if (size.width() < 1000) QVERIFY(capture(".messages.61850.narrow.png"));
            } else QVERIFY(!serverFeedback->isVisible());
            if (size.width() > 1000) QVERIFY(capture(".messages.wide.png"));
        }
        n->finishStopServices(); QTRY_VERIFY(!n->active104());
        imports.closeProject(); QVERIFY(!imports.hasProject());
        QVERIFY(n->clientMessage().isEmpty()); QVERIFY(n->serverMessage().isEmpty()); QVERIFY(n->message().isEmpty());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        workflow.setCurrentPage(2); window->resize(1800, 1000); QTest::qWait(50);
        QVERIFY(n->clientMessage().isEmpty()); QVERIFY(n->serverMessage().isEmpty());
        QVERIFY(!clientFeedback->isVisible()); QVERIFY(!serverFeedback->isVisible());
        if (client) {
            QVERIFY(showNetworkCard(pageFlick, clientCard));
            QCOMPARE(clientScroll->mapToScene(QPointF()).y(), emptyClientFormTop);
            QCOMPARE(clientScroll->height(), emptyClientFormHeight);
        }
        if (server) {
            QVERIFY(showNetworkCard(pageFlick, serverCard));
            QCOMPARE(serverScroll->mapToScene(QPointF()).y(), emptyServerFormTop);
            QCOMPARE(serverScroll->height(), emptyServerFormHeight);
        }

        imports.closeProject(); QVERIFY(!imports.hasProject());
        const auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        auto corruptServer = snapshot.server; corruptServer.receiverNetworkJson = "invalid receiver configuration";
        ChannelConfigStore configs; configs.setDatabase(f.db);
        QString saveError; QVERIFY2(configs.saveProtocol61850Config(1, corruptServer, &saveError), qPrintable(saveError));
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy() && !n->busy());
        QVERIFY(!n->ready()); QVERIFY(n->message().contains("接收方配置损坏"));
        workflow.setCurrentPage(2); QTest::qWait(50);
        if (client) {
            QCOMPARE(n->clientMessage(), n->message());
            QCOMPARE(clientFeedback->property("text").toString(), n->clientMessage());
            QTRY_VERIFY(feedbackFits(clientFeedback, clientCard, clientScroll));
        } else { QVERIFY(n->clientMessage().isEmpty()); QVERIFY(!clientFeedback->isVisible()); }
        if (server) {
            QCOMPARE(n->serverMessage(), n->message());
            QCOMPARE(serverFeedback->property("text").toString(), n->serverMessage());
            QTRY_VERIFY(feedbackFits(serverFeedback, serverCard, serverScroll));
        } else { QVERIFY(n->serverMessage().isEmpty()); QVERIFY(!serverFeedback->isVisible()); }
        QVERIFY(capture(".messages.load-failure.png"));
        imports.closeProject(); QVERIFY(!imports.hasProject());
        QVERIFY(n->clientMessage().isEmpty()); QVERIFY(n->serverMessage().isEmpty()); QVERIFY(n->message().isEmpty());
        for (const auto &warning : warnings) qWarning() << warning;
        QCOMPARE(warnings.size(), 0);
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
        QTRY_VERIFY(!n->parametersFrozen()); n->setChannel(0, true, "999.0.2.1"); n->connect104();
        n->toggleAllIeds(); n->startServer(); n->toggleAllIeds();
        QVERIFY(n->clientMessage().contains("IPv4 地址")); QVERIFY(n->serverMessage().contains("请至少选择一个 IED"));
        auto *clientFeedback = find(window->contentItem(), "lbl_network_message_104"); QVERIFY(clientFeedback);
        auto *serverFeedback = find(window->contentItem(), "lbl_network_message_61850"); QVERIFY(serverFeedback);
        QTRY_VERIFY(clientFeedback->isVisible() && serverFeedback->isVisible());
        QTRY_VERIFY(clientFeedback->width() > 0 && clientFeedback->height() > 0
                    && clientFeedback->mapToScene(QPointF()).y()
                       >= clientScroll->mapToScene(QPointF(0, clientScroll->height())).y());
        QTRY_VERIFY(serverFeedback->width() > 0 && serverFeedback->height() > 0
                    && serverFeedback->mapToScene(QPointF()).y()
                       >= serverScroll->mapToScene(QPointF(0, serverScroll->height())).y());
        QTRY_VERIFY(clientFlick->property("contentHeight").toReal() > clientFlick->height());
        QTRY_VERIFY(serverFlick->property("contentHeight").toReal() > serverFlick->height());
        const auto clientPosition = clientFooter->mapToScene(QPointF());
        const auto serverPosition = serverFooter->mapToScene(QPointF());
        const auto clientFeedbackPosition = clientFeedback->mapToScene(QPointF()), serverFeedbackPosition = serverFeedback->mapToScene(QPointF());
        QVERIFY(clientFlick->setProperty("contentY", 80));
        QVERIFY(serverFlick->setProperty("contentY", 100));
        QCoreApplication::processEvents();
        QCOMPARE(clientFooter->mapToScene(QPointF()), clientPosition);
        QCOMPARE(serverFooter->mapToScene(QPointF()), serverPosition);
        QCOMPARE(clientFeedback->mapToScene(QPointF()), clientFeedbackPosition);
        QCOMPARE(serverFeedback->mapToScene(QPointF()), serverFeedbackPosition);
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
        auto *cancel = find(window->contentItem(), "btn_network_preview_cancel"); QVERIFY(cancel);
        auto *confirm = find(window->contentItem(), "btn_network_preview_confirm"); QVERIFY(confirm);
        auto *details = find(window->contentItem(), "txb_network_preview"); QVERIFY(details);
        QVERIFY(details->property("text").toString().contains("为什么需要这些网络配置"));
        QCOMPARE(confirm->property("text").toString(), QString("确认应用"));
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
        QCOMPARE(n->channelCount(), 1);
        QVERIFY(!activeSection->isVisible()); QVERIFY(!active->isVisible());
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
