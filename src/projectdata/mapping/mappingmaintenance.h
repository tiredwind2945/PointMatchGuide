#pragma once
#include "store/pointdata/pointdatarecords.h"
#include <QVector>
struct MappingMaintenanceSnapshot
{
    QVector<RcdPointRecord> rcd;
    QVector<ScdPointRecord> scd;
    QVector<MasterPointRecord> master;
    QVector<PointMappingRecord> mappings;
    QString error;
};
struct MappingMaintenanceWrite
{
    enum Kind
    {
        Save,
        Reset,
        Confirm
    } kind = Save;
    PointMappingRecord expected;
    int scdId = 0, rcdId = 0, masterId = 0;
    bool confirmed = false;
    QString notes, operatorName;
};
class MappingMaintenance final
{
public:
    static MappingMaintenanceSnapshot read(const QString& directory);
    static QString write(const QString& directory, const MappingMaintenanceWrite& request);
};
