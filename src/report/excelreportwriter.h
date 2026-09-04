#pragma once

#include <QVariantMap>
#include <QString>
#include <QVector>

class QTableWidget;

/// 产品 UI 层的 Excel 报表导出器；不承担任何文件解析职责。
///
/// 顺序转发报告结构与其领域记录强相关，由 sequenceforwarding/report 专属导出器负责，
/// 本通用层只保留基于 QTableWidget 的通用数据导出。
class ExcelReportWriter
{
public:
    static void exportDataTable(const QString &filePath, QTableWidget *table);
    static bool exportCoherenceReport(const QString &filePath, QTableWidget *table,
                                      const QVariantMap &stats);
    static bool exportValidationReport(const QString &filePath, QTableWidget *table,
                                       const QVariantMap &stats);
    static bool exportAcceptanceReport(const QString &filePath, QTableWidget *table,
                                       const QVariantMap &stats);
};
