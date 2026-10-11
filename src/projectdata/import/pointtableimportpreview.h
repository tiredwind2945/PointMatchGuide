#pragma once
#include <algorithm>

/// 点表单个点类型的编号摘要，用于导入前预览。
struct PointTableTypeSummary
{
    bool hasPoints = false;
    int minimumPointNo = 0;
    int pointCount = 0;
};

/// 统计原始点号；点号字段由调用方指定，不修改点表顺序或应用导入偏移。
template <typename Points, typename PointNumber>
PointTableTypeSummary summarizePointTableType(const Points &points, PointNumber pointNumber)
{
    PointTableTypeSummary summary;
    if (points.isEmpty())
        return summary;

    const auto minimum = std::min_element(
        points.cbegin(), points.cend(),
        [pointNumber](const auto &left, const auto &right) {
            return pointNumber(left) < pointNumber(right);
        });
    summary.hasPoints = true;
    summary.minimumPointNo = pointNumber(*minimum);
    summary.pointCount = points.size();
    return summary;
}
