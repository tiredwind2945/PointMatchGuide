#include "projectdata/import/masterpointtablepreview.h"

#include <QStringList>
#include <algorithm>

namespace {

QString excelColumnName(int column)
{
    QString name;
    while (column > 0) {
        --column;
        name.prepend(QChar(static_cast<ushort>('A' + column % 26)));
        column /= 26;
    }
    return name;
}

QString formatRecognition(const QString &pointType, const XlsxSheetImportInfo &info)
{
    if (!info.hasSheet())
        return QStringLiteral("%1：未识别到对应工作表").arg(pointType);

    QString text = QStringLiteral(
        "%1：工作表“%2”，点号列“%3”（%4），信号列“%5”（%6），第%7行表头；读取%8点")
        .arg(pointType, info.sheetName, info.pointHeader.simplified(),
             excelColumnName(info.pointColumn), info.signalHeader.simplified(),
             excelColumnName(info.signalColumn))
        .arg(info.headerRow)
        .arg(info.parsedRowCount);
    if (info.fallbackPointHeader)
        text += QStringLiteral("，点号列使用兼容兜底规则");
    if (info.candidateSheetCount > 1)
        text += QStringLiteral("，已从%1个候选工作表中选择").arg(info.candidateSheetCount);
    if (info.skippedRowCount() > 0) {
        text += QStringLiteral("；跳过%1行（无效点号%2、信号为空%3）")
                    .arg(info.skippedRowCount())
                    .arg(info.invalidPointNoRowCount)
                    .arg(info.emptySignalRowCount);
    }
    if (info.duplicatePointNoRowCount > 0)
        text += QStringLiteral("；发现%1行重复点号").arg(info.duplicatePointNoRowCount);
    return text;
}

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
    preview.recognitionSummary = QStringList{
        formatRecognition(QStringLiteral("遥信"), pointTable->yxInfo),
        formatRecognition(QStringLiteral("遥测"), pointTable->ycInfo),
        formatRecognition(QStringLiteral("遥控"), pointTable->ykInfo)
    }.join(QLatin1Char('\n'));
    preview.pointTable = std::move(pointTable);
    return preview;
}
