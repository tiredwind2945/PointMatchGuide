#pragma once

/******************************************************************************
 * EXCEL 文件解析器
 * 负责解析 EXCEL 文件，提取遥信、遥测、遥调、遥控等信息，并提供接口供外部获取这些信息
 * 这里解析的EXCEL文件是一个主站点表，从其中提取遥信遥测信息
 * *****************************************************************************/

#include <QDebug>
class QTableWidget;

struct XlsxPoint
{
    int id;             // 点号
    QString name;       // 间隔名称
    QString desc;       // 信号描述
};

class XlsxParser
{
public:
    XlsxParser();
    ~XlsxParser();

    QList<XlsxPoint> parseSheet(const QString &filePath, const QString &sheetName);
    static void exportDataTable(const QString &filePath, QTableWidget *table);

    QList<XlsxPoint> getYXPoints(const QString &filePath);
    QList<XlsxPoint> getYCPoints(const QString &filePath);
};
