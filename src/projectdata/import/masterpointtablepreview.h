#pragma once

#include "integration/powercomm/dataparsers.h"

#include <QString>
#include <memory>

/// 主站点表单个点类型的编号摘要，用于导入前预览。
struct MasterPointTypeSummary
{
    bool hasPoints = false;
    int minimumPointNo = 0;
    int pointCount = 0;
};

/// 主站点表预览结果。保留解析后点表，避免用户确认偏移量后再次解析文件。
struct MasterPointTablePreview
{
    MasterPointTypeSummary yx;
    MasterPointTypeSummary yc;
    MasterPointTypeSummary yk;
    std::shared_ptr<const XlsxPointTable> pointTable;
    QString error;

    bool isValid() const { return pointTable != nullptr; }
};

/// 解析主站点表并统计各点类型的最小点号及数量。
MasterPointTablePreview loadMasterPointTablePreview(const QString &filePath);
