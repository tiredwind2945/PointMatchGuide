#pragma once

#include <QDateTime>
#include <QString>
#include <QtGlobal>

/// Frozen station task row. Identity and diagnostics survive engineering reimports.
struct MasterStationTaskPoint
{
    int masterPointId = 0;
    quint32 ioa = 0;
    int pointType = 0;
    QString pointName;
    QString iedName;
    QString reference;
    int mappingId = 0;
    int childMemberId = 0;
    QString diagnostic;
};

/// Append-only lifecycle audit. Sequence references the last persisted point sample.
struct MasterStationTaskEvent
{
    QString action;
    QString operatorName;
    quint64 sequence = 0;
    QDateTime timestamp;
    QString reason;
};
