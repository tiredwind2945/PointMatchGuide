#pragma once

#include <QString>
#include <QVector>

#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

/// 顺序转发模式专属报告导出。
///
/// 顺序转发的 Excel/PDF 报告结构与其领域记录强相关，归属本模式模块，
/// 避免 report 通用输出层反向依赖顺序转发领域类型。
namespace SequenceForwardingReportExport {

/// 导出指定顺序转发运行的参数快照、统计、逐点结果和写入尝试（Excel）。
bool exportExcel(const QString &filePath, const QString &projectName,
                 const SequenceForwardingRunRecord &run,
                 const QVector<SequenceForwardingResultRecord> &results,
                 const QVector<SequenceForwardingAttemptRecord> &attempts,
                 const QString &reportId = {}, const QString &signedBy = {},
                 const QString &signedAt = {});

/// 导出顺序转发专用 PDF，使用运行快照和逐次写入记录，不复用通用验收报告字段。
bool exportPdf(const QString &projectName,
               const SequenceForwardingRunRecord &run,
               const QVector<SequenceForwardingResultRecord> &results,
               const QVector<SequenceForwardingAttemptRecord> &attempts,
               const QString &filePath, QString *errorOut = nullptr,
               const QString &reportId = {}, const QString &signedBy = {},
               const QString &signedAt = {});

}  // namespace SequenceForwardingReportExport
