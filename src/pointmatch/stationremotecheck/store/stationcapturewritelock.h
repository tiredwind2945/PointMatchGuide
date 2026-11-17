#pragma once

#include <QMutex>

// Result and capture workers write the same SQLite database during one run.
inline QMutex &stationCaptureWriteMutex()
{
    static QMutex mutex;
    return mutex;
}

constexpr int stationCaptureBusyTimeoutMs = 5000;
