#include "core/pointmatchtransport.h"
#include "core/sequenceforwardingengine.h"
#include "store/sequenceforwardingstore.h"

#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QSqlQuery>
#include <QTimer>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

class Transport final : public PointMatchTransport
{
public:
    QVector<double> targets;
    bool is104Connected() const override { return false; }
    int commonAddress() const override { return 0; }
    bool is61850ServerRunning() const override { return true; }
    int clientCount() const override { return 1; }
    bool hasRequiredReportReceivers() const override { return true; }
    bool is61850PointReady(const QString &, int) const override { return true; }
    bool readYXValue(const QString &, bool &) const override { return false; }
    bool simulateYX(const QString &, bool, quint8, const QDateTime &) override { return false; }
    bool simulateYC(const QString &, double value, quint8, const QDateTime &) override
    {
        targets.append(value);
        return true;
    }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
};

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    auto db = QSqlDatabase::addDatabase("QSQLITE", "sequence-persistence-integration");
    db.setDatabaseName(":memory:");
    if (!db.open())
        return 1;
    QSqlQuery query(db);
    if (!query.exec("CREATE TABLE project(id INTEGER PRIMARY KEY)")
        || !query.exec("INSERT INTO project VALUES(1)"))
        return 1;
    SequenceForwardingStore store;
    store.setDatabase(db);
    store.createTables();
    bool ok = true;
    // 两个正常精度场景及两个真实 SQLite 写入失败场景，复用 Controller 的同步停止调用方式。
    for (int scenario = 0; scenario < 4; ++scenario) {
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.ycValueOffset = 0.125;
        config.ycTransferMode = scenario == 1 ? SequenceForwardingTransferMode::Manual
                                             : SequenceForwardingTransferMode::Automatic;
        SequenceForwardingItem point;
        point.rcdPointId = point.scdPointId = point.orderIndex = 1;
        point.pointNo = 7;
        point.pointType = PointType::YC;
        point.scdReference = "IED/YC";
        point.testValue = 7.123456789;
        const int runId = store.beginRunWithSnapshot(1, PointType::YC, {point}, config, "tester");
        ok &= check(runId > 0, "integration snapshot must be persisted");
        if (scenario == 1)
            ok &= check(store.loadResults(runId).first().sentValue.toDouble() == point.testValue.toDouble(),
                        "manual planned value must keep full precision");
        if (scenario >= 2) {
            const QString table = scenario == 2 ? "sequence_forwarding_attempt" : "sequence_forwarding_result";
            ok &= check(query.exec("CREATE TEMP TRIGGER reject_write BEFORE INSERT ON " + table
                + " BEGIN SELECT RAISE(FAIL, 'injected persistence failure'); END"),
                "failure injection trigger must be created");
        }
        Transport transport;
        SequenceForwardingEngine engine(&transport);
        QEventLoop loop;
        bool terminal = false;
        bool eventAfterTerminal = false;
        bool persistenceFailed = false;
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&](SequenceForwardingAttemptRecord attempt) {
            eventAfterTerminal |= terminal;
            attempt.runId = runId;
            if (!store.saveAttempt(attempt)) {
                persistenceFailed = true;
                engine.stop();
            }
        });
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const SequenceForwardingResult &result) {
            eventAfterTerminal |= terminal;
            auto record = store.loadResults(runId).first();
            record.status = result.status;
            record.sentValue = result.sentValue;
            record.finishedAt = result.finishedAt;
            if (!store.saveResult(record)) {
                persistenceFailed = true;
                engine.stop();
            }
        });
        QObject::connect(&engine, &SequenceForwardingEngine::finished,
                         [&](int, int processed, int succeeded, int failed, SequenceForwardingFinishReason) {
            terminal = true;
            ok &= check(store.finishRun(runId, persistenceFailed ? "PERSISTENCE_FAILED" : "COMPLETED",
                                         processed, succeeded, failed), "final summary must be saved");
            loop.quit();
        });
        ok &= check(engine.start({point}, config), "integration engine must start");
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
        loop.exec();
        QCoreApplication::processEvents();
        const auto run = store.loadLatestRun(1);
        ok &= check(terminal && !eventAfterTerminal && run.processedCount == run.succeededCount + run.failedCount,
                    "database failure stop must keep event order and coherent summary");
        if (scenario < 2) {
            const auto attempts = store.loadAttempts(runId);
            const auto results = store.loadResults(runId);
            ok &= check(transport.targets.size() == 1 && attempts.size() == 1 && results.size() == 1
                            && attempts.first().value.toDouble() == transport.targets.first()
                            && results.first().sentValue == attempts.first().value,
                        "database attempt and result values must equal actual transport target");
        } else {
            ok &= check(run.state == "PERSISTENCE_FAILED", "write failure must be explicit in report state");
            ok &= check(query.exec("DROP TRIGGER reject_write"), "remove failure trigger for next scenario");
        }
    }
    return ok ? 0 : 1;
}
