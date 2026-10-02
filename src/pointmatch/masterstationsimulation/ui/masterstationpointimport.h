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

// Reads saved engineering points only; source file loading belongs to data import.
class MasterStationPointImport final
{
public:
    static MasterStationPointImportResult readProject(const QString &directory);
};
