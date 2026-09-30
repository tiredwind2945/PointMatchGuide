#pragma once
#include <QString>
#include <QVector>

struct MasterStationPointDefinition
{
    int type = 0;
    quint32 ioa = 0;
    QString name;
};
struct MasterStationPointImportResult
{
    QVector<MasterStationPointDefinition> points;
    QString error;
    QString source;
};

// Reads isolated file or engineering snapshots without database writes.
class MasterStationPointImport final
{
public:
    static MasterStationPointImportResult read(const QString &path);
    static MasterStationPointImportResult readProject(const QString &directory, int fileType = 0);
};
