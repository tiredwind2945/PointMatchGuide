#pragma once
#include <QStringList>
#include <QVector>

struct FileContentRow
{
    QStringList cells;
    QString type;
    QString ied;
    QString details;
};
struct FileContentSnapshot
{
    QStringList headers;
    QStringList types;
    QStringList ieds;
    QVector<FileContentRow> rows;
    QString error;
};
// Reads only the current, committed import within one thread-local transaction.
class FileContentReader
{
public:
    static FileContentSnapshot read(const QString &directory, int fileType);
};
