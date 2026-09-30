#include "logging/logconfiguration.h"
#include "logging/performancemonitor.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>
#include <cmath>

using PowerComm::Logging::LogManager;
namespace {
QByteArray contents(const QString &base, const QString &folder = "performance")
{
    QFile file(base + '/' + folder + '/' + QDate::currentDate().toString("yyyyMMdd") + ".log");
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
QList<QJsonObject> events(const QString &base, const QString &event)
{
    QList<QJsonObject> result;
    for (const auto &line : contents(base).split('\n')) {
        const auto offset = line.indexOf('{');
        if (offset < 0) continue;
        const auto object = QJsonDocument::fromJson(line.mid(offset)).object();
        if (object.value("event").toString() == event) result.append(object);
    }
    return result;
}
PowerComm::Logging::LogManagerConfig logging(const QString &base)
{
    auto config = pointMatchLogConfiguration(); config.baseDirectory = base;
    config.notificationIntervalMs = 10;
    return config;
}
PerformanceMonitor::Config fastConfig()
{
    PerformanceMonitor::Config config;
    config.probeIntervalMs = 10;
    config.summaryIntervalMs = 50;
    config.idleSummaryIntervalMs = 200;
    config.eventLoopStallWarningMs = 10000;
    return config;
}
}
class Qt6PerformanceTest final : public QObject
{
    Q_OBJECT
private slots:
    void defaultsAndProcessMetrics()
    {
        const PerformanceMonitor::Config config;
        QCOMPARE(config.probeIntervalMs, 1000);
        QCOMPARE(config.summaryIntervalMs, 60000);
        QCOMPARE(config.idleSummaryIntervalMs, 600000);
        QCOMPARE(config.eventLoopStallWarningMs, 250);
        ProcessMetricsSampler sampler;
        const auto first = sampler.sample();
        QVERIFY(first.cpuPercent < 0); // A CPU rate needs two samples.
        QVERIFY(first.residentBytes > 0);
        QTest::qSleep(20);
        const auto next = sampler.sample();
        QVERIFY(std::isfinite(next.cpuPercent)); QVERIFY(next.cpuPercent >= 0);
        QVERIFY(next.residentBytes > 0);
    }
    void activitySummary_data()
    {
        QTest::addColumn<double>("cpu"); QTest::addColumn<qint64>("residentDelta");
        QTest::newRow("cpu-threshold") << 20.0 << qint64(0);
        QTest::newRow("rss-growth-threshold") << 0.0 << qint64(8*1024*1024);
        QTest::newRow("rss-decrease-threshold") << 0.0 << qint64(-8*1024*1024);
    }
    void activitySummary()
    {
        QFETCH(double, cpu); QFETCH(qint64, residentDelta);
        QTemporaryDir global; LogManager logger(logging(global.path())); QVERIFY(logger.install());
        QSignalSpy notices(&logger, &LogManager::messageLogged);
        int samples = 0; bool wrongThread = false;
        const qint64 baseline = 32*1024*1024;
        PerformanceMonitor monitor(fastConfig(), [&] {
            wrongThread |= QThread::currentThread() != QCoreApplication::instance()->thread();
            return ProcessMetrics{cpu, baseline + (samples++ == 0 ? 0 : residentDelta)};
        });
        monitor.start(); monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(!events(global.path(), "runtime_summary").isEmpty(), 2000);
        monitor.stop(); monitor.stop(); logger.uninstall();
        QVERIFY(!wrongThread); QCOMPARE(notices.size(), 0); QVERIFY(logger.recentMessages().isEmpty());
        QCOMPARE(events(global.path(), "monitor_started").size(), 1);
        QCOMPARE(events(global.path(), "monitor_stopped").size(), 1);
        const auto summary = events(global.path(), "runtime_summary").first();
        QCOMPARE(summary.value("summary_reason").toString(), QString("activity"));
        QCOMPARE(summary.value("max_process_cpu_percent").toDouble(), cpu);
        QCOMPARE(qint64(summary.value("resident_delta_bytes").toDouble()), residentDelta);
        QVERIFY(summary.value("window_ms").toInt() >= fastConfig().summaryIntervalMs);
        QVERIFY(contents(global.path(), "system").isEmpty());
    }
    void idleAndUnavailableMetrics_data()
    {
        QTest::addColumn<bool>("unavailable");
        QTest::newRow("idle") << false;
        QTest::newRow("unavailable") << true;
    }
    void idleAndUnavailableMetrics()
    {
        QFETCH(bool, unavailable);
        QTemporaryDir global; LogManager logger(logging(global.path())); QVERIFY(logger.install());
        const auto config = fastConfig();
        PerformanceMonitor monitor(config, [=] { return unavailable ? ProcessMetrics{} : ProcessMetrics{0, 4096}; });
        monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(!events(global.path(), "runtime_summary").isEmpty(), 2000);
        monitor.stop(); logger.uninstall();
        for (const auto &summary : events(global.path(), "runtime_summary")) {
            QCOMPARE(summary.value("summary_reason").toString(), QString("idle_heartbeat"));
            QVERIFY(summary.value("window_ms").toInt() >= config.idleSummaryIntervalMs);
            QCOMPARE(summary.contains("process_cpu_percent"), !unavailable);
            QCOMPARE(summary.contains("resident_bytes"), !unavailable);
            QCOMPARE(summary.contains("resident_delta_bytes"), !unavailable);
        }
        QCOMPARE(events(global.path(), "event_loop_stall").size(), 0);
    }
    void stallsFollowProjectContext()
    {
        QTemporaryDir global, first, second;
        LogManager logger(logging(global.path())); QVERIFY(logger.install());
        QSignalSpy notices(&logger, &LogManager::messageLogged);
        auto config = fastConfig(); config.eventLoopStallWarningMs = 40;
        config.summaryIntervalMs = 60000; config.idleSummaryIntervalMs = 600000;
        int samples = 0;
        PerformanceMonitor monitor(config, [&] { ++samples; return ProcessMetrics{0, 4096}; });
        monitor.start(); QTRY_VERIFY(samples >= 2);
        auto stall = [&] {
            const int before = samples;
            QTest::qSleep(100); // Deliberately block this test's event loop, never the product.
            QTRY_VERIFY_WITH_TIMEOUT(samples > before, 1000);
        };
        logger.setContextDirectory(first.path()); stall();
        QTRY_VERIFY(!events(first.path()+"/logs", "event_loop_stall").isEmpty());
        logger.setContextDirectory(second.path()); stall();
        QTRY_VERIFY(!events(second.path()+"/logs", "event_loop_stall").isEmpty());
        const auto firstBeforeClose = contents(first.path()+"/logs");
        const auto secondBeforeClose = contents(second.path()+"/logs");
        logger.setContextDirectory({}); stall();
        monitor.stop(); logger.uninstall();
        QVERIFY(events(global.path(), "event_loop_stall").size() >= 3);
        QCOMPARE(contents(first.path()+"/logs"), firstBeforeClose);
        QCOMPARE(contents(second.path()+"/logs"), secondBeforeClose);
        QVERIFY(!contents(first.path()+"/logs").contains("monitor_started"));
        QVERIFY(!contents(second.path()+"/logs").contains("monitor_stopped"));
        QVERIFY(contents(global.path(), "system").isEmpty()); QCOMPARE(notices.size(), 0);
    }
    void stopRestartAndEarlyReturn()
    {
        QTemporaryDir global;
        {
            LogManager logger(logging(global.path())); QVERIFY(logger.install());
            auto lifetime = [&] {
                auto config = fastConfig(); config.probeIntervalMs = -10;
                config.summaryIntervalMs = -1; config.idleSummaryIntervalMs = -1;
                config.eventLoopStallWarningMs = 0;
                int samples = 0;
                PerformanceMonitor monitor(config, [&] { ++samples; return ProcessMetrics{}; });
                monitor.stop(); QVERIFY(!monitor.isRunning());
                monitor.start(); monitor.start(); QVERIFY(monitor.isRunning());
                monitor.stop(); monitor.stop(); const int stoppedSamples = samples;
                QTest::qWait(30); QCOMPARE(samples, stoppedSamples);
                monitor.start(); QVERIFY(monitor.isRunning());
                return; // Same stack unwinding as a QML engine load failure.
            };
            lifetime();
        } // Logger drains the monitor's final event after monitor destruction.
        const auto starts = events(global.path(), "monitor_started");
        QCOMPARE(starts.size(), 2); QCOMPARE(events(global.path(), "monitor_stopped").size(), 2);
        for (const auto &start : starts) {
            QCOMPARE(start.value("probe_interval_ms").toInt(), 1);
            QCOMPARE(start.value("summary_interval_ms").toInt(), 1);
            QCOMPARE(start.value("idle_summary_interval_ms").toInt(), 1);
            QCOMPARE(start.value("stall_warning_ms").toInt(), 1);
            QVERIFY(!start.contains("process_cpu_percent")); QVERIFY(!start.contains("resident_bytes"));
        }
    }
};
QTEST_GUILESS_MAIN(Qt6PerformanceTest)
#include "qt6performancetest.moc"
