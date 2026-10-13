#pragma once
#include <QString>
#include <QVector>

enum class BayPointSource { Rcd = 1, Master = 2 };

struct BayRecord
{
    int id = 0;
    int projectId = 0;
    QString name;
};

struct PointBayBinding
{
    int projectId = 0;
    int bayId = 0;
    int rcdPointId = 0;
    int masterPointId = 0;
    QString bayName;
};

struct BayPointRecord
{
    int pointId = 0;
    int pointType = 0;
    int pointNo = 0;
    int ioa = 0;
    QString name;
    int bayId = 0;
    QString bayName;
    QString baySource;
};

struct BaySnapshot
{
    BayPointSource source = BayPointSource::Rcd;
    QString mode;
    QVector<BayRecord> bays;
    QVector<BayPointRecord> points;
    QString error;
};

struct BayWriteResult
{
    int bayId = 0;
    QString error;
};
