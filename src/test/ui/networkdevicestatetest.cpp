#include "test/projectdata/qmlimportfixture.h"
#include "test/ui/networktestfixture.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "store/configuration/channelconfigstore.h"
#include "platform/network/common/receivernetworkhelper.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include "ui/qml/states/masterstationpointmatchstate.h"
#include "ui/qml/states/qmlpointmatchtransport.h"
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpServer>
#include <QStandardPaths>
#include <QDir>
#include <QLockFile>
#include <powercomm/iec104/iec104client.h>

class NetworkDeviceStateTest : public QObject
{
    Q_OBJECT
    static bool configure(ProjectFixture &fixture, const QString &mode)
    {
        if (!fixture.init() || !fixture.importScd()) return false;
        ChannelConfigStore store; store.setDatabase(fixture.db);
        if (!store.createTables()) return false;
        QSqlQuery query(fixture.db);
        query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode);
        return query.exec();
    }
    static QVariantMap byId(NetworkPageState *state, const QString &id)
    {
        for (const auto &value : state->devices())
            if (value.toMap().value("id").toString() == id) return value.toMap();
        return {};
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }
    void combinedPreludeStopsAtFailuresAndCancellation()
    {
        for (const auto &outcome : {QString("success"), QString("104-failure"), QString("sync-failure"),
                                    QString("cancel-104"), QString("cancel-sync")}) {
            QStringList calls;
            const ReceiverNetworkHelper::CombinedPrelude operations{
                [&] { calls << "104"; return outcome == "104-failure" ? QString("104 failed") : QString(); },
                [&] { calls << "sync"; return outcome == "sync-failure" ? QString("sync failed") : QString(); },
                [&](const QString &stage) { calls << "advance-" + stage; return outcome != "cancel-" + (stage == "timesync" ? QString("sync") : stage); }};
            const auto error = ReceiverNetworkHelper::runCombinedPrelude(true, true, operations);
            if (outcome == "success") {
                QVERIFY(error.isEmpty()); QCOMPARE(calls, QStringList({"104", "advance-104", "sync", "advance-timesync"}));
            } else {
                QVERIFY(!error.isEmpty());
                if (outcome == "104-failure") QCOMPARE(calls, QStringList({"104"}));
                if (outcome == "cancel-104") QCOMPARE(calls, QStringList({"104", "advance-104"}));
                if (outcome == "sync-failure") QCOMPARE(calls, QStringList({"104", "advance-104", "sync"}));
                if (outcome == "cancel-sync") QCOMPARE(calls, QStringList({"104", "advance-104", "sync", "advance-timesync"}));
            }
        }
    }
    void pure104NetworkAndTimeSyncUseOneHelper()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_simulation"));
        const auto local = NetworkTestFixture::localAddress(); QVERIFY(!local.isEmpty());
        NetworkInterfaceInfo card; card.name = "up0"; card.ip = local; card.netmask = "255.255.255.255"; card.valid = true;
        QTcpServer peer; QVERIFY(peer.listen(QHostAddress::AnyIPv4, 0));
        QList<QJsonObject> requests;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile file(path); if (file.open(QIODevice::ReadOnly)) requests.append(QJsonDocument::fromJson(file.readAll()).object());
                process->start("/bin/sh", {"-c", "printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"104\"}'; read a; test \"$a\" = continue || exit 1; printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"timesync\"}'; read a; test \"$a\" = continue || exit 1; printf '%s\\n' '{\"event\":\"ready\",\"feedback\":{\"timeSync\":{\"success\":true}}}'; read a"});
            }, [card] { return QVector<NetworkInterfaceInfo>{card}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(state.ready());
        state.setField("clientCard", card.name); state.setField("port104", peer.serverPort());
        state.setDeviceField(state.devices().first().toMap().value("id").toString(), "ip104", "127.0.0.1");
        state.setField("sync", true); state.setField("sntpSide", "other");
        state.setField("sntpIp", "192.0.2.2"); state.setField("sntpCard", card.name);
        state.establishChannels();
        QTRY_COMPARE_WITH_TIMEOUT(requests.size(), 1, 10000);
        QVERIFY(requests.first().value("combined104Only").toBool());
        QVERIFY(requests.first().value("standaloneTimeSync").toObject().value("enabled").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(peer.hasPendingConnections(), 10000);
        QVERIFY(state.timeSyncStatus().contains("对时成功"));
    }
    void combinedHelperRejectsMissingOrOutOfOrderStages_data()
    {
        QTest::addColumn<QString>("script");
        QTest::newRow("missing") << QString("exit 0");
        QTest::newRow("out-of-order") << QString("printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"timesync\"}'; read reply; exit 0");
    }
    void combinedHelperRejectsMissingOrOutOfOrderStages()
    {
        QFETCH(QString, script);
        QmlNetworkOperation operation(nullptr, [&](QProcess *process, const QString &) { process->start("/bin/sh", {"-c", script}); });
        QSignalSpy finished(&operation, &QmlNetworkOperation::finished);
        operation.startCombined104({{"test0", "192.0.2.10", "255.255.255.0", {}}}, {true, "192.0.2.2", "test0"});
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        QVERIFY(!finished.first().at(0).toBool());
        QVERIFY(finished.first().at(2).toString().contains("未完成"));
    }
    void helperRejectsInvalidCombinedRequestsBeforeNetworkChanges()
    {
        const QJsonObject sync{{"version", 1}, {"enabled", true}, {"serverIp", "192.0.2.2"}, {"interface", "test0"}};
        const QJsonArray invalidRows{QJsonObject{{"interface", "test0"}, {"ip", "bad"}, {"mask", "255.255.255.0"}, {"gateway", ""}}};
        const QList<QJsonObject> requests{
            {{"combined104Only", true}, {"static104Batch", QJsonArray{}}, {"standaloneTimeSync", sync}},
            {{"combined104Only", true}, {"static104Batch", invalidRows}, {"standaloneTimeSync", sync}},
            {{"combined", true}, {"restore", false}, {"static104Batch", invalidRows}, {"plan", QJsonObject{}},
             {"timeSync", QJsonObject{}}, {"independentTimeSync", sync}}};
        for (const auto &request : requests) {
            QTemporaryFile file; QVERIFY(file.open());
            const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
            QCOMPARE(file.write(data), qint64(data.size())); QVERIFY(file.flush());
            QVERIFY(runReceiverNetworkHelper(file.fileName()) != 0);
        }
    }
    void modeDefaults_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<QStringList>("roles");
        QTest::newRow("station") << QString("station_remote_check") << QStringList({"remote", "backend"});
        QTest::newRow("simulation") << QString("master_station_simulation") << QStringList({"remote"});
        QTest::newRow("master") << QString("master_station_point_match") << QStringList({"master", "remote"});
        QTest::newRow("sequence") << QString("sequence_forwarding") << QStringList({"remote", "backend"});
    }
    void modeDefaults()
    {
        QFETCH(QString, mode); QFETCH(QStringList, roles);
        ProjectFixture fixture; QVERIFY(configure(fixture, mode));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *state = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(state);
        QTRY_VERIFY(state->ready() && !state->busy());
        QCOMPARE(state->devices().size(), roles.size());
        QSet<QString> ids;
        for (int i = 0; i < roles.size(); ++i) {
            const auto row = state->devices().at(i).toMap();
            QCOMPARE(row.value("role").toString(), roles.at(i));
            const auto id = row.value("id").toString(); QVERIFY(!id.isEmpty()); QVERIFY(!ids.contains(id)); ids.insert(id);
            QVERIFY(row.value("ip104").toString().isEmpty()); QVERIFY(row.value("ip").toString().isEmpty());
        }
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM iec104_config").toInt(), 0);
    }
    void identityAndDraft()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_simulation"));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *state = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(state);
        QTRY_VERIFY(state->ready() && !state->busy());
        const auto first = state->devices().first().toMap().value("id").toString();
        state->addDevice("remote"); const auto added = state->devices().last().toMap().value("id").toString();
        QVERIFY(added != first); state->setDeviceField(added, "ip104", "192.0.2.22");
        state->setCurrentDevice(added); QVERIFY(byId(state, added).value("current").toBool());
        state->removeDevice(first); QCOMPARE(byId(state, added).value("ip104").toString(), QString("192.0.2.22"));
        QVERIFY(byId(state, added).value("current").toBool());
        state->removeDevice(added); QVERIFY(!byId(state, added).isEmpty());
        const auto original = state->fields().value("port104");
        auto draft = state->configurationDraft(); auto fields = draft.value("fields").toMap(); fields["port104"] = 2504;
        draft["fields"] = fields; QCOMPARE(state->fields().value("port104"), original);
        QVERIFY(state->applyConfigurationDraft(draft)); QCOMPARE(state->fields().value("port104").toInt(), 2504);
        fields["port104"] = 0; draft["fields"] = fields; QVERIFY(!state->applyConfigurationDraft(draft));
        QCOMPARE(state->fields().value("port104").toInt(), 2504);
    }
    void configurationLoadFailureIsReported()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_simulation"));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *state = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(state);
        QTRY_VERIFY(state->ready() && !state->busy());
        QSqlQuery query(fixture.db); QVERIFY(query.exec("DROP TABLE iec104_config"));
        QSignalSpy failures(state, &NetworkPageState::networkOperationFailed);
        QVERIFY(QMetaObject::invokeMethod(&imports, "projectChanged"));
        QTRY_COMPARE(failures.size(), 1);
        QVERIFY(!state->ready());
        QCOMPARE(failures.first().at(0).toString(), QString("通道配置加载失败"));
        QVERIFY(!failures.first().at(1).toString().isEmpty());
    }
    void saveReopenAndLock()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_simulation"));
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *state = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(state);
        QTRY_VERIFY(state->ready() && !state->busy());
        NetworkTestFixture::selectSeparateCards(state);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const auto id = state->devices().first().toMap().value("id").toString();
        state->setDeviceField(id, "ip104", "127.0.0.1"); state->setField("port104", server.serverPort());
        QSignalSpy saved(state, &NetworkPageState::configurationSaved);
        state->connect104(); QTRY_COMPARE(saved.size(), 1); QTRY_VERIFY(server.hasPendingConnections());
        state->setDeviceField(id, "ip104", "192.0.2.77");
        QCOMPARE(byId(state, id).value("ip104").toString(), QString("127.0.0.1"));
        auto draft = state->configurationDraft(); QVERIFY(!state->applyConfigurationDraft(draft));
        state->disconnect104(); QTRY_VERIFY(!state->active104() && !state->busy());
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state->ready() && !state->busy());
        QCOMPARE(byId(state, id).value("ip104").toString(), QString("127.0.0.1"));
    }
    void settingsSaveFailureRestoresState()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "station_remote_check"));
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *state = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(state);
        QTRY_VERIFY(state->ready() && !state->busy());
        const auto original = state->configurationDraft();
        QVERIFY(!original.value("selectedIeds").toStringList().isEmpty());
        auto draft = original;
        auto fields = draft.value("fields").toMap(); fields["port104"] = 2504;
        draft["fields"] = fields; draft["selectedIeds"] = QStringList{};
        QSignalSpy finished(state, &NetworkPageState::settingsSaveFinished);
        QSignalSpy saved(state, &NetworkPageState::configurationSaved);
        QLockFile lock(QDir(fixture.directory.path()).filePath(".qmlimport.lock")); QVERIFY(lock.tryLock());
        QVERIFY(state->applyConfigurationDraft(draft));
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.at(0).at(0).toString().isEmpty());
        QCOMPARE(saved.size(), 0);
        QCOMPARE(state->configurationDraft(), original);
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM iec104_config").toInt(), 0);
        lock.unlock();
        QVERIFY(state->applyConfigurationDraft(draft));
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(finished.at(1).at(0).toString().isEmpty());
        QCOMPARE(saved.size(), 1);
        QCOMPARE(state->fields().value("port104").toInt(), 2504);
        QCOMPARE(state->fields().value("selectedCount").toInt(), 0);
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state->ready() && !state->busy());
        QCOMPARE(state->fields().value("port104").toInt(), 2504);
        QCOMPARE(state->fields().value("selectedCount").toInt(), 0);
    }
    void emptyIedSelectionSurvives104Save()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "station_remote_check"));
        QVERIFY(!NetworkTestFixture::localAddress().isEmpty());
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, NetworkTestFixture::factory());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *state = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(state);
        QTRY_VERIFY(state->ready() && !state->busy());
        QVERIFY(state->fields().value("selectedCount").toInt() > 0);
        state->toggleAllIeds(); QCOMPARE(state->fields().value("selectedCount").toInt(), 0);
        NetworkTestFixture::selectSeparateCards(state); state->setField("sync", false);
        const auto remote = state->devices().first().toMap().value("id").toString();
        state->setDeviceField(remote, "ip104", "127.0.0.1");
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        state->setField("port104", server.serverPort());
        QSignalSpy saved(state, &NetworkPageState::configurationSaved);
        state->connect104(); QTRY_COMPARE(saved.size(), 1); QTRY_VERIFY(server.hasPendingConnections());
        state->finishStopServices(); QTRY_VERIFY(!state->active104() && !state->busy());
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state->ready() && !state->busy());
        QCOMPARE(state->fields().value("selectedCount").toInt(), 0);
    }
    void directCarrierBasisSurvivesUnchangedSave()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_point_match"));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10)"));
        NetworkInterfaceInfo down; down.name = "down0";
        NetworkInterfaceInfo alternate; alternate.name = "down1";
        NetworkInterfaceInfo up; up.name = "up0"; up.ip = "198.51.100.10"; up.netmask = "255.255.255.0";
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [](QProcess *process, const QString &) { process->start("/bin/false", {}); },
            [=] { return QVector<NetworkInterfaceInfo>{up, down, alternate}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !state.busy());
        state.setField("directLink", true); state.setField("sync", false);
        QString remote, master;
        for (const auto &entry : state.devices()) {
            const auto row = entry.toMap();
            if (row.value("role") == "remote") remote = row.value("id").toString();
            if (row.value("role") == "master") master = row.value("id").toString();
        }
        QVERIFY(!remote.isEmpty()); QVERIFY(!master.isEmpty());
        state.setDeviceField(remote, "directInterface", "down0");
        state.setDeviceField(remote, "ip", "192.0.2.21");
        state.setDeviceField(master, "clientCard", "up0");
        state.setDeviceField(master, "clientIp", "198.51.100.10");
        state.setDeviceField(master, "clientMask", "255.255.255.0");
        state.setDeviceField(master, "ip104", "198.51.100.20");
        state.startServer(); QTRY_VERIFY(!state.busy());
        QVERIFY2(!state.preview().isEmpty(), qPrintable(state.serverMessage()));
        state.confirmNetwork(false);
        auto readCarrier = [&] {
            const auto snapshot = ChannelConfigRepository::readUnified(fixture.directory.path());
            return QJsonDocument::fromJson(snapshot.server.receiverNetworkJson.toUtf8()).object().value("directCarrier").toObject();
        };
        const auto carrier = readCarrier(); QCOMPARE(carrier.value("interface").toString(), QString("down0"));
        QSignalSpy saved(&state, &NetworkPageState::configurationSaved);
        QVERIFY(state.applyConfigurationDraft(state.configurationDraft())); QTRY_COMPARE(saved.size(), 1);
        QCOMPARE(readCarrier(), carrier);
        state.connect104(); QTRY_COMPARE(saved.size(), 2); QTRY_VERIFY(!state.busy());
        QCOMPARE(readCarrier(), carrier);
        state.setDeviceField(remote, "directInterface", "down1");
        QVERIFY(state.applyConfigurationDraft(state.configurationDraft())); QTRY_COMPARE(saved.size(), 3);
        QVERIFY(readCarrier().isEmpty());
        state.setDeviceField(remote, "directInterface", "down0");
        state.startServer(); QTRY_VERIFY(!state.busy()); QVERIFY(!state.preview().isEmpty()); state.confirmNetwork(false);
        QVERIFY(!readCarrier().isEmpty());
        state.toggleAllIeds(); QVERIFY(state.applyConfigurationDraft(state.configurationDraft()));
        QTRY_VERIFY(!state.busy()); QVERIFY(readCarrier().isEmpty());
        state.toggleAllIeds();
        state.startServer(); QTRY_VERIFY(!state.busy()); QVERIFY(!state.preview().isEmpty()); state.confirmNetwork(false);
        QVERIFY(!readCarrier().isEmpty());
        ProjectStore projects; projects.setDatabase(fixture.db);
        QVERIFY(projects.saveProjectFile(1, "2", "new.scd", fixture.scd()) > 0);
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !state.busy());
        QVERIFY(state.applyConfigurationDraft(state.configurationDraft())); QTRY_VERIFY(!state.busy());
        QVERIFY(readCarrier().isEmpty());
    }
    void directBatch_data()
    {
        QTest::addColumn<QString>("outcome");
        QTest::newRow("success") << QString("success");
        QTest::newRow("failure") << QString("failure");
        QTest::newRow("cancel") << QString("cancel");
    }
    void sharedNetworkRestoredAfterDirectLink_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("station") << QString("station_remote_check");
        QTest::newRow("master") << QString("master_station_point_match");
    }
    void sharedNetworkRestoredAfterDirectLink()
    {
        QFETCH(QString, mode);
        ProjectFixture fixture; QVERIFY(configure(fixture, mode));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10)"));
        NetworkInterfaceInfo shared; shared.name = "shared0"; shared.ip = "192.0.2.10";
        shared.netmask = "255.255.255.0"; shared.gateway = "192.0.2.1";
        NetworkInterfaceInfo direct; direct.name = "up0"; direct.ip = "198.51.100.22";
        direct.netmask = "255.255.255.128";
        QJsonObject request;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile file(path);
                if (file.open(QIODevice::ReadOnly)) request = QJsonDocument::fromJson(file.readAll()).object();
                process->start("/bin/false", {});
            }, [=] { return QVector<NetworkInterfaceInfo>{shared, direct}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !state.parametersFrozen());
        state.setField("clientCard", direct.name);
        QCOMPARE(state.fields().value("netcard").toString(), direct.name);
        QCOMPARE(state.fields().value("ip").toString(), direct.ip);
        state.setField("clientMask", "255.255.255.192");
        QCOMPARE(state.fields().value("mask").toString(), QString("255.255.255.192"));
        state.setField("netcard", shared.name);
        QCOMPARE(state.fields().value("gateway").toString(), shared.gateway);
        const auto devices = state.devices();
        const auto uplink = devices.first().toMap().value("id").toString();
        state.setDeviceField(uplink, "ip104", "198.51.100.50");
        for (const auto &entry : devices) {
            const auto row = entry.toMap();
            if (row.value("receiverIndex").toInt() >= 0)
                state.setDeviceField(row.value("id").toString(), "ip",
                    QString("192.0.2.%1").arg(50 + row.value("receiverIndex").toInt()));
        }
        state.setField("directLink", true);
        state.setDeviceField(uplink, "clientCard", direct.name);
        state.setDeviceField(uplink, "clientGateway", "198.51.100.1");
        state.setField("directLink", false);
        QCOMPARE(state.fields().value("clientCard").toString(), shared.name);
        QCOMPARE(state.fields().value("clientIp").toString(), shared.ip);
        QCOMPARE(state.fields().value("clientMask").toString(), shared.netmask);
        QCOMPARE(state.fields().value("clientGateway").toString(), shared.gateway);
        state.setField("gateway", "192.0.2.2");
        state.establishChannels();
        QTRY_VERIFY_WITH_TIMEOUT(!request.isEmpty() && !state.busy(), 5000);
        const auto batch = request.value("static104Batch").toArray();
        const auto legs = request.value("plan").toObject().value("legs").toArray();
        QCOMPARE(batch.size(), 1); QCOMPARE(legs.size(), 1);
        const auto client = batch.first().toObject(), server = legs.first().toObject();
        QCOMPARE(client.value("interface").toString(), shared.name);
        QCOMPARE(server.value("carrier").toString(), shared.name);
        QCOMPARE(client.value("gateway").toString(), QString("192.0.2.2"));
        QCOMPARE(client.value("gateway"), server.value("gateway"));
        imports.closeProject(); imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !state.parametersFrozen());
        state.setField("directLink", true);
        QCOMPARE(state.fields().value("clientCard").toString(), direct.name);
        QCOMPARE(state.fields().value("clientIp").toString(), direct.ip);
        QCOMPARE(state.fields().value("clientMask").toString(), direct.netmask);
        QCOMPARE(state.fields().value("clientGateway").toString(), QString("198.51.100.1"));
        state.setField("directLink", false);
        QCOMPARE(state.fields().value("clientGateway").toString(), QString("192.0.2.2"));
    }
    void directBatch()
    {
        QFETCH(QString, outcome);
        ProjectFixture fixture; QVERIFY(configure(fixture, "station_remote_check"));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10),ip_b='198.51.100.'||(id+10)"));
        QVector<NetworkInterfaceInfo> cards;
        for (const auto &name : {"up0", "up1", "down0", "down1", "down2"}) {
            NetworkInterfaceInfo card; card.name = name; card.ip = "203.0.113.99"; card.netmask = "255.255.255.0";
            cards.append(card);
        }
        QList<QJsonObject> requests;
        ImportPageState imports;
        ManagedNetworkRecoverySnapshot recovery;
        recovery.resources.append(QStringLiteral("旧网络资源"));
        NetworkPageState state(&imports, [&] { return recovery; },
            [&](QProcess *process, const QString &path) {
                QFile file(path);
                if (file.open(QIODevice::ReadOnly)) requests.append(QJsonDocument::fromJson(file.readAll()).object());
                recovery = {};
                if (outcome == "cancel") process->start("/bin/sleep", {"0.5"});
                else process->start(outcome == "success" ? "/bin/true" : "/bin/false", {});
            }, [&] { return cards; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !state.busy());
        QVERIFY(state.recoveryPending());
        state.setField("directLink", true); state.setField("sync", false);
        const auto first = state.devices().first().toMap().value("id").toString();
        for (const auto &item : state.devices()) {
            const auto row = item.toMap();
            if (row.value("role") == "backend") {
                const auto id = row.value("id").toString();
                state.setDeviceField(id, "directInterface", "down2");
                state.setDeviceField(id, "localIp", "192.0.4.10");
                state.setDeviceField(id, "localMask", "255.255.255.0");
                state.setDeviceField(id, "ip", "192.0.4.20");
            }
        }
        state.addDevice("remote");
        const auto second = state.devices().last().toMap().value("id").toString();
        QVERIFY(first != second);
        for (int i = 0; i < 2; ++i) {
            const auto id = i == 0 ? first : second;
            state.setDeviceField(id, "clientCard", QString("up%1").arg(i));
            state.setDeviceField(id, "clientIp", QString("198.51.%1.10").arg(100 + i));
            state.setDeviceField(id, "clientMask", "255.255.255.0");
            state.setDeviceField(id, "ip104", QString("198.51.%1.20").arg(100 + i));
            state.setDeviceField(id, "directInterface", QString("down%1").arg(i));
            state.setDeviceField(id, "localIp", QString("192.0.%1.10").arg(2 + i));
            state.setDeviceField(id, "localMask", "255.255.255.0");
            state.setDeviceField(id, "ip", QString("192.0.%1.20").arg(2 + i));
        }
        if (outcome == "cancel") state.establishChannels(); else state.connect104();
        QTRY_COMPARE_WITH_TIMEOUT(requests.size(), 1, 10000);
        const auto batch = requests.first().value("static104Batch").toArray();
        QCOMPARE(batch.size(), 2);
        QCOMPARE(batch.at(0).toObject().value("interface").toString(), QString("up0"));
        QCOMPARE(batch.at(1).toObject().value("interface").toString(), QString("up1"));
        QCOMPARE(batch.at(0).toObject().value("ip").toString(), QString("198.51.100.10"));
        QCOMPARE(batch.at(1).toObject().value("ip").toString(), QString("198.51.101.10"));
        if (outcome == "cancel") state.cancelEstablishChannels();
        QTRY_VERIFY_WITH_TIMEOUT(!state.busy(), 10000);
        QVERIFY(!state.recoveryPending());
        const auto clients = state.findChildren<PowerComm::Iec104::Iec104Client *>();
        if (outcome == "success") {
            QCOMPARE(clients.size(), 2);
            QCOMPARE(clients.at(0)->localAddress(), QString("198.51.100.10"));
            QCOMPARE(clients.at(1)->localAddress(), QString("198.51.101.10"));
        } else {
            QVERIFY(clients.isEmpty()); QVERIFY(!state.activeServer()); QCOMPARE(requests.size(), 1);
        }
    }
#ifdef Q_OS_LINUX
    void masterReceiverSessionsFollowConfiguredNetworkLegs()
    {
        ProjectFixture fixture; QVERIFY(configure(fixture, "master_station_point_match"));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10),ip_b='198.51.100.'||(id+10)"));
        MasterStationPointMatchStore taskStore;
        taskStore.setDatabase(fixture.db);
        QVERIFY(taskStore.createTables());
        const auto scdId = fixture.scalar("SELECT id FROM scd_point ORDER BY id LIMIT 1").toInt();
        const auto reference = fixture.scalar("SELECT reference FROM scd_point WHERE id=" + QString::number(scdId)).toString();
        PointTableStore points; points.setDatabase(fixture.db);
        const int rcdId = points.saveRcdPoint(1, 1, 7, PointType::YX, "遥信", "", "", reference, 0, true, "");
        const int masterId = points.saveMasterPoint(1, 101, "主站遥信", "", PointType::YX, 7, 1, 1);
        MappingStore mapping; mapping.setDatabase(fixture.db);
        QVERIFY(rcdId > 0 && masterId > 0 && mapping.savePointMapping(1, scdId, rcdId, masterId, 0, 1, "AUTO") > 0);
        ProjectStore files; files.setDatabase(fixture.db);
        QVERIFY(files.saveProjectFile(2, "1", "points.rcd", fixture.rcd()) > 0);
        QVERIFY(files.saveProjectFile(4, "1", "master.xlsx", fixture.master()) > 0);

        const auto local = NetworkTestFixture::localAddress();
        QVERIFY(!local.isEmpty());
        NetworkInterfaceInfo shared; shared.name = "shared0"; shared.ip = local;
        shared.netmask = "255.255.255.255";
        QTcpServer peer104; QVERIFY(peer104.listen(QHostAddress::LocalHost, 0));
        QString socketError;
        ImportPageState imports(nullptr, nullptr, nullptr, nullptr, nullptr, [&](ImportPageState *owner) {
            return new NetworkPageState(owner, [] { return ManagedNetworkRecoverySnapshot{}; },
                [&](QProcess *process, const QString &path) {
                    QFile file(path);
                    if (file.open(QIODevice::ReadOnly)) {
                        const auto socketPath = QJsonDocument::fromJson(file.readAll()).object().value("socket").toString();
                        if (!socketPath.isEmpty())
                            PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, socketPath, &socketError);
                    } else socketError = file.errorString();
                    process->start(socketError.isEmpty() ? "/bin/true" : "/bin/false", {});
                }, [shared] { return QVector<NetworkInterfaceInfo>{shared}; });
        });
        auto &state = *qobject_cast<NetworkPageState *>(imports.network());
        auto &task = *qobject_cast<MasterStationPointMatchState *>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !state.parametersFrozen());
        state.setField("netcard", shared.name);
        state.setField("dual", true);
        state.setField("ipB", "198.51.100.10");
        state.setField("port104", peer104.serverPort());
        state.setField("sync", false);
        state.setDeviceField(state.devices().first().toMap().value("id").toString(), "ip104", "127.0.0.1");
        const auto remote = state.devices().last().toMap().value("id").toString();
        state.setDeviceField(remote, "ip", "192.0.2.21");
        state.setDeviceField(remote, "ipB", "198.51.100.21");
        using PowerComm::Iec61850::AssociationInfo;
        using Server = PowerComm::Iec61850::Iec61850Server;
        const AssociationInfo a{11, "192.0.2.21", "192.0.2.11", "IED1", "A", "S1"};
        const AssociationInfo b{12, "198.51.100.21", "198.51.100.11", "IED1", "B", "S1"};
        const AssociationInfo secondIed{15, a.remoteIp, "192.0.2.12", "IED2", "A", "S1"};
        QmlPointMatchTransport adapter(&state);
        connect(&state, &NetworkPageState::serverAvailable, &state, [&] {
            auto *server = state.server();
            connect(server, &Server::stateChanged, &state, [&, server](Server::ServerState serverState) {
                if (serverState != Server::Starting) return;
                // The MMS worker can deliver Association events before the Running notification.
                QVERIFY(!server->isRunning());
                server->associationConnected(a);
                server->associationConnected(secondIed);
                QVERIFY(!adapter.hasRequiredReportReceivers());
            });
        });
        state.startServer(); QTRY_VERIFY(!state.busy()); QVERIFY2(!state.preview().isEmpty(), qPrintable(state.message()));
        state.confirmNetwork(true); QTRY_VERIFY(!state.busy());
        QVERIFY2(socketError.isEmpty(), qPrintable(socketError));
        QTRY_VERIFY2(adapter.is61850ServerRunning(), qPrintable(state.serverMessage()));
        QCOMPARE(state.sessions().size(), 2);
        QCOMPARE(adapter.mmsSessionSnapshot().size(), 2);
        QCOMPARE(state.serverConnectionStatus(), QString("远动机已接入"));
        QVERIFY(adapter.is61850PointChannelReady("Gate.LD0.IED1.netAErr", PointType::YX));
        QVERIFY(adapter.is61850PointChannelReady("Gate.LD0.IED2.netAErr", PointType::YX));
        state.connect104();
        QTRY_VERIFY(peer104.hasPendingConnections());
        auto *peer = peer104.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() >= 6);
        QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000"));
        QTRY_VERIFY(adapter.is104Connected());

        auto monitor = a; monitor.associationId = 13; monitor.remoteIp = "192.0.2.42";
        auto wrongLeg = b; wrongLeg.associationId = 14; wrongLeg.remoteIp = a.remoteIp;
        auto *server = state.server(); QVERIFY(server);
        QTRY_VERIFY(task.canStart());
        server->associationDisconnected(secondIed);
        QVERIFY(task.canStart());
        server->associationDisconnected(a);
        QVERIFY(!task.canStart());
        QVERIFY(task.startHint().contains("当前没有 61850 客户端接入"));
        QVERIFY(!task.startHint().contains("不匹配"));
        server->associationConnected(monitor);
        server->associationConnected(wrongLeg);
        QCOMPARE(state.sessions().size(), 2);
        QVERIFY(!adapter.hasRequiredReportReceivers());
        QVERIFY(adapter.mmsSessionSnapshot().isEmpty());
        QCOMPARE(state.serverConnectionStatus(), QString("远动机未接入"));
        QCOMPARE(state.serverConnectionPhase(), QString("neutral"));
        QVERIFY(!task.canStart());
        const auto hint = task.startHint();
        QVERIFY(hint.contains("源 IP 或网侧与远动机配置不匹配"));
        QVERIFY(hint.contains("实际来源（A 网 192.0.2.42、B 网 192.0.2.21）"));
        QVERIFY(hint.contains("A 网 192.0.2.21"));
        QVERIFY(hint.contains("B 网 198.51.100.21"));
        QVERIFY(hint.contains("A 网 192.0.2.42"));
        QVERIFY(hint.contains("B 网 192.0.2.21"));
        server->associationConnected(a);
        QTRY_VERIFY(task.canStart());
        server->associationConnected(b);
        QVERIFY(adapter.hasRequiredReportReceivers());
        const auto participating = adapter.mmsSessionSnapshot();
        QCOMPARE(participating.size(), 2);
        QCOMPARE(state.serverConnectionStatus(), QString("远动机已接入"));
        QCOMPARE(state.serverConnectionPhase(), QString("connected"));
        QmlPointMatchTransport lateAdapter(&state);
        QVERIFY(lateAdapter.hasRequiredReportReceivers());
        QCOMPARE(lateAdapter.mmsSessionSnapshot().size(), 2);
        QVERIFY(adapter.is61850PointChannelReady("Gate.LD0.IED1.netAErr", 1));
        QVERIFY(!adapter.is61850PointChannelReady("Gate.LD0.IED2.netAErr", 1));
        server->associationDisconnected(monitor);
        QCOMPARE(adapter.mmsSessionSnapshot(), participating);
        server->associationDisconnected(a);
        QCOMPARE(adapter.mmsSessionSnapshot().size(), 1);
        QCOMPARE(adapter.mmsSessionSnapshot().first().toMap().value("leg").toString(), QString("B"));
        QVERIFY(task.canStart());
        task.start();
        QTRY_VERIFY(task.running());
        auto replaced = b; replaced.remoteIp = monitor.remoteIp;
        server->associationConnected(replaced);
        QVERIFY(!adapter.hasRequiredReportReceivers());
        QVERIFY(!adapter.is61850PointChannelReady("Gate.LD0.IED1.netAErr", 1));
        QTRY_VERIFY(!task.executing());
        QVERIFY(!task.canStart());
        QCOMPARE(state.serverConnectionStatus(), QString("远动机未接入"));
        server->associationConnected(b);
        QVERIFY(task.canStart());
        state.finishStopServices(); QTRY_VERIFY(!state.activeServer());
        QVERIFY(adapter.mmsSessionSnapshot().isEmpty());
    }
#endif
    void directSntpOrder_data()
    {
        QTest::addColumn<bool>("cancel");
        QTest::newRow("ready-then-mms") << false;
        QTest::newRow("cancel-during-sync") << true;
    }
    void directSntpOrder()
    {
        QFETCH(bool, cancel);
        ProjectFixture fixture; QVERIFY(configure(fixture, "station_remote_check"));
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10),ip_b='198.51.100.'||(id+10)"));
        NetworkInterfaceInfo up; up.name = "up0"; up.ip = "203.0.113.10"; up.netmask = "255.255.255.0";
        NetworkInterfaceInfo down; down.name = "down0"; down.ip = "192.0.2.10"; down.netmask = "255.255.255.0";
        NetworkInterfaceInfo backend; backend.name = "down1"; backend.ip = "192.0.3.10"; backend.netmask = "255.255.255.0";
        QList<QJsonObject> requests;
        ImportPageState imports;
        NetworkPageState state(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile file(path);
                if (file.open(QIODevice::ReadOnly)) requests.append(QJsonDocument::fromJson(file.readAll()).object());
                process->start("/bin/sh", {"-c", "printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"104\"}'; read reply; test \"$reply\" = continue || exit 1; sleep 0.5; printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"timesync\"}'; read reply; exit 1"});
            }, [&] { return QVector<NetworkInterfaceInfo>{up, down, backend}; });
        QStringList stages;
        for (auto *operation : state.findChildren<QmlNetworkOperation *>())
            connect(operation, &QmlNetworkOperation::combinedStageCompleted, &state, [&](const QString &stage) { stages << stage; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(state.ready() && !state.busy());
        state.setField("directLink", true);
        QString remote;
        for (const auto &item : state.devices()) {
            const auto row = item.toMap();
            if (row.value("role") == "remote") remote = row.value("id").toString();
            else {
                const auto id = row.value("id").toString();
                state.setDeviceField(id, "directInterface", "down1");
                state.setDeviceField(id, "localIp", "192.0.3.10");
                state.setDeviceField(id, "localMask", "255.255.255.0");
                state.setDeviceField(id, "ip", "192.0.3.20");
            }
        }
        QVERIFY(!remote.isEmpty());
        state.setDeviceField(remote, "clientCard", "up0"); state.setDeviceField(remote, "clientIp", "198.51.100.10");
        state.setDeviceField(remote, "clientMask", "255.255.255.0"); state.setDeviceField(remote, "ip104", "198.51.100.20");
        state.setDeviceField(remote, "directInterface", "down0"); state.setDeviceField(remote, "localIp", "192.0.2.10");
        state.setDeviceField(remote, "localMask", "255.255.255.0"); state.setDeviceField(remote, "ip", "192.0.2.20");
        state.setField("sync", true); state.setField("sntpSide", "uplink");
        state.establishChannels();
        QTRY_COMPARE_WITH_TIMEOUT(requests.size(), 1, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(stages.contains("104"), 10000);
        QCOMPARE(requests[0].value("static104Batch").toArray().size(), 1);
        QVERIFY(requests[0].value("combined").toBool());
        QVERIFY(requests[0].contains("plan"));
        const auto sync = requests[0].value("independentTimeSync").toObject();
        QCOMPARE(sync.value("interface").toString(), QString("up0"));
        QCOMPARE(sync.value("serverIp").toString(), QString("198.51.100.20"));
        if (cancel) {
            state.cancelEstablishChannels(); QTRY_VERIFY_WITH_TIMEOUT(!state.busy(), 10000);
            QCOMPARE(requests.size(), 1);
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(stages.contains("timesync"), 10000);
            QTRY_VERIFY_WITH_TIMEOUT(!state.busy(), 10000);
        }
        QVERIFY(!state.activeServer()); QVERIFY(state.findChildren<PowerComm::Iec104::Iec104Client *>().isEmpty());
    }
};
QTEST_MAIN(NetworkDeviceStateTest)
#include "networkdevicestatetest.moc"
