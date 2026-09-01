#pragma once

#include <QtGlobal>

/// 一个界面刷新窗口内的 IEC 61850 总召汇总，避免逐 RCB 更新 Widget。
struct Iec61850GiSummary
{
    quint64 startedReports = 0;
    quint64 completedReports = 0;
    quint64 startedItems = 0;
    quint64 completedItems = 0;
    quint64 segments = 0;
    qint64 maximumElapsedMs = 0;

    bool isEmpty() const;
};

/// 收集协议事件中的总召计数；不依赖 UI，可独立验证大规模 RCB 突发。
class Iec61850GiSummaryAccumulator
{
public:
    void recordStarted(int itemCount);
    void recordFinished(int segmentCount, int itemCount, qint64 elapsedMs);
    Iec61850GiSummary take();
    void clear();

private:
    Iec61850GiSummary m_summary;
};
