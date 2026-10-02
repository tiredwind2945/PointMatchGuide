#pragma once
#include <QString>
#include <QVector>

struct MasterStationStoredPoint
{
    int type = 0;
    qint64 address = 0;
    QString name;
};
struct MasterStationPointSnapshot
{
    int fileType = 0;
    QString source;
    QVector<MasterStationStoredPoint> points;
    QString error;
};

class MasterStationPointRepository final
{
public:
    // A single read transaction freezes current file metadata and stored addresses.
    // Only the master table registered by data import supplies point definitions.
    static MasterStationPointSnapshot read(const QString &directory);
};
