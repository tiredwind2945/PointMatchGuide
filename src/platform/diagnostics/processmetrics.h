#pragma once

#include <QElapsedTimer>
#include <QtGlobal>

/// 当前进程的轻量运行指标。负值表示当前平台或本次采样无法提供该字段。
struct ProcessMetrics
{
    double cpuPercent = -1.0; // 进程 CPU，可超过 100%（多核并行）。
    qint64 residentBytes = -1;
};

/// 跨平台进程指标采样器；平台 API 只收敛在该实现中。
class ProcessMetricsSampler final
{
public:
    ProcessMetrics sample();

private:
    QElapsedTimer m_wallClock;
    quint64 m_lastCpuNanoseconds = 0;
    bool m_hasCpuBaseline = false;
};
