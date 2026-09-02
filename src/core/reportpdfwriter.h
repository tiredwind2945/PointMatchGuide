#pragma once

#include <QString>
#include "reportbuilder.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

/// 验收报告 PDF 导出器（纯 QtGui 绘制，不依赖 Qt Widgets）
///
/// 输出内容依据 ReportData::mode 调整；后台验证仅属于站内远动校核报告。
class ReportPdfWriter
{
public:
    /// 导出 PDF；成功返回 true，失败返回 false 并通过 errorOut 说明原因
    static bool write(const ReportData &data, const QString &filePath,
                      QString *errorOut = nullptr);

    /// 导出顺序转发专用 PDF，使用运行快照和逐次写入记录，不复用通用验收报告字段。
    static bool writeSequenceForwarding(const QString &projectName,
                                        const SequenceForwardingRunRecord &run,
                                        const QVector<SequenceForwardingResultRecord> &results,
                                        const QVector<SequenceForwardingAttemptRecord> &attempts,
                                        const QString &filePath,
                                        QString *errorOut = nullptr);
};
