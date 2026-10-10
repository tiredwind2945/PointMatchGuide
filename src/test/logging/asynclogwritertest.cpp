#include "logging/logconfiguration.h"
#include "logging/logcategories.h"
#include "logging/performancemonitor.h"

#include <powercomm/common/logcategories.h>
#include <powercomm/logging/LogManager.h>

#include <QDate>
#include <QFile>
#include <QLoggingCategory>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class AsyncLogWriterTest final : public QObject
{
    Q_OBJECT
private slots:
    void releaseDefaultsDisableCorePacketDebug();
    void productAndCoreCategoriesCoexist();
    void productRoutesCoreAnd103Logs();
    void packetLogsDoNotNotifyUi();
    void performanceSummaryIsGlobalOnly();
    void performanceMonitorUsesSharedRuntime();
    void performanceMonitorCoalescesIdleSummaries();
};

namespace {

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

PowerComm::Logging::LogManagerConfig temporaryConfig(const QString &base)
{
    auto config = pointMatchLogConfiguration();
    config.baseDirectory = base;
    return config;
}

QString datedLog(const QString &base, const QString &folder)
{
    return base + '/' + folder + '/'
        + QDate::currentDate().toString(QStringLiteral("yyyyMMdd"))
        + QStringLiteral(".log");
}

} // namespace

void AsyncLogWriterTest::releaseDefaultsDisableCorePacketDebug()
{
#ifdef QT_DEBUG
    QSKIP("Debug 构建按设计允许调试日志");
#else
    if (!qEnvironmentVariableIsEmpty("QT_LOGGING_RULES"))
        QSKIP("外部日志规则拥有更高优先级");
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    PowerComm::Logging::LogManager logger(temporaryConfig(temporary.path()));
    QVERIFY(logger.install());
    QLoggingCategory category("powercomm.comm.packet.mms");
    QVERIFY(!category.isDebugEnabled());
    logger.uninstall();
#endif
}

void AsyncLogWriterTest::productAndCoreCategoriesCoexist()
{
    QCOMPARE(QByteArray(PointMatchGuide::Logging::communicationCategory().categoryName()),
             QByteArrayLiteral("log.comm"));
    QCOMPARE(QByteArray(PowerComm::Logging::communicationCategory().categoryName()),
             QByteArrayLiteral("powercomm.comm"));
    QVERIFY(&PointMatchGuide::Logging::communicationCategory()
            != &PowerComm::Logging::communicationCategory());
}

void AsyncLogWriterTest::productRoutesCoreAnd103Logs()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString global = temporary.path() + QStringLiteral("/global");
    const QString project = temporary.path() + QStringLiteral("/project");
    PowerComm::Logging::LogManager logger(temporaryConfig(global));
    QVERIFY(logger.install());
    logger.setContextDirectory(project);
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "powercomm.comm").info("core connection event");
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "powercomm.comm.packet.103").info("TX 103 frame");
    logger.uninstall();

    const QString date = QDate::currentDate().toString(QStringLiteral("yyyyMMdd"));
    QVERIFY(readFile(global + "/system/" + date + ".log").contains("core connection event"));
    QVERIFY(readFile(project + "/logs/system/" + date + ".log")
                .contains("core connection event"));
    const auto packet = readFile(project + "/logs/communication/" + date + "_103.log");
    QVERIFY(packet.startsWith(QDate::currentDate().toString("yyyy-MM-dd").toUtf8()));
    QVERIFY(packet.endsWith(" INFO powercomm.comm.packet.103 TX 103 frame\n"));
}

void AsyncLogWriterTest::packetLogsDoNotNotifyUi()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    PowerComm::Logging::LogManager logger(temporaryConfig(temporary.path()));
    QVERIFY(logger.install());
    QSignalSpy notices(&logger, &PowerComm::Logging::LogManager::messageLogged);
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO, "log.app").info("visible event");
    QMessageLogger(__FILE__, __LINE__, Q_FUNC_INFO,
                   "powercomm.comm.packet.mms").info("hidden packet");
    QTRY_COMPARE_WITH_TIMEOUT(notices.size(), 1, 1000);
    logger.uninstall();
    QCOMPARE(logger.recentMessages().size(), 1);
}

void AsyncLogWriterTest::performanceSummaryIsGlobalOnly()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString global = temporary.path() + QStringLiteral("/global");
    const QString project = temporary.path() + QStringLiteral("/project");
    PowerComm::Logging::LogManager logger(temporaryConfig(global));
    QVERIFY(logger.install());
    logger.setContextDirectory(project);
    qCInfo(PointMatchGuide::Logging::runtimePerformanceCategory).noquote()
        << QStringLiteral("{\"event\":\"project_performance\"}");
    qCInfo(PointMatchGuide::Logging::runtimePerformanceSummaryCategory).noquote()
        << QStringLiteral("{\"event\":\"process_summary\"}");
    logger.uninstall();

    const QByteArray globalLog = readFile(datedLog(global, QStringLiteral("performance")));
    const QByteArray projectLog = readFile(
        datedLog(project, QStringLiteral("logs/performance")));
    QVERIFY(globalLog.contains("project_performance"));
    QVERIFY(globalLog.contains("process_summary"));
    QVERIFY(projectLog.contains("project_performance"));
    QVERIFY(!projectLog.contains("process_summary"));
}

void AsyncLogWriterTest::performanceMonitorUsesSharedRuntime()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString global = temporary.path();
    PowerComm::Logging::LogManager logger(temporaryConfig(global));
    QVERIFY(logger.install());

    PerformanceMonitor::Config config;
    config.probeIntervalMs = 20;
    config.summaryIntervalMs = 50;
    config.idleSummaryIntervalMs = 200;
    config.eventLoopStallWarningMs = 30;
    config.activityCpuPercent = 10.0;
    config.activityResidentDeltaBytes = 128;
    qint64 residentBytes = 1024;
    PerformanceMonitor monitor(config, [&] {
        residentBytes += 256;
        return ProcessMetrics{12.5, residentBytes};
    });
    monitor.start();
    QTest::qWait(30);
    QTest::qSleep(80);
    QTest::qWait(80);
    monitor.stop();
    logger.uninstall();

    const QByteArray stored = readFile(datedLog(global, QStringLiteral("performance")));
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
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    PowerComm::Logging::LogManager logger(temporaryConfig(temporary.path()));
    QVERIFY(logger.install());

    PerformanceMonitor::Config config;
    config.probeIntervalMs = 10;
    config.summaryIntervalMs = 30;
    config.idleSummaryIntervalMs = 90;
    config.eventLoopStallWarningMs = 1000;
    config.activityCpuPercent = 20.0;
    config.activityResidentDeltaBytes = 1024;
    PerformanceMonitor monitor(config, [] { return ProcessMetrics{0.0, 4096}; });
    monitor.start();
    QTest::qWait(130);
    monitor.stop();
    logger.uninstall();

    const QByteArray stored = readFile(
        datedLog(temporary.path(), QStringLiteral("performance")));
    QCOMPARE(stored.count("\"event\":\"runtime_summary\""), 1);
    QVERIFY(stored.contains("\"summary_reason\":\"idle_heartbeat\""));
}

QTEST_GUILESS_MAIN(AsyncLogWriterTest)
#include "asynclogwritertest.moc"
