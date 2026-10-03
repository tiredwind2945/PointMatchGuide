#pragma once
#include <QStringList>
#include <QVector>
#include <QVariantMap>

struct FileContentRow
{
    QStringList cells;
    QString type;
    QString ied;
    QString details;
    QString reference;
};
struct FileContentSnapshot
{
    QStringList headers;
    QStringList types;
    QStringList ieds;
    QVector<FileContentRow> rows;
    QVariantMap file;
    QVector<QVariantMap> iedMetadata;
    QString expressionStatus;
    bool expressionsLoaded = false;
    QString error;
};
// Reads only the current, committed import within one thread-local transaction.
class FileContentReader
{
public:
    static FileContentSnapshot read(const QString &directory, int fileType);
};
