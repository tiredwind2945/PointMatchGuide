#pragma once

#include "platform/diagnostics/processmetrics.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <functional>

/// 主线程常驻性能探针：低频记录进程资源，并检测事件循环明显迟到。
class PerformanceMonitor final : public QObject
{
    Q_OBJECT
public:
    struct Config {
        int probeIntervalMs = 1000;
        int summaryIntervalMs = 60000;
        int idleSummaryIntervalMs = 600000;
        int eventLoopStallWarningMs = 250;
        double activityCpuPercent = 20.0;
        qint64 activityResidentDeltaBytes = 8 * 1024 * 1024;
    };
    using MetricsProvider = std::function<ProcessMetrics()>;

    explicit PerformanceMonitor(QObject *parent = nullptr);
    PerformanceMonitor(const Config &config, MetricsProvider metricsProvider,
                       QObject *parent = nullptr);
    ~PerformanceMonitor() override;

    void start();
    void stop();
    bool isRunning() const { return m_timer.isActive(); }

private:
    void probe();
    ProcessMetrics readMetrics();

    Config m_config;
    MetricsProvider m_metricsProvider;
    ProcessMetricsSampler m_processMetricsSampler;
    QTimer m_timer;
    QElapsedTimer m_uptime;
    qint64 m_lastProbeElapsedMs = 0;
    qint64 m_windowStartedMs = 0;
    qint64 m_windowMaximumLagMs = 0;
    qint64 m_windowStartResidentBytes = -1;
    qint64 m_windowMaximumResidentBytes = -1;
    double m_windowMaximumCpuPercent = -1.0;
    int m_windowStallCount = 0;
};
