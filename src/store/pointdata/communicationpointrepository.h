#pragma once
#include <QString>
#include <QVector>

struct CommunicationPointDefinition
{
    int type = 0;
    quint32 ioa = 0;
    QString name;
};
struct CommunicationPointSnapshot
{
    QVector<CommunicationPointDefinition> points;
    QString error;
};
class CommunicationPointRepository final
{
public:
    // Saved wire addresses only; diagnostic comparisons never reapply import offsets.
    static CommunicationPointSnapshot read(const QString &directory);
};
