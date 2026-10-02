#pragma once
#include <QStringList>
#include <QVector>
struct TableReport
{
    QString title;
    QStringList metadata, headers;
    QVector<QStringList> rows;
};
class TableReportWriter final
{
public:
    // Publish a complete value snapshot; refuse an existing destination and escape formula-like text.
    static QString write(const TableReport& report, const QString& path);
};
