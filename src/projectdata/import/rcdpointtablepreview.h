#pragma once

#include "integration/powercomm/dataparsers.h"
#include "projectdata/import/pointtableimportpreview.h"

#include <QHash>
#include <QString>
#include <QStringList>
#include <memory>

/// RCD 解析后的稳定值快照，可在线程间只读复用。
struct RcdPointTableData
{
    QVector<YXInfo> yxPoints;
    QVector<YCInfo> ycPoints;
    QVector<YKInfo> ykPoints;
    QVector<YTInfo> ytPoints;
    QHash<QString, QStringList> mergedErrorsByReference;
    QMap<QString, QString> mergedExpressions;
};

/// RCD 导入前预览。保留解析结果，用户确认偏移后不再重复解析大文件。
struct RcdPointTablePreview
{
    PointTableTypeSummary yx;
    PointTableTypeSummary yc;
    PointTableTypeSummary yk;
    PointTableTypeSummary yt;
    std::shared_ptr<const RcdPointTableData> pointTable;
    QString error;

    bool isValid() const { return pointTable != nullptr; }
};

/// 解析 RCD 并统计四遥最小点号及数量。
RcdPointTablePreview loadRcdPointTablePreview(const QString &filePath);

/// RCD 极性字段：Positive/0 → 0，Negative/1 → 1；未知返回 -1。
int rcdYxPolarity(const QString &value);
