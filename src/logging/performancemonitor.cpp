#include "performancemonitor.h"

#include "logcategories.h"
#include "performancelog.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QtGlobal>
#include <utility>

namespace {

void addProcessMetrics(QJsonObject &fields, const ProcessMetrics &metrics)
{
    if (metrics.cpuPercent >= 0.0)
        fields.insert(QStringLiteral("process_cpu_percent"), metrics.cpuPercent);
    if (metrics.residentBytes >= 0)
        fields.insert(QStringLiteral("resident_bytes"), double(metrics.residentBytes));
}

} // namespace

PerformanceMonitor::PerformanceMonitor(QObject *parent)
    : PerformanceMonitor(Config{}, MetricsProvider{}, parent)
{
}

PerformanceMonitor::PerformanceMonitor(const Config &config,
                                       MetricsProvider metricsProvider,
                                       QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_metricsProvider(std::move(metricsProvider))
{
    m_config.probeIntervalMs = qMax(1, m_config.probeIntervalMs);
    m_config.summaryIntervalMs = qMax(m_config.probeIntervalMs,
                                      m_config.summaryIntervalMs);
    m_config.idleSummaryIntervalMs = qMax(m_config.summaryIntervalMs,
                                          m_config.idleSummaryIntervalMs);
    m_config.eventLoopStallWarningMs = qMax(1, m_config.eventLoopStallWarningMs);
    m_config.activityCpuPercent = qMax(0.0, m_config.activityCpuPercent);
    m_config.activityResidentDeltaBytes = qMax<qint64>(
        0, m_config.activityResidentDeltaBytes);
    m_timer.setInterval(m_config.probeIntervalMs);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &PerformanceMonitor::probe);
}

PerformanceMonitor::~PerformanceMonitor()
{
    stop();
}

void PerformanceMonitor::start()
{
    if (m_timer.isActive())
        return;
    m_uptime.start();
    m_lastProbeElapsedMs = 0;
    m_windowStartedMs = 0;
    m_windowMaximumLagMs = 0;
    m_windowStallCount = 0;
    const ProcessMetrics metrics = readMetrics();
    m_windowStartResidentBytes = metrics.residentBytes;
    m_windowMaximumResidentBytes = metrics.residentBytes;
    m_windowMaximumCpuPercent = metrics.cpuPercent;

    QJsonObject fields{
        {QStringLiteral("process_id"), QString::number(QCoreApplication::applicationPid())},
        {QStringLiteral("probe_interval_ms"), m_config.probeIntervalMs},
        {QStringLiteral("summary_interval_ms"), m_config.summaryIntervalMs},
        {QStringLiteral("idle_summary_interval_ms"), m_config.idleSummaryIntervalMs},
        {QStringLiteral("stall_warning_ms"), m_config.eventLoopStallWarningMs}
    };
    addProcessMetrics(fields, metrics);
    qCInfo(PointMatchGuide::Logging::runtimePerformanceSummaryCategory).noquote()
        << performanceLogEvent(QStringLiteral("monitor_started"), fields);
    m_timer.start();
}

void PerformanceMonitor::stop()
{
    if (!m_timer.isActive())
        return;
    m_timer.stop();
    const ProcessMetrics metrics = readMetrics();
    QJsonObject fields{
        {QStringLiteral("process_id"), QString::number(QCoreApplication::applicationPid())},
        {QStringLiteral("uptime_ms"), double(m_uptime.elapsed())},
        {QStringLiteral("window_max_event_loop_lag_ms"), double(m_windowMaximumLagMs)},
        {QStringLiteral("window_stall_count"), m_windowStallCount}
    };
    addProcessMetrics(fields, metrics);
    if (m_windowMaximumCpuPercent >= 0.0)
        fields.insert(QStringLiteral("window_max_process_cpu_percent"),
                      m_windowMaximumCpuPercent);
    if (m_windowMaximumResidentBytes >= 0)
        fields.insert(QStringLiteral("window_max_resident_bytes"),
                      double(m_windowMaximumResidentBytes));
    qCInfo(PointMatchGuide::Logging::runtimePerformanceSummaryCategory).noquote()
        << performanceLogEvent(QStringLiteral("monitor_stopped"), fields);
    m_uptime.invalidate();
}

ProcessMetrics PerformanceMonitor::readMetrics()
{
    return m_metricsProvider ? m_metricsProvider() : m_processMetricsSampler.sample();
}

void PerformanceMonitor::probe()
{
    const qint64 elapsedMs = m_uptime.elapsed();
    const qint64 actualIntervalMs = elapsedMs - m_lastProbeElapsedMs;
    const qint64 lagMs = qMax<qint64>(0, actualIntervalMs - m_config.probeIntervalMs);
    m_lastProbeElapsedMs = elapsedMs;
    m_windowMaximumLagMs = qMax(m_windowMaximumLagMs, lagMs);
    const ProcessMetrics metrics = readMetrics();
    if (metrics.cpuPercent >= 0.0)
        m_windowMaximumCpuPercent = qMax(m_windowMaximumCpuPercent,
                                         metrics.cpuPercent);
    if (metrics.residentBytes >= 0)
        m_windowMaximumResidentBytes = qMax(m_windowMaximumResidentBytes,
                                            metrics.residentBytes);

    if (lagMs >= m_config.eventLoopStallWarningMs) {
        ++m_windowStallCount;
        QJsonObject fields{
            {QStringLiteral("process_id"), QString::number(QCoreApplication::applicationPid())},
            {QStringLiteral("uptime_ms"), double(elapsedMs)},
            {QStringLiteral("actual_interval_ms"), double(actualIntervalMs)},
            {QStringLiteral("event_loop_lag_ms"), double(lagMs)}
        };
        addProcessMetrics(fields, metrics);
        qCWarning(PointMatchGuide::Logging::runtimePerformanceCategory).noquote()
            << performanceLogEvent(QStringLiteral("event_loop_stall"), fields);
    }

    const qint64 windowMs = elapsedMs - m_windowStartedMs;
    if (windowMs < m_config.summaryIntervalMs)
        return;

    const qint64 residentDeltaBytes = metrics.residentBytes >= 0
            && m_windowStartResidentBytes >= 0
        ? metrics.residentBytes - m_windowStartResidentBytes : 0;
    const bool hasResidentDelta = metrics.residentBytes >= 0
        && m_windowStartResidentBytes >= 0;
    const bool activityObserved = m_windowStallCount > 0
        || (m_windowMaximumCpuPercent >= m_config.activityCpuPercent
            && m_windowMaximumCpuPercent >= 0.0)
        || (hasResidentDelta
            && qAbs(residentDeltaBytes) >= m_config.activityResidentDeltaBytes);
    if (!activityObserved && windowMs < m_config.idleSummaryIntervalMs)
        return;

    QJsonObject fields{
        {QStringLiteral("process_id"), QString::number(QCoreApplication::applicationPid())},
        {QStringLiteral("uptime_ms"), double(elapsedMs)},
        {QStringLiteral("window_ms"), double(windowMs)},
        {QStringLiteral("summary_reason"), activityObserved
             ? QStringLiteral("activity") : QStringLiteral("idle_heartbeat")},
        {QStringLiteral("max_event_loop_lag_ms"), double(m_windowMaximumLagMs)},
        {QStringLiteral("stall_count"), m_windowStallCount}
    };
    addProcessMetrics(fields, metrics);
    if (m_windowMaximumCpuPercent >= 0.0)
        fields.insert(QStringLiteral("max_process_cpu_percent"),
                      m_windowMaximumCpuPercent);
    if (m_windowMaximumResidentBytes >= 0)
        fields.insert(QStringLiteral("max_resident_bytes"),
                      double(m_windowMaximumResidentBytes));
    if (hasResidentDelta) {
        fields.insert(QStringLiteral("resident_delta_bytes"),
                      double(residentDeltaBytes));
    }
    qCInfo(PointMatchGuide::Logging::runtimePerformanceSummaryCategory).noquote()
        << performanceLogEvent(QStringLiteral("runtime_summary"), fields);

    m_windowStartedMs = elapsedMs;
    m_windowMaximumLagMs = 0;
    m_windowStallCount = 0;
    m_windowStartResidentBytes = metrics.residentBytes;
    m_windowMaximumResidentBytes = metrics.residentBytes;
    m_windowMaximumCpuPercent = metrics.cpuPercent;
}
