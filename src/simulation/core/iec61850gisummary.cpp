#include "iec61850gisummary.h"

#include <QtGlobal>

bool Iec61850GiSummary::isEmpty() const
{
    return startedReports == 0 && completedReports == 0;
}

void Iec61850GiSummaryAccumulator::recordStarted(int itemCount)
{
    ++m_summary.startedReports;
    m_summary.startedItems += quint64(qMax(0, itemCount));
}

void Iec61850GiSummaryAccumulator::recordFinished(
    int segmentCount, int itemCount, qint64 elapsedMs)
{
    ++m_summary.completedReports;
    m_summary.segments += quint64(qMax(0, segmentCount));
    m_summary.completedItems += quint64(qMax(0, itemCount));
    m_summary.maximumElapsedMs = qMax(m_summary.maximumElapsedMs,
                                      qMax<qint64>(0, elapsedMs));
}

Iec61850GiSummary Iec61850GiSummaryAccumulator::take()
{
    const Iec61850GiSummary result = m_summary;
    clear();
    return result;
}

void Iec61850GiSummaryAccumulator::clear()
{
    m_summary = {};
}
