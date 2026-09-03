#include "projectdata/import/masterpointtablepreview.h"

#include <algorithm>

namespace {

MasterPointTypeSummary summarizePoints(const QList<XlsxPoint> &points)
{
    MasterPointTypeSummary summary;
    if (points.isEmpty())
        return summary;

    const auto minimum = std::min_element(
        points.cbegin(), points.cend(),
        [](const XlsxPoint &left, const XlsxPoint &right) { return left.id < right.id; });
    summary.hasPoints = true;
    summary.minimumPointNo = minimum->id;
    summary.pointCount = points.size();
    return summary;
}

} // namespace

MasterPointTablePreview loadMasterPointTablePreview(const QString &filePath)
{
    MasterPointTablePreview preview;
    const auto result = XlsxParser::parse(filePath);
    if (!result) {
        preview.error = result.error().message;
        return preview;
    }

    auto pointTable = std::make_shared<XlsxPointTable>(result.value());
    if (pointTable->yxPoints.isEmpty()
        && pointTable->ycPoints.isEmpty()
        && pointTable->ykPoints.isEmpty()) {
        preview.error = QStringLiteral(
            "未从文件中解析到有效的遥信/遥测/遥控数据。\n请检查 Sheet 名称与表头格式。");
        return preview;
    }

    preview.yx = summarizePoints(pointTable->yxPoints);
    preview.yc = summarizePoints(pointTable->ycPoints);
    preview.yk = summarizePoints(pointTable->ykPoints);
    preview.pointTable = std::move(pointTable);
    return preview;
}
