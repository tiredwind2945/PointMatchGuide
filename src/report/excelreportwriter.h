#pragma once

#include <QVariantMap>
#include <QString>

class QTableWidget;

/// 产品 UI 层的 Excel 报表导出器；不承担任何文件解析职责。
class ExcelReportWriter
{
public:
    static void exportDataTable(const QString &filePath, QTableWidget *table);
    static void exportCoherenceReport(const QString &filePath, QTableWidget *table,
                                      const QVariantMap &stats);
    static void exportValidationReport(const QString &filePath, QTableWidget *table,
                                       const QVariantMap &stats);
    static bool exportAcceptanceReport(const QString &filePath, QTableWidget *table,
                                       const QVariantMap &stats);
};

