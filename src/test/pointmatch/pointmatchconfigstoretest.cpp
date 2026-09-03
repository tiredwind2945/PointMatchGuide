#include "store/configuration/pointmatchconfigstore.h"

#include <QCoreApplication>
#include <QSqlDatabase>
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

    QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                       QStringLiteral("ptm-config-test"));
    database.setDatabaseName(directory.filePath(QStringLiteral("project.db")));
    CHECK(database.open(), "open sqlite database");

    PointMatchConfigStore store;
    store.setDatabase(database);
    store.createTables();

    const PointMatchConfig defaults = store.load(1);
    CHECK(defaults.sendIntervalMs == 200, "default send interval is 200 ms");

    PointMatchConfig configured = defaults;
    configured.sendIntervalMs = 750;
    configured.retryCount = 3;
    CHECK(store.save(1, configured), "save point match config");
    const PointMatchConfig loaded = store.load(1);
    CHECK(loaded.sendIntervalMs == 750, "load configured send interval");
    CHECK(loaded.retryCount == 3, "other fields remain persisted");

    database.close();
    database = QSqlDatabase();
    QSqlDatabase::removeDatabase(QStringLiteral("ptm-config-test"));
    return g_failures == 0 ? 0 : 1;
}
