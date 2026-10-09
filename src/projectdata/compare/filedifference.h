#pragma once
#include <QMap>
#include <QString>
#include <QVector>
struct FileDifferenceRow
{
    QString diffType, key, kind, field, oldVal, newVal;
};
class FileDifference final
{
public:
    using RecordMap = QMap<QString, QMap<QString, QString>>;
    using DiffRow = FileDifferenceRow;
    static bool collectScd(const QString& path, RecordMap* map, QString* error);
    static bool collectMaster(const QString& path, RecordMap* map, QString* error);
    static bool collectRcd(const QString& path, RecordMap* map, QString* error);
    static QString recordSummary(const QMap<QString, QString>& fields);
    static void computeDiff(const RecordMap& oldMap, const RecordMap& newMap, QVector<DiffRow>* rows);
};
