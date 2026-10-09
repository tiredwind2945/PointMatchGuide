#include "projectdata/import/rcdpointtablepreview.h"

#include <algorithm>

namespace {

template <typename Points, typename PointNumber>
PointTableTypeSummary summarizePoints(const Points &points, PointNumber pointNumber)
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

QString formatParseError(const PowerComm::Error &parseError)
{
    QString message = QStringLiteral("RCD 文件解析失败，数据未入库：%1")
                          .arg(parseError.message);
    const int line = parseError.context.value(QStringLiteral("line")).toInt();
    const QString field = parseError.context.value(QStringLiteral("field")).toString();
    const QString value = parseError.context.value(QStringLiteral("value")).toString();
    QStringList details;
    if (line > 0)
        details << QStringLiteral("第 %1 行").arg(line);
    if (!field.isEmpty())
        details << QStringLiteral("字段 %1").arg(field);
    if (!value.isEmpty())
        details << QStringLiteral("值 %1").arg(value);
    if (!details.isEmpty())
        message += QStringLiteral("（%1）").arg(details.join(QStringLiteral("，")));
    return message;
}

} // namespace

RcdPointTablePreview loadRcdPointTablePreview(const QString &filePath)
{
    RcdPointTablePreview preview;
    RcdParser parser;
    const auto parseStatus = parser.parse(filePath);
    if (!parseStatus) {
        preview.error = formatParseError(parseStatus.error());
        return preview;
    }

    auto pointTable = std::make_shared<RcdPointTableData>();
    pointTable->mergedExpressions = parser.mergedExpressions();
    pointTable->yxPoints = parser.yxList();
    for(const auto &point:pointTable->yxPoints) {
        if(rcdYxPolarity(point.negative)<0) {
            preview.error=QStringLiteral("遥信点 %1 的极性无效：%2；仅接受 Positive/Negative 或 0/1。").arg(point.yxNo).arg(point.negative);
            return preview;
        }
    }
    pointTable->ycPoints = parser.ycList();
    pointTable->ykPoints = parser.ykList();
    pointTable->ytPoints = parser.ytList();
    if (pointTable->yxPoints.isEmpty() && pointTable->ycPoints.isEmpty()
        && pointTable->ykPoints.isEmpty() && pointTable->ytPoints.isEmpty()) {
        preview.error = QStringLiteral("未从文件中解析到有效的遥信/遥测/遥控/遥调数据。");
        return preview;
    }

    const auto saveMergedErrors = [&parser, &pointTable](const auto &points) {
        for (const auto &point : points)
            pointTable->mergedErrorsByReference.insert(
                point.reference, parser.mergedErrors(point.reference));
    };
    saveMergedErrors(pointTable->yxPoints);
    saveMergedErrors(pointTable->ycPoints);

    preview.yx = summarizePoints(
        pointTable->yxPoints, [](const YXInfo &point) { return point.yxNo; });
    preview.yc = summarizePoints(
        pointTable->ycPoints, [](const YCInfo &point) { return point.ycNo; });
    preview.yk = summarizePoints(
        pointTable->ykPoints, [](const YKInfo &point) { return point.ykNo; });
    preview.yt = summarizePoints(
        pointTable->ytPoints, [](const YTInfo &point) { return point.ytNo; });
    preview.pointTable = std::move(pointTable);
    return preview;
}

int rcdYxPolarity(const QString &value)
{
    const auto token=value.trimmed();
    if(token=="0" || token.compare("Positive",Qt::CaseInsensitive)==0)return 0;
    if(token=="1" || token.compare("Negative",Qt::CaseInsensitive)==0)return 1;
    return -1;
}
