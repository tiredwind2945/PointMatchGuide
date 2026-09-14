#include "logging/asynclogwriter.h"
#include "logging/logmanager.h"
#include "logging/performancemonitor.h"
#include <QFile>
#include <QDir>
#include <QLoggingCategory>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <atomic>
#include <thread>

class AsyncLogWriterTest final : public QObject
{
    Q_OBJECT
private slots:
    void releaseDefaultsDisableCorePacketDebug();
    void ntpPacketCategoryRoutesToCommunicationLog();
    void performanceCategoryUsesIndependentRoute();
    void blockedPerformanceDiskDoesNotBlockSystemLogging();
    void performanceMonitorRecordsSummaryAndStall();
    void performanceMonitorCoalescesIdleSummaries();
    void blockedDiskDoesNotBlockLoggingOrUi();
    void boundedQueueReportsLossAndKeepsLatest();
    void routingRotationAndDrain();
};

void AsyncLogWriterTest::performanceCategoryUsesIndependentRoute()
{
    QTemporaryDir project;
    QVERIFY(project.isValid());
    QVector<AsyncLogWriter::Entry> systemEntries;
    QVector<AsyncLogWriter::Entry> performanceEntries;
    LogManager logger(
        [&](const auto &entries) { systemEntries += entries; },
        [&](const auto &entries) { performanceEntries += entries; });
    logger.install();
    logger.setProjectDir(project.path());
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "log.performance.runtime").info("{\"event\":\"test\"}");
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "log.performance.runtime.summary").info("{\"event\":\"summary\"}");
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "powercomm.performance.iec61850").info("{\"event\":\"core_test\"}");
    logger.uninstall();

    QVERIFY(systemEntries.isEmpty());
    QCOMPARE(performanceEntries.size(), 3);
    QCOMPARE(performanceEntries.first().directories.size(), 2);
    QVERIFY(performanceEntries.first().directories.first().endsWith("/logs/performance"));
    QCOMPARE(performanceEntries.first().directories.last(),
             project.path() + QStringLiteral("/logs/performance"));
    QVERIFY(performanceEntries.first().line.contains("log.performance.runtime"));
    QVERIFY(performanceEntries.first().line.contains("\"event\":\"test\""));
    QCOMPARE(performanceEntries.at(1).directories.size(), 1);
    QVERIFY(performanceEntries.at(1).line.contains("log.performance.runtime.summary"));
    QVERIFY(performanceEntries.at(1).line.contains("\"event\":\"summary\""));
    QCOMPARE(performanceEntries.last().directories.size(), 2);
    QVERIFY(performanceEntries.last().line.contains("powercomm.performance.iec61850"));
    QVERIFY(logger.recentMessages().isEmpty());
}

void AsyncLogWriterTest::blockedPerformanceDiskDoesNotBlockSystemLogging()
{
    QSemaphore performanceEntered, releasePerformance, systemWritten;
    LogManager logger(
        [&](const auto &) { systemWritten.release(); },
        [&](const auto &) {
            performanceEntered.release();
            releasePerformance.acquire();
        });
    logger.install();
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "log.performance.runtime").info("blocked performance sink");
    const bool performanceBlocked = performanceEntered.tryAcquire(1, 2000);
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO, "log.app").info("system still writable");
    const bool systemCompleted = systemWritten.tryAcquire(1, 2000);
    releasePerformance.release();
    logger.uninstall();

    QVERIFY(performanceBlocked);
    QVERIFY(systemCompleted);
}

void AsyncLogWriterTest::performanceMonitorRecordsSummaryAndStall()
{
    QVector<AsyncLogWriter::Entry> performanceEntries;
    LogManager logger(
        AsyncLogWriter::Sink{},
        [&](const auto &entries) { performanceEntries += entries; });
    logger.install();

    PerformanceMonitor::Config config;
    config.probeIntervalMs = 20;
    config.summaryIntervalMs = 50;
    config.idleSummaryIntervalMs = 200;
    config.eventLoopStallWarningMs = 30;
    config.activityCpuPercent = 10.0;
    qint64 residentBytes = 1024;
    PerformanceMonitor monitor(config, [&] {
        residentBytes += 256;
        return ProcessMetrics{12.5, residentBytes};
    });
    monitor.start();
    QTest::qWait(30);
    QTest::qSleep(80); // 故意阻塞当前（主）线程，让下一次精确定时器暴露迟到。
    QTest::qWait(80);
    monitor.stop();
    logger.uninstall();

    QByteArray stored;
    for (const auto &entry : performanceEntries)
        stored += entry.line + '\n';
    QVERIFY(stored.contains("\"event\":\"monitor_started\""));
    QVERIFY(stored.contains("\"event\":\"runtime_summary\""));
    QVERIFY(stored.contains("\"summary_reason\":\"activity\""));
    QVERIFY(stored.contains("\"event\":\"event_loop_stall\""));
    QVERIFY(stored.contains("\"event\":\"monitor_stopped\""));
    QVERIFY(stored.contains("\"resident_delta_bytes\""));
    QVERIFY(stored.contains("\"max_process_cpu_percent\""));
    QVERIFY(stored.contains("\"max_resident_bytes\""));
}

void AsyncLogWriterTest::performanceMonitorCoalescesIdleSummaries()
{
    QVector<AsyncLogWriter::Entry> performanceEntries;
    LogManager logger(
        AsyncLogWriter::Sink{},
        [&](const auto &entries) { performanceEntries += entries; });
    logger.install();

    PerformanceMonitor::Config config;
    config.probeIntervalMs = 10;
    config.summaryIntervalMs = 30;
    config.idleSummaryIntervalMs = 90;
    config.eventLoopStallWarningMs = 1000;
    config.activityCpuPercent = 20.0;
    config.activityResidentDeltaBytes = 1024;
    PerformanceMonitor monitor(config, [] {
        return ProcessMetrics{0.0, 4096};
    });
    monitor.start();
    QTest::qWait(130);
    monitor.stop();
    logger.uninstall();

    QByteArray stored;
    int summaryCount = 0;
    for (const auto &entry : performanceEntries) {
        stored += entry.line + '\n';
        if (entry.line.contains("\"event\":\"runtime_summary\""))
            ++summaryCount;
    }
    QCOMPARE(summaryCount, 1);
    QVERIFY(stored.contains("\"summary_reason\":\"idle_heartbeat\""));
}

void AsyncLogWriterTest::ntpPacketCategoryRoutesToCommunicationLog()
{
    QVector<AsyncLogWriter::Entry> stored;
    LogManager logger([&](const auto &entries) { stored += entries; });
    logger.install();
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "log.comm.packet.ntp").info("TX test");
    logger.uninstall();

    QCOMPARE(stored.size(), 1);
    QCOMPARE(stored.first().suffix, QStringLiteral("ntp"));
    QCOMPARE(stored.first().line, QByteArray("TX test"));
}

void AsyncLogWriterTest::releaseDefaultsDisableCorePacketDebug()
{
#ifdef QT_DEBUG
    QSKIP("Debug 构建按设计允许调试日志");
#else
    if (!qEnvironmentVariableIsEmpty("QT_LOGGING_RULES"))
        QSKIP("外部日志规则拥有更高优先级");
    LogManager logger;
    logger.install();
    QLoggingCategory category("powercomm.comm.packet.mms");
    QVERIFY(!category.isDebugEnabled());
    logger.uninstall();
#endif
}

void AsyncLogWriterTest::blockedDiskDoesNotBlockLoggingOrUi()
{
    QSemaphore sinkEntered, releaseSink;
    QVector<AsyncLogWriter::Entry> stored;
    std::atomic<bool> first{true};
    LogManager logger([&](const auto &entries) {
        if (first.exchange(false)) {
            sinkEntered.release();
            releaseSink.acquire(); // 磁盘持续卡住，GUI/协议日志必须仍可入队。
        }
        stored += entries;
    });
    logger.install();
    QSignalSpy notices(&logger, &LogManager::messageLogged);
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO, "log.comm.packet.mms").info("TX initial");
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO, "powercomm.comm.packet.mms").info("TX core");
    const bool entered = sinkEntered.tryAcquire(1, 2000);
    std::atomic<bool> producerFinished{false};
    std::thread producer([&] {
        for (int i = 0; i < 1000; ++i)
            QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO, "log.comm.packet.mms").info("RX %d", i);
        producerFinished = true;
    });
    // 持续的默认类别日志也不能逐条向主线程投递通知。
    for (int i = 0; i < 1000; ++i)
        QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO, "default").info("diagnostic %d", i);
    int heartbeats = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, this, [&] { ++heartbeats; });
    heartbeat.start(10);
    QTest::qWait(250);
    const bool loggedWhileBlocked = producerFinished;
    const int observedNotices = notices.size();
    const int observedHeartbeat = heartbeats;
    releaseSink.release(); // 先解锁/回收，再断言，失败也不会遗留线程。
    producer.join();
    logger.uninstall();
    QVERIFY(entered);
    QVERIFY(loggedWhileBlocked);
    QVERIFY(observedHeartbeat > 5);
    QVERIFY(observedNotices > 0 && observedNotices < 250);
    QCOMPARE(stored.size(), 2002);
    QCOMPARE(logger.recentMessages().size(), 1000);
}

void AsyncLogWriterTest::boundedQueueReportsLossAndKeepsLatest()
{
    QSemaphore entered, release;
    QVector<AsyncLogWriter::Entry> stored;
    std::atomic<bool> first{true};
    AsyncLogWriter writer([&](const auto &entries) {
        if (first.exchange(false)) { entered.release(); release.acquire(); }
        stored += entries;
    });
    const auto entry = [](QByteArray line) {
        return AsyncLogWriter::Entry{QDate(2026, 8, 31), {"test"}, "mms", std::move(line)};
    };
    writer.enqueue(entry("first"));
    const bool sinkBlocked = entered.tryAcquire(1, 2000);
    for (int i = 0; i < 10000; ++i)
        writer.enqueue(entry(QByteArray::number(i)));
    const quint64 countDrops = writer.droppedEntries();
    // 字节上限同样生效，不能仅按条数限制大报文的内存。
    for (int i = 0; i < 32; ++i)
        writer.enqueue(entry(QByteArray(1024 * 1024, 'x')));
    writer.enqueue(entry("latest"));
    const quint64 byteDrops = writer.droppedEntries();
    release.release();
    writer.stopAndDrain();
    QVERIFY(sinkBlocked);
    QCOMPARE(countDrops, quint64(10000 - AsyncLogWriter::MaxPendingEntries));
    QVERIFY(byteDrops > countDrops);
    QCOMPARE(stored.last().line, QByteArray("latest"));
    QVERIFY(stored.at(1).line.contains("日志缓冲溢出"));
    const auto afterDrain = stored.size();
    writer.enqueue(entry("ignored after shutdown"));
    writer.stopAndDrain();
    QCOMPARE(stored.size(), afterDrain);
}

void AsyncLogWriterTest::routingRotationAndDrain()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = dir.path() + "/A";
    const QString b = dir.path() + "/B";
    QDir().mkpath(a);
    QFile large(a + "/20260831_mms.log");
    QVERIFY(large.open(QIODevice::WriteOnly));
    QVERIFY(large.resize(20 * 1024 * 1024 + 1));
    large.close();
    {
        AsyncLogWriter writer;
        writer.enqueue({QDate(2026, 8, 31), {a}, "mms", "old project"});
        writer.enqueue({QDate(2026, 8, 31), {b}, "mms", "new project"});
        writer.enqueue({QDate(2026, 9, 1), {b}, "104", "next day"});
        writer.enqueue({QDate(2026, 9, 1), {a, b}, {}, "shared system message"});
        // 无效路径不能阻断本批其他目的地或析构退出。
        writer.enqueue({QDate(2026, 9, 1), {a + "/20260831_mms.log/child", b}, {}, "after invalid path"});
    } // 正常析构必须落完已受理的记录。
    const auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    QVERIFY(QFile::exists(a + "/20260831_mms.log.1"));
    QCOMPARE(read(a + "/20260831_mms.log"), QByteArray("old project\n"));
    QCOMPARE(read(b + "/20260831_mms.log"), QByteArray("new project\n"));
    QCOMPARE(read(b + "/20260901_104.log"), QByteArray("next day\n"));
    QVERIFY(read(a + "/20260901.log").contains("shared system message"));
    QVERIFY(read(b + "/20260901.log").contains("after invalid path"));
}

QTEST_GUILESS_MAIN(AsyncLogWriterTest)
#include "asynclogwritertest.moc"
