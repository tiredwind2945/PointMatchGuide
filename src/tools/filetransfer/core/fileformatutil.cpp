#include "fileformatutil.h"

namespace FileTransfer {

QString formatFileSize(qint64 bytes)
{
    if (bytes < 0)
        return QStringLiteral("未知");

    constexpr qint64 KB = 1024;
    constexpr qint64 MB = 1024 * KB;
    constexpr qint64 GB = 1024 * MB;

    if (bytes >= GB)
        return QStringLiteral("%1 GB (%2 字节)")
            .arg(bytes / static_cast<double>(GB), 0, 'f', 2)
            .arg(bytes);
    if (bytes >= MB)
        return QStringLiteral("%1 MB (%2 字节)")
            .arg(bytes / static_cast<double>(MB), 0, 'f', 2)
            .arg(bytes);
    if (bytes >= KB)
        return QStringLiteral("%1 KB (%2 字节)")
            .arg(bytes / static_cast<double>(KB), 0, 'f', 2)
            .arg(bytes);
    return QStringLiteral("%1 字节").arg(bytes);
}

QString formatSpeed(double bytesPerSec)
{
    if (bytesPerSec < 0.0)
        return QStringLiteral("未知");

    constexpr double KB = 1024.0;
    constexpr double MB = 1024.0 * KB;

    if (bytesPerSec >= MB)
        return QStringLiteral("%1 MB/s").arg(bytesPerSec / MB, 0, 'f', 2);
    if (bytesPerSec >= KB)
        return QStringLiteral("%1 KB/s").arg(bytesPerSec / KB, 0, 'f', 2);
    return QStringLiteral("%1 B/s").arg(bytesPerSec, 0, 'f', 0);
}

QString formatDuration(qint64 elapsedMs)
{
    if (elapsedMs < 0)
        elapsedMs = 0;

    const qint64 totalSec = elapsedMs / 1000;
    const int hours = static_cast<int>(totalSec / 3600);
    const int minutes = static_cast<int>((totalSec % 3600) / 60);
    const int seconds = static_cast<int>(totalSec % 60);

    return QStringLiteral("%1:%2:%3")
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

QString formatPercent(qint64 current, qint64 total)
{
    if (total <= 0)
        return QStringLiteral("0%");
    const int pct = static_cast<int>(current * 100 / total);
    return QStringLiteral("%1%").arg(qBound(0, pct, 100));
}

} // namespace FileTransfer
