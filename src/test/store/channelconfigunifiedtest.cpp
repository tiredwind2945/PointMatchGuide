#include "store/configuration/channelconfigrepository.h"
#include "store/configuration/channelconfigstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <cstdio>

namespace {
int failures = 0;
#define CHECK(condition, message) do { if (!(condition)) { \
    std::printf("FAIL: %s\n", message); ++failures; } } while (false)
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    const QString connectionName = QStringLiteral("unified-channel-test");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        db.setDatabaseName(directory.filePath("project.db"));
        CHECK(db.open(), "open project database");
        ProjectStore projects; projects.setDatabase(db); projects.createTables();
        CHECK(projects.ensureProject("test") == 1, "create project");
        CHECK(projects.saveProjectFile(1, "1", "test.scd", "/test.scd") > 0, "register current SCD");
        IedStore ieds; ieds.setDatabase(db); CHECK(ieds.createTables(), "create IED schema");
        CHECK(ieds.saveIED("IED1", {}, {}, {}, {}, {}, {}, {}, {}, {}) > 0, "create IED");
        ChannelConfigStore configs; configs.setDatabase(db); CHECK(configs.createTables(), "create config schema");
        Iec104Config oldClient; oldClient.remotePort = 4321; oldClient.channels = {{"192.0.2.1", true}};
        Protocol61850Config oldServer; oldServer.netcard = "old-card";
        CHECK(configs.saveIec104Config(1, oldClient) && configs.saveProtocol61850Config(1, oldServer), "save legacy config");
        const auto legacy = ChannelConfigRepository::readUnified(directory.path());
        CHECK(legacy.error.isEmpty() && legacy.client.channels.isEmpty() && legacy.client.remotePort == 2404
              && legacy.server.netcard.isEmpty() && legacy.server.scdFile == "/test.scd" && legacy.ieds.size() == 1,
              "legacy reads blank settings while retaining SCD and IED list");
        CHECK(configs.loadIec104Config(1).remotePort == 4321 && configs.loadProtocol61850Config(1).netcard == "old-card",
              "legacy reads never write configuration");
        QSqlQuery query(db);
        CHECK(query.exec("UPDATE iec104_config SET channels_json='[{\"receiveIoaOffset\":1.5}]'"), "corrupt legacy offset");
        CHECK(ChannelConfigRepository::readUnified(directory.path()).error.isEmpty(), "ignore invalid legacy protocol metadata");

        auto client = legacy.client;
        client.deviceConfigJson = R"({"version":1,"devices":[{"id":"one","role":"remote","enabled":true,"ip104":"192.0.2.8"},{"id":"two","role":"backend","enabled":false,"ip":"192.0.2.9"}]})";
        client.remotePort = 2405;
        auto server = legacy.server; server.timeSync = "SNTP"; server.sntpServer = "192.0.2.3";
        CHECK(ChannelConfigRepository::saveUnified(directory.path(), client, server, true).isEmpty(), "save unified config");
        const auto saved = ChannelConfigRepository::readUnified(directory.path());
        CHECK(saved.error.isEmpty() && QJsonDocument::fromJson(saved.client.deviceConfigJson.toUtf8()) == QJsonDocument::fromJson(client.deviceConfigJson.toUtf8())
              && saved.client.remotePort == 2405 && saved.server.sntpServer == "192.0.2.3", "unified config round trips");
        auto invalid = client; invalid.deviceConfigJson = R"({"version":1,"devices":[{"id":"one","role":"remote","enabled":true},{"id":"one","role":"backend","enabled":true}]})";
        CHECK(!ChannelConfigRepository::saveUnified(directory.path(), invalid, server, true).isEmpty(), "reject duplicate IDs");
        invalid.deviceConfigJson = R"({"version":1,"devices":[{"id":"one","role":"unknown","enabled":true}]})";
        CHECK(!ChannelConfigRepository::saveUnified(directory.path(), invalid, server, true).isEmpty(), "reject unknown role");
        invalid.deviceConfigJson = R"({"version":1,"devices":[{"id":"one","role":"remote","enabled":"true"}]})";
        CHECK(!ChannelConfigRepository::saveUnified(directory.path(), invalid, server, true).isEmpty(), "reject invalid enabled type");
        QJsonArray tooMany;
        for (int i = 0; i < 33; ++i) tooMany.append(QJsonObject{{"id", QString::number(i)}, {"role", "remote"}, {"enabled", true}});
        invalid.deviceConfigJson = QString::fromUtf8(QJsonDocument(QJsonObject{{"version", 1}, {"devices", tooMany}}).toJson(QJsonDocument::Compact));
        CHECK(!ChannelConfigRepository::saveUnified(directory.path(), invalid, server, true).isEmpty(), "reject more than 32 devices");
        invalid.deviceConfigJson = R"({"version":2,"devices":[]})";
        CHECK(!ChannelConfigRepository::saveUnified(directory.path(), invalid, server, true).isEmpty(), "reject unknown version");
        auto stale = server; stale.scdFile = "/stale.scd";
        CHECK(!ChannelConfigRepository::saveUnified(directory.path(), client, stale, true).isEmpty(), "reject stale SCD");
        CHECK(ChannelConfigRepository::saveUnified(directory.path(), client, stale, false).isEmpty(), "104-only saves without SCD requirement");
        CHECK(query.exec("CREATE TRIGGER fail_server_update BEFORE UPDATE ON protocol_61850_config BEGIN SELECT RAISE(ABORT, 'fail'); END"), "create failure trigger");
        client.remotePort = 9999;
        CHECK(!ChannelConfigRepository::saveUnified(directory.path(), client, server, true).isEmpty(), "server failure aborts save");
        CHECK(configs.loadIec104Config(1).remotePort == 2405, "server failure rolls back 104 write");
        CHECK(query.exec("UPDATE iec104_config SET channels_json='[{\"receiveIoaOffset\":1.5,\"deviceConfig\":{\"version\":1,\"devices\":[]}}]'"), "corrupt new offset");
        CHECK(!ChannelConfigRepository::readUnified(directory.path()).error.isEmpty(), "reject invalid new protocol metadata");
        CHECK(query.exec("UPDATE iec104_config SET channels_json='[{\"deviceConfig\":{\"version\":1,\"devices\":[{\"id\":\"one\",\"role\":\"unexpected\",\"enabled\":true}]}}]'"), "corrupt saved role");
        CHECK(!ChannelConfigRepository::readUnified(directory.path()).error.isEmpty(), "reject invalid saved device role");
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return failures ? 1 : 0;
}
