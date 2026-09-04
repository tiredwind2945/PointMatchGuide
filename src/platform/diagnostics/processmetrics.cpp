#include "processmetrics.h"

#include <QFile>
#include <QList>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#endif

namespace {

#ifdef Q_OS_WIN
quint64 fileTime100ns(const FILETIME &value)
{
    ULARGE_INTEGER converted;
    converted.LowPart = value.dwLowDateTime;
    converted.HighPart = value.dwHighDateTime;
    return converted.QuadPart;
}

bool readProcessCpuNanoseconds(quint64 *value)
{
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return false;
    *value = (fileTime100ns(kernel) + fileTime100ns(user)) * 100ULL;
    return true;
}

qint64 readResidentBytes()
{
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    return GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))
        ? qint64(counters.WorkingSetSize) : qint64(-1);
}
#elif defined(Q_OS_LINUX)
bool readProcessCpuNanoseconds(quint64 *value)
{
    QFile file(QStringLiteral("/proc/self/stat"));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray stat = file.readAll();
    // comm 字段可含空格和括号，必须从最后一个 ')' 后再按字段拆分。
    const int closeParen = stat.lastIndexOf(')');
    if (closeParen < 0)
        return false;
    const QList<QByteArray> fields = stat.mid(closeParen + 1).simplified().split(' ');
    if (fields.size() <= 12)
        return false;
    bool userOk = false;
    bool systemOk = false;
    const quint64 userTicks = fields.at(11).toULongLong(&userOk);   // stat field 14
    const quint64 systemTicks = fields.at(12).toULongLong(&systemOk); // stat field 15
    const long ticksPerSecond = sysconf(_SC_CLK_TCK);
    if (!userOk || !systemOk || ticksPerSecond <= 0)
        return false;
    *value = (userTicks + systemTicks) * 1000000000ULL / quint64(ticksPerSecond);
    return true;
}

qint64 readResidentBytes()
{
    QFile file(QStringLiteral("/proc/self/statm"));
    if (!file.open(QIODevice::ReadOnly))
        return -1;
    const QList<QByteArray> fields = file.readAll().simplified().split(' ');
    if (fields.size() < 2)
        return -1;
    bool ok = false;
    const quint64 residentPages = fields.at(1).toULongLong(&ok);
    const long pageSize = sysconf(_SC_PAGESIZE);
    return ok && pageSize > 0 ? qint64(residentPages * quint64(pageSize)) : qint64(-1);
}
#else
bool readProcessCpuNanoseconds(quint64 *) { return false; }
qint64 readResidentBytes() { return -1; }
#endif

} // namespace

ProcessMetrics ProcessMetricsSampler::sample()
{
    ProcessMetrics result;
    result.residentBytes = readResidentBytes();

    quint64 cpuNanoseconds = 0;
    const bool cpuValid = readProcessCpuNanoseconds(&cpuNanoseconds);
    qint64 wallMilliseconds = 0;
    if (m_wallClock.isValid())
        wallMilliseconds = m_wallClock.restart();
    else
        m_wallClock.start();

    if (cpuValid && m_hasCpuBaseline && cpuNanoseconds >= m_lastCpuNanoseconds
        && wallMilliseconds > 0) {
        const quint64 cpuDelta = cpuNanoseconds - m_lastCpuNanoseconds;
        result.cpuPercent = double(cpuDelta) / (double(wallMilliseconds) * 1000000.0) * 100.0;
    }
    if (cpuValid) {
        m_lastCpuNanoseconds = cpuNanoseconds;
        m_hasCpuBaseline = true;
    }
    return result;
}
