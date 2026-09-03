#include "pointmatch/stationremotecheck/store/backendverificationstore.h"

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                 QStringLiteral("backend_store_test"));
    db.setDatabaseName(QStringLiteral(":memory:"));
    if (!db.open()) return 1;
    QSqlQuery query(db);
    query.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
    query.exec(QStringLiteral("CREATE TABLE project(id INTEGER PRIMARY KEY)"));
    query.exec(QStringLiteral("INSERT INTO project(id) VALUES(1)"));

    BackendVerificationStore store;
    store.setDatabase(db);
    store.createTables();
    const int runId = store.beginRun(1);
    if (runId <= 0) return 2;

    MasterStationYxEvent master;
    master.ioa = 101;
    master.value = true;
    master.quality = 0;
    master.sourceTime = QDateTime::fromString(
        QStringLiteral("2026-08-25T10:00:00.100"), Qt::ISODateWithMs);
    master.receivedTime = master.sourceTime.addMSecs(20);
    if (!store.appendMasterEvent(runId, master)) return 3;

    BackendHistoryEventRecord history;
    history.seq = 1;
    history.time = master.sourceTime.addMSecs(5);
    history.object = QStringLiteral("1号断路器");
    history.action = QStringLiteral("SOE 由分到合");
    if (!store.replaceHistoryEvents(runId, {history}, QStringLiteral("history.csv"))) return 4;

    BackendVerifyResult first;
    first.mappingId = 10; first.masterEventIndex = 0; first.backendEventIndex = 0;
    first.name = QStringLiteral("1号断路器"); first.ioa = 101; first.sent = QStringLiteral("合");
    first.sourceTime = master.sourceTime; first.receivedTime = master.receivedTime;
    first.backendTime = history.time; first.status = QStringLiteral("PASS");
    BackendVerifyResult repeated = first;
    repeated.masterEventIndex = 1;
    repeated.status = QStringLiteral("NOT_FOUND");
    if (!store.replaceResults(runId, {first, repeated})) return 5;
    if (!store.finishRun(runId)) return 6;

    const auto masters = store.loadMasterEvents(runId);
    const auto histories = store.loadHistoryEvents(runId);
    const auto results = store.loadResults(runId);
    const bool ok = masters.size() == 1 && histories.size() == 1 && results.size() == 2
        && store.sourceFile(runId) == QStringLiteral("history.csv")
        && masters.first().sourceTime == master.sourceTime
        && results.at(0).status == QStringLiteral("PASS")
        && results.at(1).status == QStringLiteral("NOT_FOUND");
    std::printf("%s\n", ok ? "ALL PASS" : "FAIL");
    return ok ? 0 : 7;
}
