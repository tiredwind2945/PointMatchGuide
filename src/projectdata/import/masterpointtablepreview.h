#pragma once

#include "integration/powercomm/dataparsers.h"
#include "projectdata/import/pointtableimportpreview.h"

#include <QString>
#include <memory>

/// 保留既有名称，调用方可逐步迁移到通用的 PointTableTypeSummary。
using MasterPointTypeSummary = PointTableTypeSummary;

/// 主站点表预览结果。保留解析后点表，避免用户确认偏移量后再次解析文件。
struct MasterPointTablePreview
{
    MasterPointTypeSummary yx;
    MasterPointTypeSummary yc;
    MasterPointTypeSummary yk;
    std::shared_ptr<const XlsxPointTable> pointTable;
    QString recognitionSummary;
    QString error;

    bool isValid() const { return pointTable != nullptr; }
};

/// 解析主站点表并统计各点类型的最小点号及数量。
MasterPointTablePreview loadMasterPointTablePreview(const QString &filePath);
