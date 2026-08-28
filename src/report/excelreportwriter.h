#pragma once

#include <QVariantMap>
#include <QString>
#include <QVector>

#include "core/sequenceforwardingtypes.h"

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
    /// 导出顺序转发最新一轮的参数快照、统计和逐点执行记录。
    static bool exportSequenceForwardingReport(
        const QString &filePath, const QString &projectName,
        const SequenceForwardingRunRecord &run,
        const QVector<SequenceForwardingResultRecord> &results);
};
