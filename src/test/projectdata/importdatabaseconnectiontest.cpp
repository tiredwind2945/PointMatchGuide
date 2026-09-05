#include "projectdata/import/importdatabaseconnection.h"

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) {
        std::fprintf(stderr, "FAIL: temporary directory\n");
        return 1;
    }

    const QString connectionName = QStringLiteral("pmg_import_database_connection_test");
    bool foreignKeysEnabled = false;
    {
        QSqlDatabase database;
        QString error;
        if (!ImportDatabase::openProjectDatabase(
                database, connectionName,
                directory.filePath(QStringLiteral("project.db")), &error)) {
            std::fprintf(stderr, "FAIL: %s\n", error.toLocal8Bit().constData());
            return 1;
        }

        QSqlQuery query(database);
        foreignKeysEnabled = query.exec(QStringLiteral("PRAGMA foreign_keys"))
            && query.next() && query.value(0).toInt() == 1;
        database.close();
        database = QSqlDatabase();
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (!foreignKeysEnabled) {
        std::fprintf(stderr, "FAIL: foreign keys are disabled\n");
        return 1;
    }
    std::printf("import database connection: PASS\n");
    return 0;
}
