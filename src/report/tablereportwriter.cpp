#include "tablereportwriter.h"
#include "xlsxdocument.h"
#include "xlsxformat.h"
#include "xlsxworksheet.h"
#include <QFileInfo>
#include <QDir>
#include <QTemporaryDir>
#include <QFile>
QString TableReportWriter::write(const TableReport& r, const QString& path)
{
    const QFileInfo target(path);
    if (target.suffix().toLower() != "xlsx" || !target.dir().exists())
        return QStringLiteral("请选择有效目录中的 .xlsx 文件。");
    if (target.exists() || target.isSymLink())
        return QStringLiteral("目标文件已存在，请选择新名称。");
    if (r.headers.isEmpty() || r.rows.size() + r.metadata.size() + 4 > 1048576 || r.headers.size() > 16384)
        return QStringLiteral("报告表格为空或超过 Excel 容量。");
    QTemporaryDir staging(target.dir().filePath(".table-export-XXXXXX"));
    if (!staging.isValid())
        return QStringLiteral("无法创建报告暂存目录。");
    QXlsx::Document doc;
    QXlsx::Format title, header;
    title.setFontBold(true);
    title.setFontSize(16);
    header.setFontBold(true);
    header.setPatternBackgroundColor(QColor("#eaf1fc"));
    int row = 1;
    const auto put = [&](int y, int x, const QString& text, const QXlsx::Format& format = QXlsx::Format { })
    {
        // The string overload writes a string cell rather than evaluating operator-controlled input.
        return doc.currentWorksheet()->writeString(y, x, text, format);
    };
    if (!put(row++, 1, r.title, title))
        return QStringLiteral("报告标题写入失败。");
    for (const auto& line : r.metadata)
        if (!put(row++, 1, line))
            return QStringLiteral("报告信息写入失败。");
    ++row;
    for (int c = 0; c < r.headers.size(); ++c)
        if (!put(row, c + 1, r.headers[c], header))
            return QStringLiteral("表头写入失败。");
    for (const auto& cells : r.rows)
    {
        ++row;
        for (int c = 0; c < r.headers.size(); ++c)
            if (!put(row, c + 1, cells.value(c)))
                return QStringLiteral("报告数据写入失败。");
    }
    doc.setColumnWidth(1, r.headers.size(), 25);
    const auto temp = staging.filePath("report.xlsx");
    if (!doc.saveAs(temp) || !QFile::copy(temp, target.absoluteFilePath()))
        return QStringLiteral("报告保存失败。");
    return { };
}
