#include <QStandardPaths>
#include "platform/network/common/networkinterfacequery.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include <QSet>
#include "test/projectdata/qmlimportfixture.h"
#include "test/ui/networktestfixture.h"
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
        setDeviceReceiver(n, 0, "ip", "192.0.2.21");
        if (n->receivers().size() > 1) setDeviceReceiver(n, 1, "ip", "203.0.113.30");
    }
    static QQuickItem *find(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name) return root;
        for (auto *child : root->childItems()) if (auto *item = find(child, name)) return item;
        return nullptr;
    }
    static QQuickItem *findVisible(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name && root->isVisible()) return root;
        for (auto *child : root->childItems()) if (auto *item = findVisible(child, name)) return item;
        return nullptr;
    }
    static QQuickItem *findAddressLengthSelector(QQuickItem *root)
    {
        const auto text = root->property("currentText").toString();
        if (root->isVisible() && root->property("count").toInt() == 2
            && (text == "1 字节" || text == "2 字节")) return root;
        for (auto *child : root->childItems()) if (auto *item = findAddressLengthSelector(child)) return item;
        return nullptr;
    }
    static QString deviceForIndex(NetworkPageState *network, const char *indexKey, int index)
    {
        for (const auto &entry : network->devices()) {
            const auto row = entry.toMap();
            if (row.value(indexKey).toInt() == index) return row.value("id").toString();
        }
        return {};
    }
    static bool setDeviceChannel(NetworkPageState *network, int index, bool enabled, const QString &ip)
    {
        const auto id = deviceForIndex(network, "channelIndex", index);
        if (id.isEmpty()) return false;
        network->setDeviceField(id, "ip104", ip);
        network->setDeviceField(id, "enabled", enabled);
        return true;
    }
    static bool setDeviceReceiver(NetworkPageState *network, int index, const QString &field, const QString &value)
    {
        const auto id = deviceForIndex(network, "receiverIndex", index);
        if (id.isEmpty()) return false;
        network->setDeviceField(id, field, field == "enabled" ? QVariant(value == "true") : QVariant(value));
        return true;
    }
    static QString savedDeviceConfig(const QString &mode)
    {
        QJsonArray devices;
        if (mode == "master_station_point_match")
            devices.append(QJsonObject{{"id", "master"}, {"role", "master"}, {"enabled", true}});
        devices.append(QJsonObject{{"id", "remote"}, {"role", "remote"}, {"enabled", true}});
        if (mode == "station_remote_check" || mode == "sequence_forwarding")
            devices.append(QJsonObject{{"id", "backend"}, {"role", "backend"}, {"enabled", true}});
        const QJsonObject config{{"version", 1}, {"devices", devices},
            {"currentDeviceId", mode == "master_station_point_match" ? "master" : "remote"}, {"sntpSide", "other"}};
        return QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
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
    void switchReturnRouteSelection()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->busy());
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *control = find(window->contentItem(), "chk_network_route_gateway_a"); QVERIFY(control && control->isVisible());
        QVERIFY(control->setProperty("checked", true));
        QVERIFY(QMetaObject::invokeMethod(control, "clicked"));
        QVERIFY(n->fields().value("routeViaGatewayA").toBool());
        n->setField("routeViaGatewayA", false);
        QTRY_VERIFY(!control->property("checked").toBool());
        n->setField("directLink", true);
        QTRY_VERIFY(!control->isVisible());
        QVERIFY(warnings.isEmpty());
    }
    void devicePageModes_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<QStringList>("roles");
        QTest::newRow("station") << QString("station_remote_check") << (QStringList{"remote", "backend"});
        QTest::newRow("simulation") << QString("master_station_simulation") << (QStringList{"remote"});
        QTest::newRow("master") << QString("master_station_point_match") << (QStringList{"master", "remote"});
        QTest::newRow("sequence") << QString("sequence_forwarding") << (QStringList{"remote", "backend"});
    }
    void devicePageModes()
    {
        QFETCH(QString, mode); QFETCH(QStringList, roles);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->busy());
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        QTRY_COMPARE(n->devices().size(), roles.size());
        for (int i = 0; i < roles.size(); ++i) {
            QCOMPARE(n->devices().at(i).toMap().value("role").toString(), roles.at(i));
            auto *enabled = find(window->contentItem(), QString("chk_network_device_enabled_%1").arg(i)); QVERIFY(enabled);
            auto *remove = find(window->contentItem(), QString("btn_network_remove_device_%1").arg(i)); QVERIFY(remove);
            const bool required = mode != "sequence_forwarding";
            QCOMPARE(enabled->isVisible(), !required); QCOMPARE(remove->isVisible(), !required);
        }
        auto *settingsButton = find(window->contentItem(), "btn_network_settings"); QVERIFY(settingsButton);
        QVERIFY(QMetaObject::invokeMethod(settingsButton, "clicked"));
        auto *dialog = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        auto *cancel = window->findChild<QObject *>("btn_network_settings_cancel"); QVERIFY(cancel);
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked")); QTRY_VERIFY(!dialog->property("visible").toBool());
        if (mode != "master_station_point_match") {
            auto *add = find(window->contentItem(), "btn_network_add_remote"); QVERIFY(add && add->isVisible());
            QVERIFY(QMetaObject::invokeMethod(add, "clicked"));
            QTRY_COMPARE(n->devices().size(), roles.size() + 1);
            auto *remove = find(window->contentItem(), QString("btn_network_remove_device_%1").arg(roles.size()));
            QVERIFY(remove); QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
            QTRY_COMPARE(n->devices().size(), roles.size());
        }
        QVERIFY(warnings.isEmpty());
    }
    void disabledFirstDeviceCanBeEnabled_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("role");
        QTest::newRow("station-remote") << QString("station_remote_check") << QString("remote");
        QTest::newRow("station-backend") << QString("station_remote_check") << QString("backend");
        QTest::newRow("simulation-remote") << QString("master_station_simulation") << QString("remote");
    }
    void disabledFirstDeviceCanBeEnabled()
    {
        QFETCH(QString, mode); QFETCH(QString, role);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->busy());
        int index = -1;
        for (int i = 0; i < n->devices().size(); ++i)
            if (n->devices().at(i).toMap().value("role") == role) { index = i; break; }
        QVERIFY(index >= 0);
        const auto id = n->devices().at(index).toMap().value("id").toString();
        n->addDevice(role);
        n->setDeviceField(id, "enabled", false);
        QVERIFY(!n->devices().at(index).toMap().value("enabled").toBool());
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        QQuickItem *enabled = nullptr;
        QTRY_VERIFY((enabled = find(window->contentItem(), QString("chk_network_device_enabled_%1").arg(index)))
                    && enabled->isVisible() && enabled->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(enabled, "click"));
        QTRY_VERIFY(n->devices().at(index).toMap().value("enabled").toBool());
    }
    void sequenceControlsRemainAvailableWithOnlyBackend()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->busy());
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        QQuickItem *enabled = nullptr;
        QTRY_VERIFY((enabled = find(window->contentItem(), "chk_network_device_enabled_0"))
                    && enabled->isVisible() && enabled->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(enabled, "click"));
        QTRY_VERIFY(!n->devices().at(0).toMap().value("enabled").toBool());
        QQuickItem *dual = nullptr;
        QTRY_VERIFY((dual = find(window->contentItem(), "btn_network_dual_new"))
                    && dual->isVisible() && dual->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(dual, "click")); QTRY_VERIFY(n->fields().value("dual").toBool());
        QQuickItem *single = nullptr;
        QTRY_VERIFY((single = find(window->contentItem(), "btn_network_single_new"))
                    && single->isVisible() && single->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(single, "click")); QTRY_VERIFY(!n->fields().value("dual").toBool());
        QQuickItem *sync = nullptr;
        QTRY_VERIFY((sync = findVisible(window->contentItem(), "chk_network_sntp_new")) && sync->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(sync, "click")); QTRY_VERIFY(n->fields().value("sync").toBool());
        QTRY_VERIFY(findVisible(window->contentItem(), "le_network_device_sntp_ip"));
        sync = findVisible(window->contentItem(), "chk_network_sntp_new"); QVERIFY(sync);
        QVERIFY(QMetaObject::invokeMethod(sync, "click")); QTRY_VERIFY(!n->fields().value("sync").toBool());
    }
    void sequenceCanSelectTimeSyncRemote()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->busy());
        n->addDevice("remote"); QCOMPARE(n->devices().size(), 3);
        const auto id = n->devices().at(2).toMap().value("id").toString();
        n->setDeviceField(id, "ip", "192.0.2.22");
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        QQuickItem *current = nullptr;
        QTRY_VERIFY((current = find(window->contentItem(), "chk_network_device_current_2"))
                    && current->isVisible() && current->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(current, "click"));
        QTRY_VERIFY(n->devices().at(2).toMap().value("current").toBool());
        n->setField("sntpSide", "downlink");
        QQuickItem *sync = nullptr;
        QTRY_VERIFY((sync = findVisible(window->contentItem(), "chk_network_sntp_new")) && sync->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(sync, "click")); QTRY_VERIFY(n->fields().value("sync").toBool());
        QQuickItem *address = nullptr;
        QTRY_VERIFY((address = findVisible(window->contentItem(), "le_network_device_sntp_ip")));
        QTRY_COMPARE(address->property("text").toString(), QString("192.0.2.22"));
        n->setDeviceField(id, "ipB", "198.51.100.22");
        n->setField("dual", true);
        n->setField("sntpSide", "downlinkB");
        auto *source = findVisible(window->contentItem(), "cmb_network_sntp_source");
        QVERIFY(source);
        QTRY_COMPARE(source->property("currentValue").toString(), QString("downlinkB"));
        QTRY_COMPARE(address->property("text").toString(), QString("198.51.100.22"));
        n->setField("dual", false);
        QTRY_COMPARE(source->property("currentValue").toString(), QString("downlink"));
        QTRY_COMPARE(address->property("text").toString(), QString("192.0.2.22"));
        fillServer(n);
        n->startServer();
        QTRY_VERIFY(!n->busy());
        QVERIFY2(n->preview().contains("192.0.2.22"), qPrintable(n->message()));
        QVERIFY(n->preview().contains("SNTP：使用 eth0 向 192.0.2.22"));
        n->confirmNetwork(false);
    }

    void savedSingleNetworkWithSntpOnB()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        const QString mode = QStringLiteral("sequence_forwarding");
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));
        auto saved = ChannelConfigRepository::read(fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        auto deviceConfig = QJsonDocument::fromJson(savedDeviceConfig(mode).toUtf8()).object();
        deviceConfig.insert("sntpSide", "downlinkB");
        saved.client.deviceConfigJson = QString::fromUtf8(QJsonDocument(deviceConfig).toJson(QJsonDocument::Compact));
        saved.server.dualNetworkEnabled = false;
        saved.server.localMask = QStringLiteral("255.255.255.0");
        QVERIFY(ChannelConfigRepository::saveUnified(fixture.directory.path(), saved.client, saved.server, true).isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready() && !n->parametersFrozen() && !n->busy());
        QCOMPARE(n->fields().value("sntpSide").toString(), QString("downlink"));
        QSignalSpy persisted(n, &NetworkPageState::configurationSaved);
        QVERIFY(n->applyConfigurationDraft(n->configurationDraft()));
        QTRY_COMPARE(persisted.size(), 1);
        const auto updated = ChannelConfigRepository::readUnified(fixture.directory.path());
        QVERIFY(updated.error.isEmpty());
        QCOMPARE(QJsonDocument::fromJson(updated.client.deviceConfigJson.toUtf8()).object()
                     .value("sntpSide").toString(), QString("downlink"));
    }
    void devicePageSettingsDraft()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->busy());
        QQmlApplicationEngine engine; engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *open = find(window->contentItem(), "btn_network_settings"); QVERIFY(open);
        QVERIFY(QMetaObject::invokeMethod(open, "clicked"));
        auto *dialog = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        auto *dialogContent = dialog->property("contentItem").value<QQuickItem *>(); QVERIFY(dialogContent);
        auto *port = find(dialogContent, "le_network_settings_port104"); QVERIFY(port);
        const auto original = n->fields().value("port104").toInt();
        QVERIFY(port->setProperty("text", "2504")); QVERIFY(QMetaObject::invokeMethod(port, "textEdited"));
        auto *cancel = window->findChild<QObject *>("btn_network_settings_cancel"); QVERIFY(cancel);
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked"));
        QCOMPARE(n->fields().value("port104").toInt(), original);
        QVERIFY(QMetaObject::invokeMethod(open, "clicked")); QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(port->setProperty("text", "2504")); QVERIFY(QMetaObject::invokeMethod(port, "textEdited"));
        auto *save = window->findChild<QObject *>("btn_network_settings_save"); QVERIFY(save);
        QLockFile lock(QDir(fixture.directory.path()).filePath(".qmlimport.lock"));
        QVERIFY(lock.tryLock());
        QSignalSpy finished(n, &NetworkPageState::settingsSaveFinished);
        QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.at(0).at(0).toString().isEmpty());
        QVERIFY(dialog->property("visible").toBool());
        auto *result = window->findChild<QObject *>("dlg_network_settings_result"); QVERIFY(result);
        QTRY_VERIFY(result->property("visible").toBool());
        QCOMPARE(result->property("title").toString(), QString("通道设置保存失败"));
        QCOMPARE(result->property("message").toString(), finished.at(0).at(0).toString());
        QCOMPARE(port->property("text").toString(), QString("2504"));
        QCOMPARE(n->fields().value("port104").toInt(), original);
        lock.unlock();
        QVERIFY(QMetaObject::invokeMethod(result, "accept"));
        QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(finished.at(1).at(0).toString().isEmpty());
        QTRY_COMPARE(n->fields().value("port104").toInt(), 2504);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(result->property("visible").toBool());
        QCOMPARE(result->property("title").toString(), QString("通道设置已保存"));
    }
    void injectableNetworkState()
    {
        int calls = 0;
        NetworkPageState *created = nullptr;
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, [&](ImportPageState *parent) {
            ++calls;
            created = new NetworkPageState(parent, [] { return ManagedNetworkRecoverySnapshot{}; }, {},
                                           [] { return QVector<NetworkInterfaceInfo>{}; });
            return created;
        });
        QCOMPARE(calls, 1);
        QCOMPARE(imports.network(), static_cast<QObject *>(created));
        QCOMPARE(created->parent(), static_cast<QObject *>(&imports));
        ImportPageState fallback(nullptr, nullptr, nullptr, nullptr, nullptr,
                                 [](ImportPageState *) -> NetworkPageState * { return nullptr; });
        QVERIFY(qobject_cast<NetworkPageState *>(fallback.network()));
    }
    void timeSyncModeDefaults_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("savedSync"); QTest::addColumn<bool>("expectedSync");
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_point_match"),
                                 QString("sequence_forwarding"), QString("master_station_simulation")}) {
            QTest::newRow(qPrintable(mode + "-new")) << mode << -1 << false;
            QTest::newRow(qPrintable(mode + "-legacy-enabled")) << mode << -2 << false;
            QTest::newRow(qPrintable(mode + "-saved-disabled")) << mode << 0 << false;
            QTest::newRow(qPrintable(mode + "-saved-enabled")) << mode << 1 << true;
        }
    }
    void timeSyncModeDefaults()
    {
        QFETCH(QString, mode); QFETCH(int, savedSync); QFETCH(bool, expectedSync);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());
        if (savedSync != -1) {
            auto saved = ChannelConfigRepository::read(fixture.directory.path()); QVERIFY(saved.error.isEmpty());
            saved.server.timeSync = Iec61850TimeSyncConfigPolicy::modeName(savedSync != 0);
            saved.server.sntpServer = "192.0.2.100"; saved.server.sntpInterface = "eth0";
            if (savedSync == -2) {
                QVERIFY(ChannelConfigRepository::save(fixture.directory.path(), saved.client, saved.server, true).isEmpty());
            } else {
                saved.client.deviceConfigJson = savedDeviceConfig(mode);
                QVERIFY(ChannelConfigRepository::saveUnified(fixture.directory.path(), saved.client, saved.server,
                    mode != "master_station_simulation").isEmpty());
            }
        }
        const auto before = fixture.rows("SELECT * FROM protocol_61850_config");
        const auto before104 = fixture.rows("SELECT * FROM iec104_config");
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
        auto *enabled = findVisible(window->contentItem(), "chk_network_sntp_new"); QVERIFY(enabled);
        QCOMPARE(enabled->property("checked").toBool(), expectedSync);
        n->setField("sync", !expectedSync);
        QTRY_COMPARE(enabled->property("checked").toBool(), !expectedSync);
        n->setField("sync", expectedSync);
        QTRY_COMPARE(enabled->property("checked").toBool(), expectedSync);
        n->setField("sntpIp", "192.0.2.101");
        imports.refresh(); QTRY_VERIFY(!imports.busy() && n->ready());
        QCOMPARE(n->fields().value("sync").toBool(), expectedSync);
        QCOMPARE(n->fields().value("sntpIp").toString(), savedSync >= 0 ? QString("192.0.2.100") : QString());
        enabled = findVisible(window->contentItem(), "chk_network_sntp_new"); QVERIFY(enabled);
        QCOMPARE(enabled->property("checked").toBool(), expectedSync);
        QCOMPARE(fixture.rows("SELECT * FROM protocol_61850_config"), before);
        QCOMPARE(fixture.rows("SELECT * FROM iec104_config"), before104);
        QVERIFY(!n->activeServer()); QVERIFY(!n->active104()); QVERIFY(warnings.isEmpty());
    }
    void interfaceSelectionPolicy()
    {
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs("1\n", "down"), NetworkLinkState::Connected);
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs("0\n", "up"), NetworkLinkState::Disconnected);
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs({}, "up\n"), NetworkLinkState::Connected);
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs({}, "down\n"), NetworkLinkState::Disconnected);
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs({}, "lowerlayerdown"), NetworkLinkState::Disconnected);
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs({}, "notpresent"), NetworkLinkState::Disconnected);
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs({}, {}), NetworkLinkState::Unknown);
        QCOMPARE(NetworkInterfaceQuery::linkStateFromSysfs("invalid", "unknown"), NetworkLinkState::Unknown);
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
            QVERIFY(row.value("title").toString().startsWith(name + QStringLiteral(" · ")));
            QVERIFY(!row.value("linkState").toString().isEmpty());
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
        QTest::addColumn<bool>("versioned");
        QTest::addColumn<QString>("expectedCard");
        QTest::addColumn<QString>("expectedIp");
        QTest::newRow("prefers-ipv4") << QStringList{"eth0", "eth1", "eth2"}
            << QStringList{"", "192.0.2.10", "198.51.100.10"} << QString() << false
            << QString() << QString();
        QTest::newRow("first-configured") << QStringList{"eth0", "eth1"}
            << QStringList{"192.0.2.10", "198.51.100.10"} << QString() << false
            << QString() << QString();
        QTest::newRow("all-unconfigured") << QStringList{"eth0", "eth1"}
            << QStringList{"", ""} << QString() << false << QString() << QString();
        QTest::newRow("no-interfaces") << QStringList() << QStringList()
            << QString() << false << QString() << QString();
        QTest::newRow("filtered-interfaces") << QStringList{"docker0", " "}
            << QStringList{"192.0.2.10", "198.51.100.10"} << QString() << false << QString() << QString();
        QTest::newRow("ignores-virtual-ipv4") << QStringList{"docker0", "eth0", "eth1"}
            << QStringList{"192.0.2.10", "", "198.51.100.10"} << QString() << false
            << QString() << QString();
        QTest::newRow("legacy-card-ignored") << QStringList{"eth0", "eth1"}
            << QStringList{"", "192.0.2.10"} << QString("eth0") << false
            << QString() << QString();
        QTest::newRow("saved-unconfigured") << QStringList{"eth0", "eth1"}
            << QStringList{"", "192.0.2.10"} << QString("eth0") << true
            << QString("eth0") << QString("203.0.113.10");
        QTest::newRow("saved-missing") << QStringList{"eth0", "eth1"}
            << QStringList{"", "192.0.2.10"} << QString("eth9") << true
            << QString("eth9") << QString("203.0.113.10");
    }
    void defaultNetworkInterface()
    {
        QFETCH(QStringList, cards);
        QFETCH(QStringList, addresses);
        QFETCH(QString, savedCard);
        QFETCH(bool, versioned);
        QFETCH(QString, expectedCard);
        QFETCH(QString, expectedIp);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery project(f.db);
        QVERIFY(project.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        if (!savedCard.isEmpty()) {
            ChannelConfigStore store; store.setDatabase(f.db);
            auto config = store.loadProtocol61850Config(1);
            config.netcard = savedCard;
            config.localIp = "203.0.113.10";
            config.localMask = "255.255.0.0";
            QVERIFY(store.saveProtocol61850Config(1, config));
            if (versioned) {
                auto saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.error.isEmpty());
                saved.client.deviceConfigJson = savedDeviceConfig("station_remote_check");
                QVERIFY(ChannelConfigRepository::saveUnified(f.directory.path(), saved.client, saved.server, true).isEmpty());
            }
        }
        const auto beforeServer = f.rows("SELECT * FROM protocol_61850_config");
        const auto beforeClient = f.rows("SELECT * FROM iec104_config");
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
        const QString expectedMask = versioned ? QString("255.255.0.0") : QString("255.255.255.0");
        QCOMPARE(state.fields().value("mask").toString(), expectedMask);
        QCOMPARE(state.fields().value("netcardB").toString(), expectedCard);
        QVERIFY(state.fields().value("sntpCard").toString().isEmpty());

        // Refresh must preserve both the loaded selection and manually edited addresses.
        const auto loadedFields = state.fields();
        for (auto &info : interfaces) info.ip = "198.51.100.20";
        state.refreshInterfaces(); QCOMPARE(state.fields(), loadedFields);
        if (!state.interfaces().isEmpty()) {
            state.setField("netcard", state.interfaces().first().toMap().value("name"));
            QCOMPARE(state.fields().value("netcard").toString(), state.interfaces().first().toMap().value("name").toString());
            QCOMPARE(state.fields().value("ip").toString(), QString("198.51.100.20"));
            state.setField("ip", "203.0.113.20"); state.setField("mask", "255.255.0.0");
            const auto editedFields = state.fields();
            interfaces.clear(); state.refreshInterfaces();
            QCOMPARE(state.fields(), editedFields);
        }
        QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), beforeServer);
        QCOMPARE(f.rows("SELECT * FROM iec104_config"), beforeClient);
    }
#ifdef Q_OS_LINUX
    void directReceiverDefaultPersistsOnlyWhenSaved()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        ImportPageState imports; NetworkPageState state(&imports);
        const auto reopen = [&] {
            imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
            return QTest::qWaitFor([&] { return state.ready() && !imports.busy(); });
        };
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        const auto beforeClient = fixture.rows("SELECT * FROM iec104_config");
        const auto beforeServer = fixture.rows("SELECT * FROM protocol_61850_config");
        const auto original = state.devices(); QCOMPARE(original.size(), 2);
        state.setField("directLink", true);
        QCOMPARE(state.devices(), original); QCOMPARE(state.receivers().size(), 1);
        QCOMPARE(fixture.rows("SELECT * FROM iec104_config"), beforeClient);
        QCOMPARE(fixture.rows("SELECT * FROM protocol_61850_config"), beforeServer);
        QVERIFY(reopen()); QVERIFY(!state.fields().value("directLink").toBool());
        state.setField("directLink", true);
        const auto savedDevices = state.devices();
        QSignalSpy saved(&state, &NetworkPageState::configurationSaved);
        QVERIFY(state.applyConfigurationDraft(state.configurationDraft())); QTRY_COMPARE(saved.size(), 1);
        QTRY_VERIFY(!state.busy()); QVERIFY(reopen());
        QVERIFY(state.fields().value("directLink").toBool()); QCOMPARE(state.devices(), savedDevices);
        state.setField("directLink", false); state.setField("directLink", true);
        QCOMPARE(state.devices(), savedDevices);
    }

    void directReceiverDefaultDoesNotChangeExistingMultipleReceivers()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        ImportPageState imports; NetworkPageState state(&imports);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.addDevice("remote"); QCOMPARE(state.channelCount(), 2);
        const auto first = deviceForIndex(&state, "channelIndex", 0);
        const auto second = deviceForIndex(&state, "channelIndex", 1);
        QVERIFY(!first.isEmpty()); QVERIFY(!second.isEmpty()); QVERIFY(first != second);
        state.setDeviceField(first, "ip104", "192.0.2.1");
        state.setDeviceField(second, "ip104", "192.0.2.2");
        state.setDeviceField(second, "ip", "203.0.113.30");
        const auto before = state.devices();
        state.setField("directLink", true); QCOMPARE(state.devices(), before);
        state.setField("directLink", false); QCOMPARE(state.devices(), before);
        state.removeDevice(first); QCOMPARE(state.channelCount(), 1);
        QCOMPARE(deviceForIndex(&state, "channelIndex", 0), second);
        QCOMPARE(state.channels()[0].toMap().value("ip").toString(), QString("192.0.2.2"));
        QSignalSpy saved(&state, &NetworkPageState::configurationSaved);
        QVERIFY(state.applyConfigurationDraft(state.configurationDraft())); QTRY_COMPARE(saved.size(), 1); QTRY_VERIFY(!state.busy());
        const auto savedDevices = state.devices();
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy()); QCOMPARE(state.devices(), savedDevices);
        state.setField("directLink", true); QCOMPARE(state.devices(), savedDevices);
        QCOMPARE(deviceForIndex(&state, "channelIndex", 0), second);
    }

    void directCarrierSelection()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QVector<NetworkInterfaceInfo> interfaces;
        NetworkInterfaceInfo first; first.name = "eth1";
        NetworkInterfaceInfo second; second.name = "eth2";
        NetworkInterfaceInfo uplink; uplink.name = "eth104"; uplink.ip = "198.51.100.10"; uplink.netmask = "255.255.255.0";
        interfaces << first << second << uplink;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {}, [&interfaces] { return interfaces; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        const auto remote = deviceForIndex(&state, "channelIndex", 0); QVERIFY(!remote.isEmpty());
        state.setDeviceField(remote, "clientCard", "eth104");
        state.setField("netcard", "switch0"); state.setField("ip", "192.0.2.30"); state.setField("mask", "255.255.255.0");
        state.setField("sync", true); state.setField("sntpIp", "192.0.2.90"); state.setField("sntpCard", "eth2");
        QVERIFY(setDeviceReceiver(&state, 0, "ip", "192.0.2.21")); QVERIFY(setDeviceReceiver(&state, 0, "directInterface", "eth1"));
        QVERIFY(setDeviceReceiver(&state, 1, "ip", "192.0.2.22")); QVERIFY(setDeviceReceiver(&state, 1, "directInterface", "eth2"));
        state.setField("directLink", true);

        // Missing or stale selections still fail even though old addresses are not required.
        setDeviceReceiver(&state, 0, "directInterface", ""); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(state.serverMessage().contains("直连网卡"));
        setDeviceReceiver(&state, 0, "directInterface", "missing0"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(state.serverMessage().contains("直连网卡"));
        setDeviceReceiver(&state, 0, "directInterface", "eth1");
        setDeviceReceiver(&state, 0, "enabled", "false"); setDeviceReceiver(&state, 1, "enabled", "false"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(state.serverMessage().contains("启用"));
        setDeviceReceiver(&state, 0, "enabled", "true"); setDeviceReceiver(&state, 1, "enabled", "true");

        // Each active peer needs its own card and a distinct address.
        setDeviceReceiver(&state, 1, "directInterface", "eth1"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(!state.serverMessage().isEmpty());
        setDeviceReceiver(&state, 1, "directInterface", "eth2"); setDeviceReceiver(&state, 1, "ip", "192.0.2.21"); state.startServer();
        QVERIFY(state.preview().isEmpty()); QVERIFY(!state.serverMessage().isEmpty());
        setDeviceReceiver(&state, 1, "ip", "192.0.2.22");

        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        QVERIFY(state.preview().contains("承载网卡 eth1"));
        QVERIFY(state.preview().contains("192.0.2.21/32 → 直达 eth1"));
        QVERIFY(state.preview().contains("192.0.2.22/32 → 直达 eth2"));
        QVERIFY(state.preview().contains("SNTP：使用 eth2 向 192.0.2.90"));
        auto saved = ChannelConfigRepository::read(fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.server.netcard, QString("switch0")); QCOMPARE(saved.server.localIp, QString("192.0.2.30"));
        QCOMPARE(saved.server.localMask, QString("255.255.255.0")); QCOMPARE(saved.server.timeSync, QString("SNTP"));
        const auto carrier = QJsonDocument::fromJson(saved.server.receiverNetworkJson.toUtf8())
                                 .object().value("directCarrier").toObject();
        QCOMPARE(carrier.value("leg").toString(), QString("A"));
        QCOMPARE(carrier.value("interface").toString(), QString("eth1"));
        QCOMPARE(carrier.value("ip").toString(), state.ieds().first().toMap().value("ip").toString());
        QCOMPARE(carrier.value("mask").toString(), QString("255.255.255.255"));
        Iec61850ReceiverConfig config;
        QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &config));
        QVERIFY(config.directLink); QCOMPARE(config.receivers.size(), 2);
        QCOMPARE(config.receivers[0].directInterface, QString("eth1")); QCOMPARE(config.receivers[1].directInterface, QString("eth2"));
        state.confirmNetwork(false); state.setField("directLink", false);
        QCOMPARE(state.fields().value("netcard").toString(), QString("switch0"));
        QCOMPARE(state.fields().value("ip").toString(), QString("192.0.2.30"));
        QVERIFY(state.fields().value("sync").toBool());
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        QVERIFY(state.fields().value("directLink").toBool());
        QCOMPARE(state.receivers()[1].toMap().value("directInterface").toString(), QString("eth2"));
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
        NetworkInterfaceInfo uplink; uplink.name = "eth104"; uplink.ip = "198.51.100.10"; uplink.netmask = "255.255.255.0";
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {},
                               [&] { return QVector<NetworkInterfaceInfo>{carrier, second, uplink}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.setField("directLink", true);
        setDeviceReceiver(&state, 0, "ip", subnet + "21");
        setDeviceReceiver(&state, 1, "ip", subnet + "22");
        setDeviceReceiver(&state, 0, "directInterface", "eth1");
        setDeviceReceiver(&state, 1, "directInterface", "eth2");

        // Only the selected IEDs determine the service addresses, not existing card addresses.
        const auto remote = deviceForIndex(&state, "channelIndex", 0); QVERIFY(!remote.isEmpty());
        state.setDeviceField(remote, "clientCard", "eth104");
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        const auto saved = ChannelConfigRepository::read(fixture.directory.path());
        QVERIFY(saved.error.isEmpty());
        const auto selected = QJsonDocument::fromJson(saved.server.receiverNetworkJson.toUtf8())
                                  .object().value("directCarrier").toObject();
        QCOMPARE(selected.value("ip").toString(), state.ieds().first().toMap().value("ip").toString());
        QCOMPARE(selected.value("mask").toString(), QString("255.255.255.255"));
        state.confirmNetwork(false);
        carrier.ipv4Entries = {{subnet + "11", "255.255.255.128"}, {subnet + "10", "255.255.255.0"}};
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        const auto reordered = ChannelConfigRepository::read(fixture.directory.path());
        QVERIFY(reordered.error.isEmpty());
        const auto first = QJsonDocument::fromJson(reordered.server.receiverNetworkJson.toUtf8())
                               .object().value("directCarrier").toObject();
        QCOMPARE(first, selected);
        state.confirmNetwork(false);
    }

    void unifiedDirectStartupPreparesCurrentCarrierOnce()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        NetworkInterfaceInfo card; card.name = "eth1";
        NetworkInterfaceInfo client; client.name = "eth104"; client.ip = "198.51.100.10"; client.netmask = "255.255.255.0";
        int launches = 0; QJsonObject request;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                ++launches; QFile file(path);
                if (file.open(QIODevice::ReadOnly)) request = QJsonDocument::fromJson(file.readAll()).object();
                process->start("/bin/sh", {"-c", "printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"104\"}'; read reply && test \"$reply\" = continue || exit 2; exit 1"});
            }, [&] { return QVector<NetworkInterfaceInfo>{card, client}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.setField("sync", false); state.setField("directLink", true);
        const auto masterId = deviceForIndex(&state, "channelIndex", 0);
        QVERIFY(!masterId.isEmpty());
        state.setDeviceField(masterId, "clientCard", client.name);
        state.setDeviceField(masterId, "clientIp", client.ip);
        state.setDeviceField(masterId, "clientMask", client.netmask);
        state.setDeviceField(masterId, "clientGateway", "");
        QVERIFY(setDeviceChannel(&state, 0, true, "198.51.100.1"));
        QVERIFY(setDeviceReceiver(&state, 0, "ip", "192.0.2.21"));
        QVERIFY(setDeviceReceiver(&state, 0, "directInterface", "eth1"));
        if (state.receivers().size() > 1) QVERIFY(setDeviceReceiver(&state, 1, "enabled", "false"));
        QSignalSpy started(&state, &NetworkPageState::serviceStartupStarted);
        QSignalSpy invalid(&state, &NetworkPageState::configurationInvalid);
        state.setDeviceField(masterId, "clientIp", ""); state.establishChannels();
        QCOMPARE(launches, 0); QCOMPARE(started.size(), 0); QCOMPARE(invalid.size(), 1);
        QVERIFY(state.preview().isEmpty()); QVERIFY(!state.busy());
        state.setDeviceField(masterId, "clientIp", client.ip); state.establishChannels();
        QCOMPARE(started.size(), 1);
        QTRY_VERIFY(!state.busy());
        QCOMPARE(launches, 1);
        QVERIFY(request.value("combined").toBool());
        const auto batch = request.value("static104Batch").toArray();
        QCOMPARE(batch.size(), 1);
        QCOMPARE(batch.first().toObject().value("interface").toString(), client.name);
        QCOMPARE(state.startupStatus(), QString("61850 网络配置失败"));
        QVERIFY(state.preview().isEmpty());
        ReceiverNetworkPlan plan;
        QVERIFY(ReceiverNetworkPlanPolicy::decode(request.value("plan").toObject(), &plan));
        QVERIFY(plan.rebuildInterfaces && plan.directIedOnly); QCOMPARE(plan.legs.first().carrier, QString("eth1"));
        QCOMPARE(plan.legs.first().addresses.first(), state.ieds().first().toMap().value("ip").toString());
    }

    void direct104TimeSyncBeforeMms_data()
    {
        QTest::addColumn<QString>("side");
        QTest::newRow("uplink") << QString("uplink");
        QTest::newRow("manual-on-104-card") << QString("other");
    }
    void direct104TimeSyncBeforeMms()
    {
        QFETCH(QString, side);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        NetworkInterfaceInfo mms; mms.name = "eth1"; mms.ip = "192.0.2.10"; mms.netmask = "255.255.255.0";
        NetworkInterfaceInfo backend; backend.name = "eth2"; backend.ip = "192.0.2.100"; backend.netmask = "255.255.255.0";
        NetworkInterfaceInfo uplink; uplink.name = "eth104"; uplink.ip = "203.0.113.10"; uplink.netmask = "255.255.255.0";
        QList<QJsonObject> requests;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile file(path);
                if (file.open(QIODevice::ReadOnly)) requests.append(QJsonDocument::fromJson(file.readAll()).object());
                process->start("/bin/sh", {"-c", "printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"104\"}'; read reply; exit 1"});
            }, [&] { return QVector<NetworkInterfaceInfo>{mms, uplink, backend}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !imports.busy());
        state.setField("directLink", true);
        QString remote, backendId;
        for (const auto &entry : state.devices()) {
            const auto row = entry.toMap();
            if (row.value("role") == "remote") remote = row.value("id").toString();
            else if (row.value("role") == "backend") backendId = row.value("id").toString();
        }
        QVERIFY(!remote.isEmpty()); QVERIFY(!backendId.isEmpty());
        state.setDeviceField(remote, "ip104", "198.51.100.1");
        state.setDeviceField(remote, "clientCard", "eth104");
        state.setDeviceField(remote, "clientIp", "198.51.100.10");
        state.setDeviceField(remote, "clientMask", "255.255.255.0");
        state.setDeviceField(remote, "directInterface", "eth1");
        state.setDeviceField(remote, "ip", "192.0.2.21");
        state.setDeviceField(remote, "localIp", "192.0.2.10");
        state.setDeviceField(remote, "localMask", "255.255.255.0");
        state.setDeviceField(backendId, "directInterface", "eth2");
        state.setDeviceField(backendId, "ip", "192.0.2.22");
        state.setDeviceField(backendId, "localIp", "192.0.2.100");
        state.setDeviceField(backendId, "localMask", "255.255.255.0");
        state.setField("sync", true); state.setField("sntpSide", side);
        state.setField("sntpIp", "198.51.100.2"); state.setField("sntpCard", "eth104");
        state.establishChannels();
        QVERIFY2(state.startupInProgress() || !requests.isEmpty(),
            qPrintable(state.message() + " | " + state.startupDetail()));
        QTRY_VERIFY_WITH_TIMEOUT(requests.size() == 1 || (!state.busy() && !state.startupInProgress()), 10000);
        QVERIFY2(requests.size() == 1, qPrintable(QString("requests=%1: %2 | %3")
            .arg(requests.size()).arg(state.message(), state.startupDetail())));
        QTRY_VERIFY(!state.busy());
        const auto batch = requests[0].value("static104Batch").toArray();
        QCOMPARE(batch.size(), 1);
        QCOMPARE(batch[0].toObject().value("interface").toString(), QString("eth104"));
        QCOMPARE(batch[0].toObject().value("ip").toString(), QString("198.51.100.10"));
        QVERIFY(requests[0].value("combined").toBool());
        QVERIFY(requests[0].contains("plan"));
        const auto sync = requests[0].value("independentTimeSync").toObject();
        QCOMPARE(sync.value("interface").toString(), QString("eth104"));
        QCOMPARE(sync.value("serverIp").toString(), side == "uplink" ? QString("198.51.100.1") : QString("198.51.100.2"));
        QVERIFY(!state.activeServer());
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
        const auto hasCleanupButton = [&] {
            for (const auto *name : {"btn_network_cleanup_devices", "btn_network_cleanup_104", "btn_network_cleanup"})
                if (find(window->contentItem(), name)) return true;
            return false;
        };
        QVERIFY(!hasCleanupButton());
        snapshot.resources = {"辅助 IP：192.0.2.11 · 网卡 eth0", "回程路由：203.0.113.30 · 网卡 eth0"};
        n.refreshRecovery(); QVERIFY(n.recoveryPending()); QVERIFY(!hasCleanupButton()); QVERIFY(n.preview().isEmpty());
        auto *establish = find(window->contentItem(), "btn_network_establish");
        QVERIFY(establish && establish->isVisible() && establish->isEnabled());
        const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
        if (!capture.isEmpty()) { window->resize(1920,1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".cleanup.png")); }
        n.restoreNetwork(); QVERIFY(n.recoveryPreview());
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
        n.restoreNetwork();
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(n.preview().isEmpty());
        snapshot = {}; n.refreshRecovery(); QVERIFY(!n.recoveryPending()); QVERIFY(!hasCleanupButton());
        snapshot.known = false; snapshot.error = "无法读取记录"; n.refreshRecovery();
        QVERIFY(n.recoveryPending()); QVERIFY(!hasCleanupButton()); QVERIFY(establish->isEnabled());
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
        QFETCH(QString, remoteName); QFETCH(int, maxChannels);
        ProjectFixture f; QVERIFY(f.init()); if (server) QVERIFY(f.importScd());
        ChannelConfigStore store; store.setDatabase(f.db); store.createTables();
        QSqlQuery query(f.db); query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode); QVERIFY(query.exec());
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        auto *n = network(imports); QVERIFY(!n->channel104Supported()); QVERIFY(!n->serverSupported());
        QCOMPARE(n->max104Channels(), 0);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        NetworkTestFixture::selectSeparateCards(n);
        QCOMPARE(n->channel104Supported(), client); QCOMPARE(n->serverSupported(), server);
        QCOMPARE(n->max104Channels(), maxChannels); QCOMPARE(n->property("max104Channels").toInt(), maxChannels);
        const auto fields = n->fields(); const auto channels = n->channels(); const auto receivers = n->receivers();
        if (!server) {
            n->setField("netcard", "unused"); n->addReceiver(); n->setReceiver(0, "ip", "192.0.2.1");
            n->removeReceiver(0); n->toggleAllIeds(); n->startServer(); QVERIFY(n->message().contains("不使用"));
            n->restoreNetwork(); n->confirmNetwork(true);
            QCOMPARE(n->fields(), fields); QCOMPARE(n->receivers(), receivers);
            QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer()); QVERIFY(!n->busy()); QVERIFY(!n->protectsProject());
        }
        if (!client) {
            n->addChannel(); QCOMPARE(n->channelCount(), 1); n->removeChannel(0); n->removeChannel(1);
            n->setField("port104", 1404); n->setChannel(0, true, "127.0.0.1"); n->connect104();
            QCOMPARE(n->fields(), fields); QCOMPARE(n->channels(), channels); QVERIFY(!n->busy()); QVERIFY(!n->active104());
            QVERIFY(n->message().contains("不使用"));
        }
        QVERIFY(query.exec("SELECT COUNT(*) FROM iec104_config")); QVERIFY(query.next()); QCOMPARE(query.value(0).toInt(), 0);
        WorkflowState workflow; workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window); window->resize(1920, 1000);
        QVERIFY(showNetworkPage(window, workflow));
        auto *clientStatus = find(window->contentItem(), "grp_network_104_status"); QVERIFY(clientStatus);
        auto *serverStatus = find(window->contentItem(), "grp_network_61850_status"); QVERIFY(serverStatus);
        QTRY_COMPARE(clientStatus->isVisible(), client); QTRY_COMPARE(serverStatus->isVisible(), server);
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
        if (client || server) {
            auto *openSettings = find(window->contentItem(), "btn_network_settings"); QVERIFY(openSettings);
            QVERIFY(openSettings->isVisible() && openSettings->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(openSettings, "clicked"));
            auto *dialog = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("visible").toBool());
            auto *content = dialog->property("contentItem").value<QQuickItem *>(); QVERIFY(content);
            auto *tab104 = find(content, "btn_network_settings_104"); QVERIFY(tab104);
            auto *tab61850 = find(content, "btn_network_settings_61850"); QVERIFY(tab61850);
            QCOMPARE(tab104->isVisible(), client); QCOMPARE(tab61850->isVisible(), server);
            if (client) {
                QVERIFY(QMetaObject::invokeMethod(tab104, "clicked"));
                auto *port = find(content, "le_network_settings_port104"); QVERIFY(port && port->isVisible());
                QCOMPARE(port->property("text").toString(), QString::number(n->fields().value("port104").toInt()));
                auto *asdu = find(content, "le_network_settings_asdu"); QVERIFY(asdu && asdu->isVisible());
                QVERIFY(findAddressLengthSelector(content));
                auto *offset = find(content, "le_network_settings_receiveIoaOffset"); QVERIFY(offset);
                QCOMPARE(offset->isVisible(), mode == "master_station_point_match");
            }
            if (server) {
                QVERIFY(QMetaObject::invokeMethod(tab61850, "clicked"));
                auto *count = find(content, "lbl_network_settings_ied_count"); QVERIFY(count && count->isVisible());
                QVERIFY(count->property("text").toString().contains(QString::number(n->ieds().size())));
                auto *search = find(content, "le_network_settings_ied_search"); QVERIFY(search && search->isVisible());
                auto *selectAll = find(content, "chk_network_settings_ied_all"); QVERIFY(selectAll && selectAll->isVisible());
                auto *list = find(content, "lsv_network_settings_ieds"); QVERIFY(list);
                QTRY_COMPARE(list->property("count").toInt(), n->ieds().size());
                QVERIFY(!n->ieds().isEmpty());
                const auto selectedBefore = n->fields().value("selectedCount").toInt();
                QVERIFY(dialog->setProperty("selected", QStringList{}));
                QCOMPARE(n->fields().value("selectedCount").toInt(), selectedBefore);
            }
            auto *cancel = window->findChild<QObject *>("btn_network_settings_cancel"); QVERIFY(cancel);
            QVERIFY(QMetaObject::invokeMethod(cancel, "clicked")); QTRY_VERIFY(!dialog->property("visible").toBool());
        }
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
            auto *endpoint = findVisible(window->contentItem(), "le_network_device_104_0"); QVERIFY(endpoint);
            QVERIFY(n->addressInputError("104", "999.0.2.1").contains(remoteName));
            const bool masterMatch = mode == "master_station_point_match";
            auto *add = find(window->contentItem(), "btn_network_add_remote"); QVERIFY(add);
            QCOMPARE(add->isVisible(), !masterMatch);
            if (!masterMatch) {
                QVERIFY(QMetaObject::invokeMethod(add, "clicked")); QTRY_COMPARE(n->channelCount(), 2);
                QVERIFY(setDeviceChannel(n, 0, true, "192.0.2.1"));
                QVERIFY(setDeviceChannel(n, 1, true, "192.0.2.2"));
                n->setCurrentDevice(deviceForIndex(n, "channelIndex", 1));
                QCOMPARE(n->fields().value("activeChannel").toInt(), 1);
                const auto secondId = deviceForIndex(n, "channelIndex", 1);
                int secondDeviceIndex = -1;
                for (int i = 0; i < n->devices().size(); ++i)
                    if (n->devices().at(i).toMap().value("id").toString() == secondId) secondDeviceIndex = i;
                QVERIFY(secondDeviceIndex >= 0);
                auto *remove = find(window->contentItem(), QString("btn_network_remove_device_%1").arg(secondDeviceIndex)); QVERIFY(remove && remove->isVisible());
                QVERIFY(QMetaObject::invokeMethod(remove, "clicked")); QTRY_COMPARE(n->channelCount(), 1);
                QCOMPARE(n->channels()[0].toMap().value("ip").toString(), QString("192.0.2.1"));
                QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
            }
            QVERIFY(setDeviceChannel(n, 0, true, "999.0.2.1")); n->connect104();
            QCOMPARE(n->message(), QString("请填写完整且有效的 %1 IPv4 地址。").arg(remoteName));
            QVERIFY(!n->busy()); QVERIFY(!n->active104());
        }
        for (const auto &size : {QSize(1920, 1000), QSize(1280, 900), QSize(820, 900)}) {
            window->resize(size); QTest::qWait(50);
            auto *bar = find(window->contentItem(), "bar_network_startup"); QVERIFY(bar);
            if (client || server) QVERIFY(bar->isVisible());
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
        ProjectFixture f; QVERIFY(configure(f)); QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->parametersFrozen()); NetworkTestFixture::selectSeparateCards(n);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        n->setField("port104", server.serverPort()); n->setField("asdu", 17);
        n->addDevice("remote"); QCOMPARE(n->channelCount(), 2);
        QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1")); QVERIFY(setDeviceChannel(n, 1, true, "127.0.0.2"));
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
        n->addDevice("remote"); QCOMPARE(n->channelCount(), 1);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->max104Channels(), 4);
        QCOMPARE(n->channelCount(), 1);
        QVERIFY(n->channels().first().toMap().value("enabled").toBool());
        n->setDeviceField("missing", "ip104", "invalid");
        QCOMPARE(n->channelCount(), 1);
        for (int count = 2; count <= 4; ++count) {
            n->addDevice("remote"); QCOMPARE(n->channelCount(), count);
            const auto channel = n->channels()[count - 1].toMap();
            QVERIFY(channel.value("enabled").toBool()); QVERIFY(channel.value("ip").toString().isEmpty());
        }
        const auto full = n->channels(); n->addDevice("remote");
        QCOMPARE(n->channelCount(), 4); QCOMPARE(n->channels(), full);
        n->connect104(); QVERIFY(!n->busy()); QVERIFY(!n->active104()); QVERIFY(!n->message().isEmpty());
        imports.closeProject(); QCOMPARE(n->channelCount(), 1);
        auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        snapshot.client.channels = {{"192.0.2.1", true}, {}, {"192.0.2.3", false}, {}};
        QVERIFY(ChannelConfigRepository::save(f.directory.path(), snapshot.client, snapshot.server, false).isEmpty());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 1); QVERIFY(n->channels()[0].toMap().value("ip").toString().isEmpty());
        n->addDevice("remote"); n->addDevice("remote");
        QVERIFY(setDeviceChannel(n, 0, true, "192.0.2.1"));
        QVERIFY(setDeviceChannel(n, 1, false, ""));
        QVERIFY(setDeviceChannel(n, 2, false, "192.0.2.3"));
        QSignalSpy saved(n, &NetworkPageState::configurationSaved);
        QVERIFY(n->applyConfigurationDraft(n->configurationDraft())); QTRY_COMPARE(saved.size(), 1); QTRY_VERIFY(!n->busy());
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QCOMPARE(n->channelCount(), 3); QCOMPARE(n->channels()[2].toMap().value("ip").toString(), QString("192.0.2.3"));
        n->addDevice("remote");
        n->setCurrentDevice(deviceForIndex(n, "channelIndex", 3));
        QVERIFY(n->applyConfigurationDraft(n->configurationDraft())); QTRY_COMPARE(saved.size(), 2); QTRY_VERIFY(!n->busy());
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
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
        QJsonArray devices;
        for (int i = 0; i < 4; ++i)
            devices.append(QJsonObject{{"id", QString("remote%1").arg(i)}, {"role", "remote"},
                {"enabled", bool(enabledMask & (1 << i))}, {"ip104", QString("127.0.0.%1").arg(i + 1)}});
        if (mode == "station_remote_check")
            devices.append(QJsonObject{{"id", "backend"}, {"role", "backend"}, {"enabled", true}});
        const QJsonObject config{{"version", 1}, {"devices", devices},
            {"currentDeviceId", QString("remote%1").arg(activeIndex)}, {"sntpSide", "other"}};
        snapshot.client.deviceConfigJson = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
        QVERIFY(ChannelConfigRepository::saveUnified(f.directory.path(), snapshot.client, snapshot.server,
            mode != "master_station_simulation").isEmpty());
        const auto persisted = f.rows("SELECT * FROM iec104_config");
        ImportPageState imports; auto *n = network(imports);
        const auto unopened = n->channels(); n->removeDevice("missing"); QCOMPARE(n->channels(), unopened);
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        QTRY_VERIFY(!n->parametersFrozen()); QCOMPARE(n->channelCount(), 4);
        const auto currentDevice = [n] {
            for (const auto &entry : n->devices()) {
                const auto row = entry.toMap();
                if (row.value("current").toBool()) return row.value("id").toString();
            }
            return QString();
        };
        const auto currentBefore = currentDevice();
        if (enabledMask == 0) QVERIFY(currentBefore.isEmpty());
        else {
            int expectedInitial = activeIndex;
            if (!(enabledMask & (1 << activeIndex))) {
                expectedInitial = 0;
                while (!(enabledMask & (1 << expectedInitial))) ++expectedInitial;
            }
            QCOMPARE(currentBefore, QString("remote%1").arg(expectedInitial));
        }
        const auto full = n->channels(); const auto fields = n->fields();
        n->removeDevice("missing");
        QCOMPARE(n->channels(), full); QCOMPARE(n->fields(), fields); QCOMPARE(n->channelCount(), 4);
        const auto removedId = deviceForIndex(n, "channelIndex", removedIndex);
        QVERIFY(!removedId.isEmpty()); n->removeDevice(removedId);
        QCOMPARE(n->channelCount(), 3);
        QString expectedCurrent = currentBefore == removedId ? QString() : currentBefore;
        if (expectedCurrent.isEmpty()) {
            for (const auto &entry : n->devices()) {
                const auto row = entry.toMap();
                if (row.value("channelIndex").toInt() >= 0 && row.value("enabled").toBool()) {
                    expectedCurrent = row.value("id").toString(); break;
                }
            }
        }
        QCOMPARE(currentDevice(), expectedCurrent);
        const auto remaining = n->channels(); QCOMPARE(remaining.size(), 4);
        for (int i = 0; i < remainingIps.size(); ++i) {
            QCOMPARE(remaining[i].toMap().value("ip").toString(), remainingIps[i]);
            const int originalIndex = QStringList({"127.0.0.1", "127.0.0.2", "127.0.0.3", "127.0.0.4"}).indexOf(remainingIps[i]);
            QCOMPARE(remaining[i].toMap().value("enabled").toBool(), bool(enabledMask & (1 << originalIndex)));
        }
        QVERIFY(remaining[3].toMap().value("ip").toString().isEmpty());
        QVERIFY(!remaining[3].toMap().value("enabled").toBool());
        n->removeDevice(removedId); QCOMPARE(n->channels(), remaining); QCOMPARE(n->channelCount(), 3);
        QCOMPARE(f.rows("SELECT * FROM iec104_config"), persisted);
        n->removeDevice(deviceForIndex(n, "channelIndex", 0));
        n->removeDevice(deviceForIndex(n, "channelIndex", 0)); QCOMPARE(n->channelCount(), 1);
        const auto last = n->channels(); const auto lastFields = n->fields();
        n->removeDevice(deviceForIndex(n, "channelIndex", 0)); QCOMPARE(n->channelCount(), 1); QCOMPARE(n->channels(), last); QCOMPARE(n->fields(), lastFields);
        QCOMPARE(last[0].toMap().value("ip").toString(), remainingIps.last());
        QCOMPARE(lastFields.value("activeChannel").toInt(), 0);
        for (int i = 1; i < last.size(); ++i) {
            QVERIFY(last[i].toMap().value("ip").toString().isEmpty());
            QVERIFY(!last[i].toMap().value("enabled").toBool());
        }
        if (enabledMask == 0) {
            QVERIFY(currentDevice().isEmpty());
            n->connect104(); QVERIFY(!n->busy()); QVERIFY(!n->active104()); QVERIFY(!n->message().isEmpty());
        }
    }
    void channelRemovalRejectsFrozenImport()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready()); QTRY_VERIFY(!n->parametersFrozen());
        n->addDevice("remote"); QCOMPARE(n->channelCount(), 2);
        const auto removedDeviceId = deviceForIndex(n, "channelIndex", 0);
        const auto channels = n->channels(); const auto fields = n->fields();
        imports.prepareImport(1, QUrl::fromLocalFile(f.scd()));
        QVERIFY(imports.busy()); QVERIFY(n->ready()); QVERIFY(n->parametersFrozen());
        n->removeDevice(removedDeviceId); QCOMPARE(n->channelCount(), 2); QCOMPARE(n->channels(), channels); QCOMPARE(n->fields(), fields);
        QTRY_VERIFY(imports.awaitingConfirmation()); imports.cancelImport(); QTRY_VERIFY(!n->parametersFrozen());
        n->removeDevice(removedDeviceId); QCOMPARE(n->channelCount(), 1);
    }
    void channelRemovalReconnectsCompactedEndpoints()
    {
        ProjectFixture f; QVERIFY(configure(f)); QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready()); NetworkTestFixture::selectSeparateCards(n); QTRY_VERIFY(!n->parametersFrozen());
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        n->setField("port104", server.serverPort());
        for (int i = 1; i < 4; ++i) n->addDevice("remote");
        QCOMPARE(n->channelCount(), 4);
        for (int i = 0; i < 4; ++i) QVERIFY(setDeviceChannel(n, i, true, QString("127.0.0.%1").arg(i + 1)));
        n->setCurrentDevice(deviceForIndex(n, "channelIndex", 2));
        const auto removedId = deviceForIndex(n, "channelIndex", 1);
        n->connect104(); QVERIFY(n->busy()); n->removeDevice(removedId); QCOMPARE(n->channelCount(), 4);
        QTRY_VERIFY(!n->busy()); QList<QTcpSocket *> firstPeers;
        QTRY_VERIFY_WITH_TIMEOUT(([&] { while (server.hasPendingConnections()) firstPeers << server.nextPendingConnection(); return firstPeers.size() == 4; })(), 5000);
        for (auto *peer : firstPeers) {
            QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        }
        QTRY_VERIFY(n->currentClient()->isConnected());
        const auto connected = n->channels(); n->removeDevice(removedId);
        QCOMPARE(n->channelCount(), 4); QCOMPARE(n->channels(), connected);
        n->disconnect104(); QTRY_VERIFY(!n->active104());
        for (auto *peer : firstPeers) QTRY_COMPARE(peer->state(), QAbstractSocket::UnconnectedState);
        n->removeDevice(removedId); QCOMPARE(n->channelCount(), 3);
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
        n->disconnect104(); QTRY_VERIFY(!n->active104()); QTRY_VERIFY(!n->protectsProject());
        imports.closeProject(); QVERIFY(!imports.hasProject());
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
        QTRY_VERIFY(!n.parametersFrozen()); n.addDevice("remote"); QCOMPARE(n.channelCount(), 2);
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
        fillServer(&n); QVERIFY(setDeviceReceiver(&n, 2, "ip", "203.0.113.31"));
        n.setField("sync", false); n.startServer(); QTRY_VERIFY(!n.busy());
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
        QVERIFY(adapter.stationReceiverIssue(adapter.stationReceiverSnapshot()).contains("当前没有 61850 客户端接入"));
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
        // The station task must identify each configured receiver, not merely count MMS clients.
        QVERIFY(adapter.stationReceiverIssue(adapter.stationReceiverSnapshot()).contains("监控后台"));
        auto backendSession = first; backendSession.associationId = 91; backendSession.remoteIp = "203.0.113.30";
        auto remoteSession = first; remoteSession.associationId = 92; remoteSession.remoteIp = "203.0.113.31";
        QVERIFY(associationEvent("associationConnected", backendSession));
        auto unconfigured = first; unconfigured.associationId = 930; unconfigured.remoteIp = "203.0.113.99";
        unconfigured.networkLeg = "B";
        QVERIFY(associationEvent("associationConnected", unconfigured));
        const auto missingRemote = adapter.stationReceiverIssue(adapter.stationReceiverSnapshot());
        QVERIFY(missingRemote.contains("远动机"));
        QVERIFY(missingRemote.contains("期望源 IP：A 网 203.0.113.31"));
        QVERIFY(missingRemote.contains("未匹配的 MMS 来源："));
        QVERIFY(missingRemote.section("未匹配的 MMS 来源：", 1).section("，", 0, 0).contains("B 网 203.0.113.99"));
        QVERIFY(!missingRemote.section("未匹配的 MMS 来源：", 1).section("，", 0, 0).contains("203.0.113.30"));
        QVERIFY(missingRemote.section("其他已匹配设备的来源：", 1).contains("A 网 203.0.113.30"));
        QVERIFY(associationEvent("associationDisconnected", unconfigured));
        QVERIFY(associationEvent("associationConnected", remoteSession));
        const auto frozenReceivers = adapter.stationReceiverSnapshot();
        QVERIFY(adapter.stationReceiverIssue(frozenReceivers).isEmpty());
        QVariantList noSessions, noRemoteSessions, noBackendSessions;
        for (const auto &value : frozenReceivers) {
            auto receiver = value.toMap();
            const auto role = receiver.value("role").toString();
            auto disconnected = receiver; disconnected.insert("sessions", QVariantList{});
            noSessions.append(disconnected);
            noRemoteSessions.append(role == "remote" ? disconnected : receiver);
            noBackendSessions.append(role == "backend" ? disconnected : receiver);
        }
        const auto bothMissing = adapter.stationReceiverIssue(noSessions);
        QVERIFY(bothMissing.contains("远动机")); QVERIFY(bothMissing.contains("监控后台"));
        const auto remoteMissing = adapter.stationReceiverIssue(noRemoteSessions);
        QVERIFY(remoteMissing.contains("远动机")); QVERIFY(!remoteMissing.contains("监控后台"));
        const auto backendMissing = adapter.stationReceiverIssue(noBackendSessions);
        QVERIFY(backendMissing.contains("监控后台")); QVERIFY(!backendMissing.contains("远动机"));
        QVariantList withoutBackend;
        for (const auto &receiver : frozenReceivers)
            if (receiver.toMap().value("role") != "backend") withoutBackend.append(receiver);
        QVERIFY(adapter.stationReceiverIssue(withoutBackend).contains("未启用监控后台"));
        auto unrelated = first; unrelated.associationId = 94; unrelated.remoteIp = "198.51.100.9";
        QVERIFY(associationEvent("associationConnected", unrelated));
        QVERIFY(associationEvent("associationDisconnected", unrelated));
        QVERIFY(adapter.stationReceiverIssue(frozenReceivers).isEmpty());
        auto additional = first; additional.associationId = 95; additional.iedName = "IED2";
        QVERIFY(associationEvent("associationConnected", additional));
        const auto multipleSessions = adapter.stationReceiverSnapshot();
        QVERIFY(adapter.stationReceiverIssue(multipleSessions).isEmpty());
        QVERIFY(associationEvent("associationDisconnected", additional));
        QVERIFY(adapter.stationReceiverIssue(multipleSessions).contains("远动机"));
        QVERIFY(adapter.stationReceiverIssue(frozenReceivers).isEmpty());
        QVERIFY(associationEvent("associationDisconnected", backendSession));
        QVERIFY(adapter.hasRequiredReportReceivers());
        QVERIFY(adapter.stationReceiverIssue(frozenReceivers).contains("监控后台"));
        backendSession.associationId = 93;
        QVERIFY(associationEvent("associationConnected", backendSession));
        QVERIFY(!adapter.stationReceiverIssue(frozenReceivers).isEmpty());
        QVERIFY(adapter.stationReceiverIssue(adapter.stationReceiverSnapshot()).isEmpty());
        QVERIFY(associationEvent("associationDisconnected", backendSession));
        QVERIFY(associationEvent("associationDisconnected", remoteSession));
        const auto channels = n.channels(); const auto fields = n.fields();
        const auto removedId = deviceForIndex(&n, "channelIndex", 0); QVERIFY(!removedId.isEmpty());
        n.removeDevice(removedId); QCOMPARE(n.channelCount(), 2); QCOMPARE(n.channels(), channels); QCOMPARE(n.fields(), fields);
        n.stopServer();
        QCOMPARE(n.accessServiceState(), QString("stopping"));
        QCOMPARE(n.serverConnectionStatus(), QString("停止中"));
        QCOMPARE(n.serverConnectionPhase(), QString("pending"));
        QTRY_VERIFY(!n.activeServer()); QTRY_VERIFY(n.sessions().isEmpty());
        QCOMPARE(n.accessServiceState(), QString("stopped"));
        QCOMPARE(n.serverConnectionStatus(), QString("未启动"));
        QCOMPARE(n.serverConnectionPhase(), QString("neutral"));
        n.removeDevice(removedId); QCOMPARE(n.channelCount(), 1);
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
        const auto serverBeforeOpen = f.rows("SELECT * FROM protocol_61850_config");
        const QString retainedIp = snapshot.client.channels[retainedIndex].remoteIp;
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); QTRY_VERIFY(!imports.pointMatchBusy());
        QCOMPARE(n->max104Channels(), 1); QCOMPARE(n->channelCount(), 1);
        QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        const auto emptyChannels = n->channels(); QCOMPARE(emptyChannels.size(), 4);
        QVERIFY(emptyChannels[0].toMap().value("ip").toString().isEmpty());
        for (int i = 1; i < emptyChannels.size(); ++i) {
            QVERIFY(emptyChannels[i].toMap().value("ip").toString().isEmpty());
            QVERIFY(!emptyChannels[i].toMap().value("enabled").toBool());
        }
        QCOMPARE(f.rows("SELECT * FROM iec104_config"), persistedBeforeOpen);
        QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), serverBeforeOpen);
        const auto masterId = deviceForIndex(n, "channelIndex", 0); QVERIFY(!masterId.isEmpty());
        n->addDevice("remote"); QCOMPARE(n->channelCount(), 1);
        for (const int index : {-1, 1, 3, 4})
            QCOMPARE(n->requestInterrogation(index), quint64(0));
        QVERIFY(setDeviceChannel(n, 0, retainedEnabled, retainedIp));
        NetworkTestFixture::selectSeparateCards(n);
        n->setField("port104", server.serverPort());
        QCOMPARE(f.rows("SELECT * FROM iec104_config"), persistedBeforeOpen);
        if (!retainedEnabled) {
            n->connect104(); QVERIFY(!n->busy()); QVERIFY(!n->active104());
            QCOMPARE(f.rows("SELECT * FROM iec104_config"), persistedBeforeOpen);
            QVERIFY(setDeviceChannel(n, 0, true, retainedIp));
        }
        n->connect104(); QTRY_VERIFY(server.hasPendingConnections()); QTRY_VERIFY(!n->busy());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QCOMPARE(peer->localAddress().toIPv4Address(), QHostAddress(retainedIp).toIPv4Address());
        QTRY_VERIFY(peer->bytesAvailable() >= 6); QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(n->currentClient()->isConnected()); QVERIFY(!server.hasPendingConnections());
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
        QCOMPARE(deviceForIndex(n, "channelIndex", 0), masterId);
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
        n->addDevice("remote"); QCOMPARE(n->channelCount(), 2);
        const auto addedDeviceId = deviceForIndex(n, "channelIndex", 1);
        n->setDeviceField(addedDeviceId, "ip", "192.0.2.22");
        const auto beforeServerSave = n->channels();
        n->startServer(); QVERIFY(n->busy()); n->removeDevice(deviceForIndex(n, "channelIndex", 0));
        QCOMPARE(n->channelCount(), 2); QCOMPARE(n->channels(), beforeServerSave);
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        QVERIFY(n->protectsProject()); QVERIFY(!n->activeServer());
        const int countBeforePreviewEdit = n->channelCount(); n->addDevice("remote");
        n->removeDevice(deviceForIndex(n, "channelIndex", 0)); QCOMPARE(n->channels(), beforeServerSave);
        QCOMPARE(n->channelCount(), countBeforePreviewEdit);
        imports.closeProject(); QVERIFY(imports.hasProject());
        n->confirmNetwork(false); QVERIFY(!n->protectsProject()); QVERIFY(!n->activeServer());
        n->removeDevice(addedDeviceId); QCOMPARE(n->channelCount(), 1);
        auto saved = ChannelConfigRepository::read(f.directory.path());
        QVERIFY(saved.error.isEmpty()); QCOMPARE(saved.server.sntpServer, QString("192.0.2.100"));
        Iec61850ReceiverConfig receivers; QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &receivers));
        QCOMPARE(receivers.receivers[1].ip, QString("203.0.113.30")); QVERIFY(!receivers.directLink);
        n->setField("dual", true); n->startServer(); QVERIFY(n->preview().isEmpty());
        n->setField("ipB", "198.51.100.10"); n->setField("maskB", "255.255.255.0");
        QVERIFY(setDeviceReceiver(n, 0, "ipB", "198.51.100.21"));
        QVERIFY(setDeviceReceiver(n, 1, "ipB", "198.51.100.30"));
        n->startServer(); QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        n->confirmNetwork(false);
        saved = ChannelConfigRepository::read(f.directory.path()); QVERIFY(saved.server.dualNetworkEnabled);
        QCOMPARE(saved.server.netcardB, QString("eth0"));
    }
    void savedDualSwitchUsesVisibleInterface_data()
    {
        QTest::addColumn<QString>("sharedCard");
        QTest::newRow("old-independent-B") << QString("test61850");
        QTest::newRow("missing-visible-card") << QString();
    }
    void savedDualSwitchUsesVisibleInterface()
    {
        QFETCH(QString, sharedCard);
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));
        QList<QJsonObject> requests;
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory(&requests));
        const auto project = QUrl::fromLocalFile(f.directory.path());
        imports.openProject(project);
        auto *n = network(imports); QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        n->setField("netcard", "test61850"); n->setField("dual", true);
        n->setField("ipB", "198.51.100.10"); n->setField("maskB", "255.255.255.128");
        n->setField("gatewayB", "198.51.100.1");
        QVERIFY(setDeviceReceiver(n, 0, "ip", "192.0.2.21"));
        QVERIFY(setDeviceReceiver(n, 0, "ipB", "198.51.100.21"));
        QVERIFY(setDeviceReceiver(n, 1, "ip", "192.0.2.22"));
        QVERIFY(setDeviceReceiver(n, 1, "ipB", "198.51.100.22"));
        n->setField("sync", true); n->setField("sntpSide", "downlinkB");
        QSignalSpy saved(n, &NetworkPageState::configurationSaved);
        QVERIFY(n->applyConfigurationDraft(n->configurationDraft())); QTRY_COMPARE(saved.size(), 1);
        imports.closeProject(); QTRY_VERIFY(!n->ready());

        auto legacy = ChannelConfigRepository::readUnified(f.directory.path());
        QVERIFY(legacy.error.isEmpty());
        legacy.server.netcard = sharedCard;
        legacy.server.netcardB = "test104";
        auto json = QJsonDocument::fromJson(legacy.server.receiverNetworkJson.toUtf8()).object();
        json.insert("switchInterfaceA", sharedCard); json.insert("switchInterfaceB", "test104");
        legacy.server.receiverNetworkJson = QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));
        QVERIFY(ChannelConfigRepository::saveUnified(f.directory.path(), legacy.client, legacy.server, true).isEmpty());
        const auto beforeOpen = f.rows("SELECT * FROM protocol_61850_config");

        imports.openProject(project); QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        n->setField("netcardB", "test104"); // obsolete control cannot redirect the B leg
        QCOMPARE(n->fields().value("netcard").toString(), sharedCard);
        QCOMPARE(n->fields().value("netcardB").toString(), sharedCard);
        QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), beforeOpen);
        if (sharedCard.isEmpty()) {
            QSignalSpy invalid(n, &NetworkPageState::configurationInvalid);
            n->establishChannels(); QCOMPARE(invalid.size(), 1);
            QVERIFY(requests.isEmpty()); QCOMPARE(f.rows("SELECT * FROM protocol_61850_config"), beforeOpen);
            return;
        }
        QVERIFY(n->applyConfigurationDraft(n->configurationDraft())); QTRY_COMPARE(saved.size(), 2);
        const auto updated = ChannelConfigRepository::readUnified(f.directory.path());
        QVERIFY(updated.error.isEmpty()); QCOMPARE(updated.server.netcardB, sharedCard);
        Iec61850ReceiverConfig receivers;
        QVERIFY(Iec61850ReceiverConfigPolicy::decode(updated.server.receiverNetworkJson, &receivers));
        QCOMPARE(receivers.switchInterface, sharedCard); QCOMPARE(receivers.switchInterfaceB, sharedCard);

        n->establishChannels(); QTRY_COMPARE(requests.size(), 1); QTRY_VERIFY(!n->busy());
        ReceiverNetworkPlan plan;
        QVERIFY(ReceiverNetworkPlanPolicy::decode(requests.first().value("plan").toObject(), &plan));
        QCOMPARE(plan.legs.size(), 2);
        for (const auto &leg : plan.legs) {
            QCOMPARE(leg.carrier, sharedCard);
            for (const auto &peer : leg.peers) QCOMPARE(peer.interfaceName, sharedCard);
        }
        const auto &b = plan.legs.at(1);
        QCOMPARE(b.name, QString("B")); QCOMPARE(b.addresses.first(), QString("198.51.100.10"));
        QCOMPARE(b.mask, QString("255.255.255.128")); QCOMPARE(b.gateway, QString("198.51.100.1"));
        const auto sync = requests.first().value("timeSync").toObject();
        QVERIFY(sync.value("enabled").toBool());
        QCOMPARE(sync.value("interface").toString(), sharedCard);
        QCOMPARE(sync.value("serverIp").toString(), QString("198.51.100.21"));
    }
    void establish104LocalDestination_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<bool>("direct");
        QTest::addColumn<bool>("loopback");
        QTest::newRow("switch-self") << QString("station_remote_check") << false << false;
        QTest::newRow("direct-self") << QString("station_remote_check") << true << false;
        QTest::newRow("switch-loopback") << QString("master_station_simulation") << false << true;
    }
    void establish104LocalDestination()
    {
        QFETCH(QString, mode); QFETCH(bool, direct); QFETCH(bool, loopback);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        QSqlQuery query(fixture.db); query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode); QVERIFY(query.exec());

        const auto localIp = NetworkTestFixture::localAddress(); QVERIFY(!localIp.isEmpty());
        QList<QJsonObject> requests;
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory(&requests));
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->busy());
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));

        const auto channel = deviceForIndex(n, "channelIndex", 0); QVERIFY(!channel.isEmpty());
        if (direct) {
            auto *access = findVisible(window->contentItem(), "btn_network_access_direct_new");
            QVERIFY(access && access->isEnabled()); QVERIFY(QMetaObject::invokeMethod(access, "clicked"));
            QTRY_VERIFY(n->fields().value("directLink").toBool());
            n->setDeviceField(channel, "clientCard", "test104");
        } else {
            n->setField("clientCard", "test104");
        }
        QTcpServer peer;
        if (loopback) {
            n->setField("sync", false);
            QVERIFY(peer.listen(QHostAddress::LocalHost, 0));
            n->setField("port104", peer.serverPort());
        }
        QVERIFY(setDeviceChannel(n, 0, true, loopback ? QStringLiteral("127.0.0.1") : localIp));
        auto *establish = findVisible(window->contentItem(), "btn_network_establish");
        QVERIFY(establish && establish->isEnabled());
        QSignalSpy invalid(n, &NetworkPageState::configurationInvalid);
        const auto saved = fixture.rows("SELECT * FROM iec104_config");
        QVERIFY(QMetaObject::invokeMethod(establish, "clicked"));
        if (!loopback) {
            QCOMPARE(invalid.size(), 1); QVERIFY(!invalid.first().first().toBool());
            auto *dialog = window->findChild<QObject *>("dlg_network_invalid_configuration"); QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("visible").toBool());
            const auto detail = dialog->property("message").toString();
            if (direct) {
                QCOMPARE(detail, QString("104 远端 IP 与本机 IP 必须不同且属于同一网段。"));
            } else {
                QVERIFY(detail.contains(QString("104 通道 1：对端 IP %1 与本机 IP 相同").arg(localIp)));
                QVERIFY(detail.contains("127.0.0.1"));
            }
            QVERIFY(requests.isEmpty()); QCOMPARE(fixture.rows("SELECT * FROM iec104_config"), saved);
            return;
        }
        QTRY_VERIFY(peer.hasPendingConnections());
        QCOMPARE(invalid.size(), 0); QCOMPARE(requests.size(), 1);
        auto *socket = peer.nextPendingConnection(); QVERIFY(socket);
        QTRY_VERIFY(socket->bytesAvailable() >= 6);
        QCOMPARE(socket->read(6), QByteArray::fromHex("680407000000"));
        socket->write(QByteArray::fromHex("68040b000000")); socket->flush();
        QTRY_VERIFY(n->currentClient() && n->currentClient()->isConnected());
        n->finishStopServices();
    }
    void invalid104Destination_data()
    {
        QTest::addColumn<QString>("ip");
        QTest::addColumn<bool>("direct");
        QTest::newRow("multicast") << QString("224.0.0.1") << false;
        QTest::newRow("limited-broadcast") << QString("255.255.255.255") << false;
        QTest::newRow("subnet-broadcast") << QString("192.0.2.255") << false;
        QTest::newRow("direct-subnet-broadcast") << QString("192.0.2.255") << true;
    }
    void invalid104Destination()
    {
        QFETCH(QString, ip); QFETCH(bool, direct);
        ProjectFixture fixture; QVERIFY(configure(fixture));
        ImportPageState imports;
        NetworkInterfaceInfo card; card.name = "uplink"; card.ip = "192.0.2.10"; card.netmask = "255.255.255.0";
        int launches = 0;
        NetworkPageState state(&imports, {}, [&](QProcess *process, const QString &) {
            ++launches; process->start("/bin/false", {});
        }, [card]{ return QVector<NetworkInterfaceInfo>{card}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(state.ready());
        if (direct) {
            state.setField("directLink", true);
            state.setDeviceField(deviceForIndex(&state, "channelIndex", 0), "clientCard", card.name);
        } else {
            state.setField("netcard", card.name);
        }
        QVERIFY(setDeviceChannel(&state, 0, true, ip));
        QSignalSpy invalid(&state, &NetworkPageState::configurationInvalid);
        state.establishChannels();
        QCOMPARE(invalid.size(), 1);
        QCOMPARE(invalid.first().first().toBool(), false);
        QVERIFY(!state.busy());
        QCOMPARE(launches, 0);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM iec104_config").toInt(), 0);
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
        NetworkInterfaceInfo client; client.name = "test104"; client.ip = "192.0.2.10"; client.netmask = "255.255.255.0";
        NetworkInterfaceInfo server; server.name = "test61850"; server.ip = "198.51.100.10"; server.netmask = "255.255.255.0";
        NetworkPageState state(&imports, {}, {}, [client, server] { return QVector<NetworkInterfaceInfo>{client, server}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = &state; QTRY_VERIFY(n->ready());
        n->setField("clientCard", client.name); n->setField("netcard", server.name);
        QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1")); n->setField(field, value); n->connect104();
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
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready()); NetworkTestFixture::selectSeparateCards(n);QTRY_VERIFY(!imports.pointMatchBusy());
        QCOMPARE(n->max104Channels(), 4);
        QmlPointMatchTransport adapter(n,&imports);QSignalSpy initialized(&adapter,&PointMatchTransport::initializationComplete);
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor());
        auto *diagnostics = qobject_cast<MasterStationDiagnostics *>(monitor->diagnostics());
        QTcpServer server; QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
        n->setField("port104", server.serverPort());
        for (int i = 1; i < 4; ++i) n->addDevice("remote");
        QCOMPARE(n->channelCount(), 4);
        for (int i = 0; i < 4; ++i) QVERIFY(setDeviceChannel(n, i, true, QString("127.0.0.%1").arg(i + 1)));
        n->setCurrentDevice(deviceForIndex(n, "channelIndex", 2));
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
        const auto saved = ChannelConfigRepository::read(f.directory.path()); QCOMPARE(saved.client.ip, NetworkTestFixture::localAddress()); QCOMPARE(saved.client.channels.size(), 4);
    }
    void masterMatchReconnectsAfterLost104AndStopsOnRequest()
    {
        ProjectFixture f; QVERIFY(configure(f));
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); NetworkTestFixture::selectSeparateCards(n); QTRY_VERIFY(!imports.pointMatchBusy());
        n->setField("port104", server.serverPort()); QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1")); n->connect104();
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
        const auto local = NetworkTestFixture::localAddress(); QVERIFY(!local.isEmpty());
        const auto firstOctet = local.section('.', 0, 0);
        const auto serviceSubnet = local.section('.', 1, 1) == "200" ? QString("199") : QString("200");
        const auto receiverSubnet = local.section('.', 1, 1) == "201" ? QString("202") : QString("201");
        query.prepare("UPDATE ied SET ip=? || (id+10)");
        query.addBindValue(firstOctet + '.' + serviceSubnet + ".0."); QVERIFY(query.exec());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); NetworkTestFixture::selectSeparateCards(n); QTRY_VERIFY(!imports.pointMatchBusy());
        n->setField("mask", "255.0.0.0");
        QVERIFY(setDeviceReceiver(n, 0, "ip", firstOctet + '.' + receiverSubnet + ".0.2"));
        for (const auto &channel : n->channels()) QVERIFY(channel.toMap().value("connectedAt").toString().isEmpty());
        n->setField("port104", server.serverPort());
        QVERIFY(setDeviceChannel(n, 0, true, "999.0.0.1")); n->connect104();
        QVERIFY(!n->active104()); QVERIFY(!n->busy());
        QVERIFY(n->channels()[0].toMap().value("connectedAt").toString().isEmpty());
        n->setField("sync", false);
        QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1")); n->connect104();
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
        n->startServer(); QVERIFY2(n->busy(), qPrintable(n->serverMessage())); QTRY_VERIFY(!n->busy());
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
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready() && !imports.pointMatchBusy()); NetworkTestFixture::selectSeparateCards(n);
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *settings = find(window->contentItem(), "btn_network_settings"); QVERIFY(settings);
        QVERIFY(QMetaObject::invokeMethod(settings, "clicked"));
        auto *dialog = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        auto *content = dialog->property("contentItem").value<QQuickItem *>(); QVERIFY(content);
        auto *selector = findAddressLengthSelector(content); QVERIFY(selector);
        QVERIFY(selector->setProperty("currentIndex", length - 1));
        QVERIFY(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, length - 1)));
        auto *save = window->findChild<QObject *>("btn_network_settings_save"); QVERIFY(save);
        QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool()); QTRY_VERIFY(!n->busy());
        QCOMPARE(n->fields().value("commonAddressSize").toInt(), length);
        n->setField("asdu", commonAddress);
        n->setField("port104", server.serverPort());
        QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1"));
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
        snapshot.client.remotePort = server.serverPort();
        auto deviceConfig = QJsonDocument::fromJson(savedDeviceConfig("master_station_point_match").toUtf8()).object();
        auto devices = deviceConfig.value("devices").toArray();
        auto master = devices[0].toObject(); master.insert("ip104", "127.0.0.3"); devices[0] = master;
        deviceConfig.insert("devices", devices);
        snapshot.client.deviceConfigJson = QString::fromUtf8(QJsonDocument(deviceConfig).toJson(QJsonDocument::Compact));
        QVERIFY(ChannelConfigRepository::saveUnified(f.directory.path(), snapshot.client, snapshot.server, true).isEmpty());
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); NetworkTestFixture::selectSeparateCards(n); QTRY_VERIFY(!imports.pointMatchBusy());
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
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready()); NetworkTestFixture::selectSeparateCards(n);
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
    void directNetworkHelperIncludesTimeSync()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports;
        QJsonObject request; QString readError; int launches = 0;
        NetworkInterfaceInfo carrier; carrier.name = "eth2"; carrier.ip = "192.0.2.19"; carrier.netmask = "255.255.255.128";
        NetworkInterfaceInfo other; other.name = "eth1"; other.ip = "192.0.2.20"; other.netmask = "255.255.255.0";
        NetworkInterfaceInfo uplink; uplink.name = "eth104"; uplink.ip = "198.51.100.10"; uplink.netmask = "255.255.255.0";
        NetworkPageState n(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                ++launches;
                QFile file(path);
                if (!file.open(QIODevice::ReadOnly)) readError = file.errorString();
                else request = QJsonDocument::fromJson(file.readAll()).object();
                process->start(QCoreApplication::applicationFilePath(),
                               {"--fake-network-helper", "failure", path});
            }, [carrier, other, uplink] { return QVector<NetworkInterfaceInfo>{carrier, other, uplink}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n.ready() && !n.parametersFrozen());
        fillServer(&n); n.setField("directLink", true);
        const auto remote = deviceForIndex(&n, "channelIndex", 0); QVERIFY(!remote.isEmpty());
        n.setDeviceField(remote, "clientCard", "eth104");
        QVERIFY(setDeviceReceiver(&n, 1, "ip", "192.0.2.22"));
        QVERIFY(setDeviceReceiver(&n, 0, "directInterface", "eth2"));
        QVERIFY(setDeviceReceiver(&n, 1, "directInterface", "eth1"));
        n.setField("sync", true); n.setField("sntpIp", "192.0.2.90"); n.setField("sntpCard", "eth1");
        n.startServer(); QTRY_VERIFY(!n.busy());
        QVERIFY2(!n.preview().isEmpty(), qPrintable(n.serverMessage()));
        QVERIFY2(!n.parametersFrozen(), qPrintable(n.serverMessage()));
        n.confirmNetwork(true); QTRY_VERIFY(!n.busy());
        QCOMPARE(launches, 1); QVERIFY2(readError.isEmpty(), qPrintable(readError));
        QVERIFY(request.value("plan").toObject().value("direct").toBool());
        ReceiverNetworkPlan plan;
        QVERIFY(ReceiverNetworkPlanPolicy::decode(request.value("plan").toObject(), &plan));
        QVERIFY(plan.directIedOnly);
        QCOMPARE(plan.legs.size(), 1); QCOMPARE(plan.legs.first().carrier, QString("eth2"));
        const auto iedIp = n.ieds().first().toMap().value("ip").toString();
        QCOMPARE(plan.legs.first().addresses.first(), iedIp);
        QCOMPARE(plan.legs.first().mask, QString("255.255.255.255"));
        QVERIFY(!plan.legs.first().addresses.contains(carrier.ip));
        const auto sync = request.value("timeSync").toObject();
        QVERIFY(sync.value("enabled").toBool());
        QCOMPARE(sync.value("interface").toString(), QString("eth1"));
        QCOMPARE(sync.value("serverIp").toString(), QString("192.0.2.90"));
        QCOMPARE(Iec61850TimeSyncConfigPolicy::sourceAddress({true, "192.0.2.90", "eth1"}, plan), iedIp);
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
    void standaloneTimeSyncTransport()
    {
        QJsonObject request;
        QmlNetworkOperation operation(nullptr, [&](QProcess *process, const QString &path) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly)) request = QJsonDocument::fromJson(file.readAll()).object();
            process->start(QCoreApplication::applicationFilePath(), {"--fake-network-helper", "continuous", path});
        });
        QSignalSpy finished(&operation, &QmlNetworkOperation::finished);
        QSignalSpy status(&operation, &QmlNetworkOperation::timeSyncStatus);
        operation.startTimeSync({true, "192.0.2.1", {}});
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.takeFirst().first().toBool());
        QVERIFY(request.isEmpty());
        operation.startTimeSync({true, "192.0.2.1", "eth0"});
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(finished.first().first().toBool());
        QCOMPARE(request.value("standaloneTimeSync").toObject().value("interface").toString(), QString("eth0"));
        QVERIFY(!status.isEmpty());
        QVERIFY(!operation.busy());
        operation.stopTimeSync();
        QTest::qWait(20);
        QCOMPARE(finished.size(), 1);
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
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *n = network(imports); QTRY_VERIFY(n->ready() && !n->parametersFrozen());
        fillServer(n); n->setField("sync", false);
        n->setField("netcard", "test104");
        n->setField("ip", "192.0.2.10"); n->setField("mask", "255.255.255.0");
        if (n->channel104Supported()) QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1"));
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
        auto *channelScroll = find(window->contentItem(), "scv_network_devices"); QVERIFY(channelScroll);
        const auto toolbarFits = [&] {
            const QRectF scrollBounds(channelScroll->mapToScene(QPointF()), QSizeF(channelScroll->width(), channelScroll->height()));
            const QRectF barBounds(bar->mapToScene(QPointF()), QSizeF(bar->width(), bar->height()));
            const QRectF windowBounds(QPointF(0, 0), QSizeF(window->width(), window->height()));
            if (!bar->isVisible() || !start->isVisible() || barBounds.left() > scrollBounds.left() + 1
                || barBounds.right() < scrollBounds.right() - 1 || barBounds.bottom() > scrollBounds.top() + 1
                || !windowBounds.adjusted(-1, -1, 1, 1).contains(barBounds)) return false;
            for (const auto &name : {"btn_network_establish", "btn_network_data_flow", "btn_network_104_details", "btn_network_sessions"}) {
                auto *button = find(window->contentItem(), name);
                if (!button || !button->isVisible()) continue;
                const QRectF bounds(button->mapToScene(QPointF()), QSizeF(button->width(), button->height()));
                if (bounds.width() <= 0 || bounds.height() <= 0
                    || !barBounds.adjusted(-1, -1, 1, 1).contains(bounds)) return false;
            }
            return true;
        };
        window->resize(1600, 900);
        QTest::qWait(50);
        QCOMPARE(bar->height(), 64.0);
        QTRY_VERIFY(toolbarFits());
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog);
        auto *invalid = window->findChild<QObject *>("dlg_network_invalid_configuration"); QVERIFY(invalid);
        QQuickItem *invalidMessage = nullptr;
        int savingTransitions = 0; bool savingControlsValid = true;
        connect(n, &NetworkPageState::changed, &engine, [&] {
            if (!n->busy() || n->serverMessage() != QString("正在保存 61850 配置…")) return;
            ++savingTransitions;
            savingControlsValid &= !start->isEnabled() && start->property("text").toString() == QString("正在处理…");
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
        for (const auto &size : {QSize(1800, 1000), QSize(1440, 900)}) {
            window->resize(size); QTest::qWait(50);
            QTRY_VERIFY(toolbarFits());
            n->setField("netcard", ""); QTRY_VERIFY(start->isEnabled()); clickStart();
            QVERIFY(n->message().contains("网卡"));
            QTRY_VERIFY(invalid->property("visible").toBool());
            invalidMessage = find(window->contentItem(), "lbl_network_invalid_configuration"); QVERIFY(invalidMessage);
            QCOMPARE(invalidMessage->property("text").toString(), n->message());
            QVERIFY(QMetaObject::invokeMethod(invalid, "accept")); QTRY_VERIFY(!invalid->property("visible").toBool());
            QVERIFY(!feedback->isVisible());
            auto *firstSettings = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(firstSettings);
            if (firstSettings->property("visible").toBool()) {
                auto *cancel = window->findChild<QObject *>("btn_network_settings_cancel"); QVERIFY(cancel);
                QVERIFY(QMetaObject::invokeMethod(cancel, "clicked")); QTRY_VERIFY(!firstSettings->property("visible").toBool());
            }
            QVERIFY(!n->busy()); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->activeServer()); QVERIFY(!n->active104());
            n->setField("netcard", "test104"); n->setField("ip", "192.0.2.10"); n->setField("mask", "255.255.255.0");
            n->toggleAllIeds(); clickStart(); QVERIFY(n->serverMessage().contains("IED 模拟范围为空"));
            QTRY_VERIFY(invalid->property("visible").toBool());
            QCOMPARE(invalidMessage->property("text").toString(), n->serverMessage());
            QVERIFY(QMetaObject::invokeMethod(invalid, "accept")); QTRY_VERIFY(!invalid->property("visible").toBool());
            QVERIFY(!feedback->isVisible());
            auto *settingsDialog = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(settingsDialog);
            QTRY_VERIFY(settingsDialog->property("visible").toBool());
            QStringList selected;
            for (const auto &entry : n->ieds()) selected.append(entry.toMap().value("name").toString());
            QVERIFY(settingsDialog->setProperty("selected", selected));
            auto *save = window->findChild<QObject *>("btn_network_settings_save"); QVERIFY(save);
            QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
            QTRY_VERIFY(!settingsDialog->property("visible").toBool()); QTRY_VERIFY(!n->busy());
            QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size());
            auto *settingsResult = window->findChild<QObject *>("dlg_network_settings_result"); QVERIFY(settingsResult);
            QTRY_VERIFY(settingsResult->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(settingsResult, "accept"));
        }
        n->setField("ip", "192.0.2.999"); clickStart();
        QVERIFY(n->message().contains("本机 IPv4 地址"));
        QTRY_VERIFY(invalid->property("visible").toBool());
        QCOMPARE(invalidMessage->property("text").toString(), n->message());
        QVERIFY(QMetaObject::invokeMethod(invalid, "accept")); QTRY_VERIFY(!invalid->property("visible").toBool());
        QVERIFY(!feedback->isVisible());
        const auto focusName = n->channel104Supported() ? "le_network_device_104_0" : "le_network_shared_ip";
        auto *address = findVisible(window->contentItem(), focusName); QVERIFY(address); QTRY_VERIFY(address->hasActiveFocus());
        n->setField("ip", "192.0.2.10");
        QCOMPARE(n->fields().value("ip").toString(), QString("192.0.2.10"));
        const int beforeSave = savingTransitions; n->startServer();
        QVERIFY(savingTransitions > beforeSave); QVERIFY(savingControlsValid);
        QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->serverMessage()));
        QTRY_VERIFY(dialog->property("visible").toBool()); QVERIFY(!start->isEnabled()); QVERIFY(!n->active104());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(n->preview().isEmpty()); QVERIFY(!n->startupInProgress());
        QTRY_VERIFY(start->isEnabled()); QTRY_VERIFY(feedbackFits());
        const auto saved = f.rows("SELECT * FROM protocol_61850_config"); QVERIFY(!saved.isEmpty());
        const QString injectedError = QString("injected_61850_save_failure：保存失败，请检查数据库后重试。").repeated(4);
        QVERIFY(query.exec(QString("CREATE TRIGGER reject_server_feedback BEFORE UPDATE ON protocol_61850_config "
            "BEGIN SELECT RAISE(ABORT,'%1'); END").arg(injectedError)));
        n->setField("ip", "192.0.2.12"); n->startServer(); QTRY_VERIFY(!n->busy());
        QVERIFY(n->serverMessage().contains(injectedError)); QVERIFY(n->preview().isEmpty());
        auto *failure = window->findChild<QObject *>("dlg_network_operation_failure"); QVERIFY(failure);
        QTRY_VERIFY(failure->property("visible").toBool());
        QVERIFY(failure->property("message").toString().contains(injectedError));
        QVERIFY(!feedback->isVisible());
        QVERIFY(QMetaObject::invokeMethod(failure, "accept"));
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
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory()); WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports);
        QTRY_VERIFY(n->ready() && !n->parametersFrozen()); NetworkTestFixture::selectSeparateCards(n);
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *feedback = find(window->contentItem(), "lbl_network_startup_detail"); QVERIFY(feedback);
        auto *clientStatus = find(window->contentItem(), "grp_network_104_status"); QVERIFY(clientStatus);
        auto *serverStatus = find(window->contentItem(), "grp_network_61850_status"); QVERIFY(serverStatus);
        QCOMPARE(clientStatus->isVisible(), client);
        QCOMPARE(serverStatus->isVisible(), server);
        QVERIFY(!find(window->contentItem(), "footer_network_client")); QVERIFY(!find(window->contentItem(), "footer_network_server"));
        QString clientError;
        if (client) {
            QVERIFY(setDeviceChannel(n, 0, true, "999.0.2.1")); n->connect104();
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
            NetworkTestFixture::selectSeparateCards(n);
            n->setField("port104", peerServer.serverPort()); QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1"));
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
        auto snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        if (snapshot.client.deviceConfigJson.isEmpty()) {
            snapshot.client.deviceConfigJson = savedDeviceConfig(mode);
            QVERIFY(ChannelConfigRepository::saveUnified(f.directory.path(), snapshot.client, snapshot.server, server).isEmpty());
            snapshot = ChannelConfigRepository::read(f.directory.path()); QVERIFY(snapshot.error.isEmpty());
        }
        ChannelConfigStore configs; configs.setDatabase(f.db); QString saveError;
        auto savedServer = snapshot.server;
        savedServer.receiverNetworkJson.clear();
        savedServer.sntpServer = "192.0.2.249";
        QVERIFY2(configs.saveProtocol61850Config(1, savedServer, &saveError), qPrintable(saveError));
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(n->ready() && !n->busy() && !n->parametersFrozen());
        const auto emptyFields = n->fields();
        const auto emptyDevices = n->devices();
        const auto emptyReceivers = n->receivers();
        QCOMPARE(emptyFields.value("sntpIp").toString(), savedServer.sntpServer);
        imports.closeProject();

        // Both invalid text and well-formed but unsupported JSON behave just like no receiver JSON.
        for (const auto &badJson : {QStringLiteral("invalid receiver configuration"), QStringLiteral(R"({"version":999,"mode":"direct","receivers":[]})")}) {
            savedServer.receiverNetworkJson = badJson;
            QVERIFY2(configs.saveProtocol61850Config(1, savedServer, &saveError), qPrintable(saveError));
            imports.openProject(QUrl::fromLocalFile(f.directory.path()));
            QTRY_VERIFY(n->ready() && !n->busy() && !n->parametersFrozen());
            QCOMPARE(n->fields(), emptyFields);
            QCOMPARE(n->devices(), emptyDevices);
            QCOMPARE(n->receivers(), emptyReceivers);
            QVERIFY(n->message().isEmpty()); QVERIFY(n->clientMessage().isEmpty()); QVERIFY(n->serverMessage().isEmpty());
            QCOMPARE(configs.loadProtocol61850Config(1).receiverNetworkJson, badJson);
            if (badJson.startsWith(QLatin1String("invalid"))) imports.closeProject();
        }
        QVERIFY(showNetworkPage(window, workflow));
        auto *establish = findVisible(window->contentItem(), "btn_network_establish"); QVERIFY(establish);
        QVERIFY(!find(window->contentItem(), "btn_network_receiver_repair"));
        if (server) {
            fillServer(n);
            n->setField("sync", false);
            n->setField("netcard", client ? "test104" : "test61850");
            n->setField("ip", "192.0.2.10");
            n->setField("mask", "255.255.255.0");
            if (client) QVERIFY(setDeviceChannel(n, 0, true, "192.0.2.25"));
            for (const auto &ied : n->ieds()) n->selectIed(ied.toMap().value("name").toString(), false);
            QVERIFY(establish->property("enabled").toBool());
            QVERIFY(QMetaObject::invokeMethod(establish, "clicked"));
            QCOMPARE(n->serverMessage(), QString("当前 IED 模拟范围为空，请恢复工程范围。"));
            QVERIFY(!n->startupInProgress()); QVERIFY(!n->activeServer());
            QCOMPARE(configs.loadProtocol61850Config(1).receiverNetworkJson, savedServer.receiverNetworkJson);
            if (client) {
                // The combined startup uses only the fixture launcher; it cannot configure a real adapter.
                n->toggleAllIeds();
                if (n->receivers().size() > 1) QVERIFY(setDeviceReceiver(n, 1, "ip", "192.0.2.23"));
                QVERIFY(QMetaObject::invokeMethod(establish, "clicked"));
                QTRY_VERIFY2(configs.loadProtocol61850Config(1).receiverNetworkJson != savedServer.receiverNetworkJson, qPrintable(n->startupDetail()));
                QTRY_VERIFY(!n->busy() && !n->startupInProgress());
                Iec61850ReceiverConfig repaired;
                QVERIFY(Iec61850ReceiverConfigPolicy::decode(configs.loadProtocol61850Config(1).receiverNetworkJson, &repaired));
            }
        } else {
            QVERIFY(n->serverMessage().isEmpty());
            QTcpServer loopback; QVERIFY(loopback.listen(QHostAddress::LocalHost, 0));
            NetworkTestFixture::selectSeparateCards(n);
            n->setField("sync", false);
            n->setField("port104", loopback.serverPort()); QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1"));
            QVERIFY(establish->property("enabled").toBool());
            QVERIFY(QMetaObject::invokeMethod(establish, "clicked"));
            QTRY_VERIFY(loopback.hasPendingConnections());
            auto *peer = loopback.nextPendingConnection(); QVERIFY(peer); QTRY_VERIFY(peer->bytesAvailable() >= 6);
            QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
            peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
            QTRY_VERIFY(n->servicesReady());
            n->finishStopServices(); QTRY_VERIFY(!n->active104());
        }
        if (!client || !server)
            QCOMPARE(configs.loadProtocol61850Config(1).receiverNetworkJson, savedServer.receiverNetworkJson);
        imports.closeProject(); QVERIFY(n->message().isEmpty()); QVERIFY(warnings.isEmpty());
    }
    void qmlPage()
    {
        ProjectFixture f; QVERIFY(configure(f)); ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); auto *n = network(imports); QTRY_VERIFY(n->ready());
        fillServer(n); workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QVERIFY(showNetworkPage(window, workflow));
        auto *sntp = findVisible(window->contentItem(), "chk_network_sntp_new"); QVERIFY(sntp);
        QCOMPARE(sntp->property("checked").toBool(), n->fields().value("sync").toBool());
        n->setField("sync", true); QTRY_VERIFY(sntp->property("checked").toBool());
        auto *source = findVisible(window->contentItem(), "cmb_network_sntp_source"); QVERIFY(source);
        QCOMPARE(n->fields().value("sntpSide").toString(), QString("other"));
        n->setField("sync", false); QTRY_VERIFY(!sntp->property("checked").toBool());
        auto *addRemote = find(window->contentItem(), "btn_network_add_remote"); QVERIFY(addRemote && addRemote->isVisible());
        for (int count = 2; count <= 4; ++count) {
            QVERIFY(QMetaObject::invokeMethod(addRemote, "clicked")); QTRY_COMPARE(n->channelCount(), count);
            QVERIFY(!deviceForIndex(n, "channelIndex", count - 1).isEmpty());
        }
        QVERIFY(QMetaObject::invokeMethod(addRemote, "clicked")); QCOMPARE(n->channelCount(), 4);
        n->setCurrentDevice(deviceForIndex(n, "channelIndex", 2));
        QCOMPARE(n->fields().value("activeChannel").toInt(), 2);
        while (n->channelCount() > 1) n->removeDevice(deviceForIndex(n, "channelIndex", n->channelCount() - 1));
        QCOMPARE(n->channelCount(), 1);
        auto *addBackend = find(window->contentItem(), "btn_network_add_backend"); QVERIFY(addBackend && addBackend->isVisible());
        const int receiverCount = n->receivers().size();
        QVERIFY(QMetaObject::invokeMethod(addBackend, "clicked")); QCOMPARE(n->receivers().size(), receiverCount + 1);
        const auto backendId = deviceForIndex(n, "receiverIndex", receiverCount); QVERIFY(!backendId.isEmpty());
        n->removeDevice(backendId); QCOMPARE(n->receivers().size(), receiverCount);
        auto *dual = find(window->contentItem(), "btn_network_dual_new"); QVERIFY(dual);
        QVERIFY(QMetaObject::invokeMethod(dual, "clicked")); QVERIFY(n->fields().value("dual").toBool());
        auto *single = find(window->contentItem(), "btn_network_single_new"); QVERIFY(single);
        QVERIFY(QMetaObject::invokeMethod(single, "clicked")); QVERIFY(!n->fields().value("dual").toBool());
        auto *settings = find(window->contentItem(), "btn_network_settings"); QVERIFY(settings);
        QVERIFY(QMetaObject::invokeMethod(settings, "clicked"));
        auto *settingsDialog = window->findChild<QObject *>("dlg_network_settings"); QVERIFY(settingsDialog);
        QTRY_VERIFY(settingsDialog->property("visible").toBool());
        auto *settingsContent = settingsDialog->property("contentItem").value<QQuickItem *>(); QVERIFY(settingsContent);
        auto *port = find(settingsContent, "le_network_settings_port104"); QVERIFY(port && port->isVisible());
        const auto oldPort = n->fields().value("port104").toInt();
        QVERIFY(port->setProperty("text", "2504")); QVERIFY(QMetaObject::invokeMethod(port, "textEdited"));
        auto *settingsCancel = window->findChild<QObject *>("btn_network_settings_cancel"); QVERIFY(settingsCancel);
        QVERIFY(QMetaObject::invokeMethod(settingsCancel, "clicked")); QTRY_VERIFY(!settingsDialog->property("visible").toBool());
        QCOMPARE(n->fields().value("port104").toInt(), oldPort);
        QVERIFY(QMetaObject::invokeMethod(settings, "clicked")); QTRY_VERIFY(settingsDialog->property("visible").toBool());
        auto *serverTab = find(settingsContent, "btn_network_settings_61850"); QVERIFY(serverTab);
        QVERIFY(QMetaObject::invokeMethod(serverTab, "clicked"));
        auto *iedCount = find(settingsContent, "lbl_network_settings_ied_count"); QVERIFY(iedCount && iedCount->isVisible());
        QCOMPARE(settingsDialog->property("selected").toStringList().size(), n->ieds().size());
        auto *iedList = find(settingsContent, "lsv_network_settings_ieds"); QVERIFY(iedList);
        QTRY_COMPARE(iedList->property("count").toInt(), n->ieds().size());
        auto *iedAll = find(settingsContent, "chk_network_settings_ied_all"); QVERIFY(iedAll && iedAll->isVisible());
        QVERIFY(settingsDialog->setProperty("selected", QStringList{}));
        QVERIFY(iedCount->property("text").toString().contains("已选 0"));
        const auto originalSelection = n->fields().value("selectedCount").toInt();
        QCOMPARE(originalSelection, n->ieds().size());
        QVERIFY(QMetaObject::invokeMethod(settingsCancel, "clicked"));
        QCOMPARE(n->fields().value("selectedCount").toInt(), originalSelection);
        auto *scroll = find(window->contentItem(), "scv_network_devices"); QVERIFY(scroll);
        auto *bar = find(window->contentItem(), "bar_network_startup"); QVERIFY(bar);
        auto *start = find(window->contentItem(), "btn_network_establish"); QVERIFY(start);
        auto *flick = qobject_cast<QQuickItem *>(scroll->property("contentItem").value<QObject *>()); QVERIFY(flick);
        window->resize(1200, 650); QTRY_COMPARE(window->size(), QSize(1200, 650));
        QTest::qWait(100); QCoreApplication::processEvents();
        QTRY_VERIFY(flick->property("contentHeight").toReal() > flick->height());
        const auto barPosition = bar->mapToScene(QPointF());
        QVERIFY(flick->setProperty("contentY", 80)); QCoreApplication::processEvents();
        QVERIFY(flick->property("contentY").toReal() > 0);
        QCOMPARE(bar->mapToScene(QPointF()), barPosition);
        QVERIFY(!find(window->contentItem(), "bar_workflow_status")->isVisible());
        for (const auto &size : {QSize(1920, 1000), QSize(1100, 650), QSize(820, 600)}) {
            window->resize(size); QTest::qWait(50);
            const QRectF bounds(start->mapToScene(QPointF()), QSizeF(start->width(), start->height()));
            QVERIFY(start->isVisible()); QVERIFY(QRectF(QPointF(), size).contains(bounds));
        }
        n->toggleAllIeds(); QCOMPARE(n->fields().value("selectedCount").toInt(), 0);
        n->startServer(); QVERIFY(n->preview().isEmpty()); QVERIFY(!n->message().isEmpty());
        n->toggleAllIeds(); QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size());
        QVERIFY(n->ieds().size() > 1);
        n->selectIed(n->ieds().first().toMap().value("name").toString(), false);
        QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size() - 1);
        n->toggleAllIeds(); QCOMPARE(n->fields().value("selectedCount").toInt(), n->ieds().size());
        QVERIFY(setDeviceChannel(n, 0, true, "127.0.0.1"));
        n->startServer(); QTRY_VERIFY(!n->busy()); QVERIFY2(!n->preview().isEmpty(), qPrintable(n->message()));
        auto *dialog = window->findChild<QObject *>("dlg_network_preview"); QVERIFY(dialog); QTRY_VERIFY(dialog->property("visible").toBool());
        auto *cancel = find(window->contentItem(), "btn_network_preview_cancel"); QVERIFY(cancel);
        auto *confirm = find(window->contentItem(), "btn_network_preview_confirm"); QVERIFY(confirm);
        auto *details = find(window->contentItem(), "txb_network_preview"); QVERIFY(details);
        QVERIFY(details->property("text").toString().contains("为什么需要这些网络配置"));
        QCOMPARE(confirm->property("text").toString(), QString("确认并建立通道"));
        QVERIFY(cancel->mapToScene(QPointF()).x() > window->width() / 2);
        const auto capture = qEnvironmentVariable("PMG_QML_NETWORK_CAPTURE");
        if (!capture.isEmpty()) { QTest::qWait(100); QVERIFY(window->grabWindow().save(capture + ".applydialog.png")); }
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked")); QVERIFY(n->preview().isEmpty());
        workflow.setTheme(2); QCoreApplication::processEvents(); workflow.setTheme(0);
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(n->ready());
        workflow.setCurrentPage(2); QCOMPARE(n->channelCount(), 1);
        QCOMPARE(n->channels()[0].toMap().value("ip").toString(), QString("127.0.0.1"));
        if (!capture.isEmpty()) { QTest::qWait(100); QVERIFY(window->grabWindow().save(capture)); }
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
