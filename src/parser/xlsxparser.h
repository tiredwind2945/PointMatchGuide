#pragma once

/******************************************************************************
 * EXCEL 文件解析器
 * 负责解析 EXCEL 文件，提取遥信、遥测信息
 * *****************************************************************************/

#include <QString>
#include <QList>

class QTableWidget;

struct XlsxPoint
{
    int id = 0;             // 点号
    QString name;           // 间隔名称
    QString desc;           // 信号描述
};

class XlsxParser
{
public:
    XlsxParser();
    ~XlsxParser();

    static bool isValidFile(const QString &filePath, const QString &sheetName);

    QList<XlsxPoint> parseSheet(const QString &filePath, const QString &sheetName,
                                int headerRow = 1);

    static void exportDataTable(const QString &filePath, QTableWidget *table);

    QList<XlsxPoint> getYXPoints(const QString &filePath);
    QList<XlsxPoint> getYCPoints(const QString &filePath);
};
