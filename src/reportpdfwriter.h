#pragma once

#include <QString>
#include "reportbuilder.h"

/// 验收报告 PDF 导出器（纯 QtGui 绘制，不依赖 Qt Widgets）
///
/// 输出内容：标题、工程信息、统计、后台验证统计、类型统计、
/// 后台验证明细与失败/可疑明细，多页自动分页。
class ReportPdfWriter
{
public:
    /// 导出 PDF；成功返回 true，失败返回 false 并通过 errorOut 说明原因
    static bool write(const ReportData &data, const QString &filePath,
                      QString *errorOut = nullptr);
};
