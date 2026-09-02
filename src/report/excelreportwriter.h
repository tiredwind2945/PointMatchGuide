#pragma once

#include <QVariantMap>
#include <QString>
#include <QVector>

#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

class QTableWidget;

/// 产品 UI 层的 Excel 报表导出器；不承担任何文件解析职责。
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
    /// 导出指定顺序转发运行的参数快照、统计、逐点结果和写入尝试。
    static bool exportSequenceForwardingReport(
        const QString &filePath, const QString &projectName,
        const SequenceForwardingRunRecord &run,
        const QVector<SequenceForwardingResultRecord> &results,
        const QVector<SequenceForwardingAttemptRecord> &attempts);
};
