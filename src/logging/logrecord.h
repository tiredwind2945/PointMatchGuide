#pragma once
#include <QDateTime>
#include <QVariantMap>
#include <QVector>

// Presentation values extracted from log text, never protocol decoding or inferred attribution.
struct LogRecord {
    quint64 id = 0;
    QDateTime time;
    int level = 0, kind = 0, bytes = -1;
    QString category, text, protocol, channel, direction, hex, event;
    QVariantList metrics;
    bool truncated = false;
    QVariantMap details() const;
    qint64 memoryBytes() const;
};
LogRecord makeLogRecord(const QDateTime &time, int level, const QString &category,
                        const QString &text, int kind = 0, bool truncated = false);
QString logKindName(int kind);
QByteArray logRecordsCsv(const QVector<LogRecord> &rows);
