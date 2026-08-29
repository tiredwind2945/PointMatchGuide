#include "store/channelconfigstore.h"

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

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
        config.requireDualClientReport = true;
        CHECK(store.saveProtocol61850Config(1, config), "save dual network config");

        const Protocol61850Config loaded = store.loadProtocol61850Config(1);
        CHECK(loaded.dualNetworkEnabled, "load dual network enabled");
        CHECK(loaded.netcard == "eth0" && loaded.netcardB == "eth1",
              "load both network cards");
        CHECK(loaded.localIp == "192.168.1.10" && loaded.localIpB == "192.168.2.10",
              "load both local addresses");
        CHECK(loaded.selectedIeds == QStringList({"IED1", "IED2"}),
              "load selected IED list");
        CHECK(loaded.remoteDeviceClientIp == "192.168.10.10"
                  && loaded.monitoringBackendClientIp == "192.168.10.20"
                  && loaded.requireDualClientReport,
              "load dual client report configuration");

        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return g_failures == 0 ? 0 : 1;
}
