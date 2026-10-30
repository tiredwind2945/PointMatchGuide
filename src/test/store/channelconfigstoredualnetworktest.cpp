#include "store/configuration/channelconfigstore.h"
#include "platform/network/common/iec61850receiverconfig.h"

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QVariant>

#include <cstdio>

namespace {
int g_failures = 0;
#define CHECK(condition, message) do { if (!(condition)) { \
    std::printf("FAIL: %s\n", message); ++g_failures; } } while (false)
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    CHECK(directory.isValid(), "temporary directory");

    const QString connectionName = QStringLiteral("iec61850-dual-config-test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                           connectionName);
        database.setDatabaseName(directory.filePath(QStringLiteral("project.db")));
        CHECK(database.open(), "open sqlite database");
        QSqlQuery setup(database);
        CHECK(setup.exec("CREATE TABLE project (id INTEGER PRIMARY KEY)"),
              "create referenced project table");
        CHECK(setup.exec("INSERT INTO project(id) VALUES (1)"),
              "insert referenced project");

        ChannelConfigStore store;
        store.setDatabase(database);
        store.createTables();
        bool found = true;
        QString configError;
        store.loadProtocol61850Config(1, &configError, &found);
        CHECK(configError.isEmpty() && !found, "missing server config must report defaults");

        // 监控后台现为入站 MMS Client，不再维护本工具主动连接的独立通道表。
        QSqlQuery legacyTableQuery(database);
        CHECK(legacyTableQuery.exec(
                  "SELECT 1 FROM sqlite_master "
                  "WHERE type = 'table' AND name = 'channel_backend_config'"),
              "query legacy backend channel table");
        CHECK(!legacyTableQuery.next(), "legacy backend channel table must not be created");

        // IEC 104 网络设置已收敛为每工程唯一配置，不再按通道号保存多组记录。
        Iec104Config iec104;
        CHECK(store.loadIec104Config(1).receiveIoaOffset == 0,
              "missing IEC 104 config must default receive IOA offset to zero");
        CHECK(store.loadIec104Config(1).commonAddressSize == 2,
              "missing IEC 104 config must default common address size to two");
        iec104.netcard = "eth0";
        iec104.ip = "192.168.10.10";
        iec104.mask = "255.255.255.0";
        iec104.gateway = "192.168.10.1";
        iec104.remoteIp = "192.168.10.20";
        iec104.remotePort = 2404;
        iec104.timeout = 5000;
        iec104.asdu = 2;
        iec104.scoFormat = 1;
        CHECK(store.saveIec104Config(1, iec104), "save single IEC 104 config");
        CHECK(store.loadIec104Config(1).receiveIoaOffset == 0,
              "default receive IOA offset must round trip");
        CHECK(store.loadIec104Config(1).channels.isEmpty(),
              "offset metadata must not create a channel when none was configured");
        iec104.timeout = 6000;
        iec104.receiveIoaOffset = 1;
        iec104.commonAddressSize = 1;
        CHECK(store.saveIec104Config(1, iec104), "update single IEC 104 config");
        const Iec104Config loaded104 = store.loadIec104Config(1);
        CHECK(loaded104.remoteIp == iec104.remoteIp && loaded104.timeout == 6000
                  && loaded104.scoFormat == 1 && loaded104.receiveIoaOffset == 1
                  && loaded104.commonAddressSize == 1 && loaded104.channels.isEmpty(),
              "IEC 104 config must round trip as one project record");
        QSqlQuery iec104CountQuery(database);
        CHECK(iec104CountQuery.exec("SELECT COUNT(*) FROM iec104_config WHERE project_id = 1")
                  && iec104CountQuery.next() && iec104CountQuery.value(0).toInt() == 1,
              "IEC 104 config update must not create a second record");
        iec104.channels = {{"192.0.2.1", true}, {"192.0.2.2", false}};
        for (const int offset : {-16777215, 16777215, -1}) {
            iec104.receiveIoaOffset = offset;
            CHECK(store.saveIec104Config(1, iec104), "save signed receive IOA offset");
            const auto loaded = store.loadIec104Config(1);
            CHECK(loaded.receiveIoaOffset == offset,
                  "signed receive IOA offset must round trip");
            CHECK(loaded.channels.size() == 2 && loaded.channels[0].enabled
                      && loaded.channels[0].remoteIp == "192.0.2.1"
                      && loaded.channels[1].remoteIp == "192.0.2.2",
                  "receive IOA offset must preserve channel configuration");
        }
        iec104.receiveIoaOffset = -1;
        iec104.commonAddressSize = 2;
        CHECK(store.saveIec104Config(1, iec104), "save two-byte common address");
        CHECK(store.loadIec104Config(1).commonAddressSize == 2, "two-byte common address must round trip");
        for (const int size : {0, 3}) {
            iec104.commonAddressSize = size;
            CHECK(!store.saveIec104Config(1, iec104), "reject invalid common address size");
            CHECK(store.loadIec104Config(1).commonAddressSize == 2,
                  "invalid common address size must not change saved configuration");
        }
        iec104.commonAddressSize = 2;
        for (const int offset : {-16777216, 16777216}) {
            iec104.receiveIoaOffset = offset;
            CHECK(!store.saveIec104Config(1, iec104), "reject receive IOA offset outside 24-bit range");
            CHECK(store.loadIec104Config(1).receiveIoaOffset == -1,
                  "invalid receive IOA offset must not change saved configuration");
        }
        QSqlQuery raw104(database);
        CHECK(raw104.exec("UPDATE iec104_config SET channels_json='[{\"ip\":\"192.0.2.1\",\"enabled\":true}]'"),
              "write existing channel JSON without offset");
        CHECK(store.loadIec104Config(1).receiveIoaOffset == 0,
              "existing channel JSON must default receive IOA offset to zero");
        CHECK(store.loadIec104Config(1).commonAddressSize == 2,
              "existing channel JSON must default common address size to two");
        CHECK(raw104.exec("UPDATE iec104_config SET channels_json='[{\"receiveIoaOffset\":1.5}]'"),
              "write malformed receive IOA offset");
        QString offsetError;
        store.loadIec104Config(1, &offsetError);
        CHECK(!offsetError.isEmpty(), "malformed receive IOA offset must fail loading");
        CHECK(raw104.exec("UPDATE iec104_config SET channels_json='[{\"commonAddressSize\":1.5}]'"),
              "write malformed common address size");
        store.loadIec104Config(1, &offsetError);
        CHECK(!offsetError.isEmpty(), "malformed common address size must fail loading");
        raw104.finish();

        Protocol61850Config config;
        config.dualNetworkEnabled = true;
        config.netcard = "eth0";
        config.localIp = "192.168.1.10";
        config.localMask = "255.255.255.0";
        config.netcardB = "eth1";
        config.localIpB = "192.168.2.10";
        config.localMaskB = "255.255.255.0";
        config.selectedIeds = QStringList{QStringLiteral("IED1"), QStringLiteral("IED2")};
        config.remoteDeviceClientIp = QStringLiteral("192.168.10.10");
        config.monitoringBackendClientIp = QStringLiteral("192.168.10.20");
        config.remoteDeviceInterface = QStringLiteral("eth2");
        config.monitoringBackendInterface = QStringLiteral("eth3");
        config.timeSync = QStringLiteral("SNTP");
        config.sntpServer = QStringLiteral("172.16.0.50");
        config.sntpInterface = QStringLiteral("eth0");
        auto receivers = Iec61850ReceiverConfigPolicy::defaults();
        receivers.receivers.insert(1, {QStringLiteral("远动机2"), "remote", {}, {}, {}, true});
        receivers.switchInterface = "eth0";
        receivers.switchInterfaceB = "eth1";
        receivers.receivers[0].ip = "172.16.0.1";
        receivers.receivers[1].ip = "172.16.0.2";
        receivers.receivers[2].ip = "172.16.0.3";
        receivers.receivers[0].ipB = "172.17.0.1";
        receivers.receivers[1].ipB = "172.17.0.2";
        receivers.receivers[2].ipB = "172.17.0.3";
        config.receiverNetworkJson = Iec61850ReceiverConfigPolicy::encode(receivers);
        CHECK(store.saveProtocol61850Config(1, config), "save dual network config");

        const Protocol61850Config loaded = store.loadProtocol61850Config(1, &configError, &found);
        CHECK(configError.isEmpty() && found, "saved server config must report a persisted row");
        CHECK(loaded.receiverNetworkJson == config.receiverNetworkJson,
              "network plan and all three receivers must round trip");
        Iec61850ReceiverConfig decoded;
        CHECK(Iec61850ReceiverConfigPolicy::decode(loaded.receiverNetworkJson, &decoded),
              "decode persisted receiver plan");
        CHECK(decoded.receivers.size() == 3 && decoded.switchInterface == "eth0"
                  && decoded.switchInterfaceB == "eth1"
                  && decoded.receivers[2].ipB == "172.17.0.3",
              "A/B receiver endpoints and third receiver must not be lost");
        auto changed = loaded;
        changed.mmsPort = 8102;
        CHECK(store.saveProtocol61850Config(1, changed), "update unrelated protocol setting");
        CHECK(store.loadProtocol61850Config(1).receiverNetworkJson == config.receiverNetworkJson,
              "protocol update must preserve receiver plan");
        CHECK(loaded.dualNetworkEnabled, "load dual network enabled");
        CHECK(loaded.netcard == "eth0" && loaded.netcardB == "eth1",
              "load both network cards");
        CHECK(loaded.localIp == "192.168.1.10" && loaded.localIpB == "192.168.2.10",
              "load both local addresses");
        CHECK(loaded.selectedIeds == QStringList({"IED1", "IED2"}),
              "load selected IED list");
        CHECK(loaded.remoteDeviceClientIp == "192.168.10.10"
                  && loaded.monitoringBackendClientIp == "192.168.10.20",
              "load client source IP identity configuration");
        CHECK(loaded.remoteDeviceInterface == "eth2"
                  && loaded.monitoringBackendInterface == "eth3",
              "load direct-link physical interface configuration");
        CHECK(loaded.timeSync == "SNTP" && loaded.sntpServer == "172.16.0.50"
                  && loaded.sntpInterface == "eth0",
              "load SNTP mode, server and interface configuration");

        legacyTableQuery.finish();
        iec104CountQuery.finish();
        CHECK(setup.exec("DROP TABLE protocol_61850_config"), "drop server config table for read failure");
        store.loadProtocol61850Config(1, &configError, &found);
        CHECK(!configError.isEmpty() && !found, "failed server config reads must not report a persisted row");
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return g_failures == 0 ? 0 : 1;
}
