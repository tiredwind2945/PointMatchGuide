#pragma once

#include <QString>

namespace FileTransfer {

/// 格式化文件大小为人类可读字符串（如 "12.34 MB"）
QString formatFileSize(qint64 bytes);

/// 格式化传输速度（如 "256.00 KB/s"）
QString formatSpeed(double bytesPerSec);

/// 格式化耗时（如 "00:00:16"）
QString formatDuration(qint64 elapsedMs);

/// 格式化进度百分比字符串
QString formatPercent(qint64 current, qint64 total);

} // namespace FileTransfer
