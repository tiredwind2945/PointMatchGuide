#include "xlsxparser.h"
#include "xlsxdocument.h"

#include <QFile>
#include <QRegularExpression>
#include <QTableWidget>
#include <QDebug>

using namespace QXlsx;

XlsxParser::XlsxParser() {}
XlsxParser::~XlsxParser() {}

bool XlsxParser::isValidFile(const QString &filePath, const QString &sheetName)
{
    if (!QFile::exists(filePath))
        return false;

    Document xlsx(filePath);
    if (!xlsx.selectSheet(sheetName))
        return false;

    // 检查至少有一行数据
    QVariant v = xlsx.read(2, 1);
    return !v.isNull();
}

QList<XlsxPoint> XlsxParser::parseSheet(const QString &filePath, const QString &sheetName,
                                         int headerRow)
{
    QList<XlsxPoint> list;

    if (!QFile::exists(filePath))
        return list;

    Document xlsx(filePath);
    if (!xlsx.selectSheet(sheetName))
        return list;

    int row = headerRow + 1;    // 表头之后的第一行
    int consecutiveEmpty = 0;
    const int maxEmpty = 20;    // 连续空行超过此数才停止（容忍中间空行）

    while (consecutiveEmpty < maxEmpty)
    {
        QVariant idVar   = xlsx.read(row, 1);
        QVariant col2Var = xlsx.read(row, 2);
        QVariant col3Var = xlsx.read(row, 3);

        // 连续空行计数
        if (idVar.isNull() && col2Var.isNull() && col3Var.isNull()) {
            consecutiveEmpty++;
            row++;
            continue;
        }
        consecutiveEmpty = 0;   // 非空，重置计数

        QString idStr   = idVar.toString().trimmed();
        QString nameStr = col2Var.toString().trimmed();
        QString descStr = col3Var.toString().trimmed();

        // 空 ID 但其他列有内容，可能不是目标行
        if (idStr.isEmpty() && nameStr.isEmpty() && descStr.isEmpty()) {
            row++;
            continue;
        }

        int id = 0;

        if (idStr.startsWith("=")) {
            if (idStr.contains("ROW", Qt::CaseInsensitive)) {
                QRegularExpression reg(R"(ROW\(\)\s*-\s*(\d+))",
                                       QRegularExpression::CaseInsensitiveOption);
                auto match = reg.match(idStr);
                if (match.hasMatch()) {
                    int offset = match.captured(1).toInt();
                    id = row - offset;
                } else {
                    row++;
                    continue;
                }
            } else {
                // 不支持的公式，跳过
                row++;
                continue;
            }
        } else {
            bool ok = false;
            id = idStr.toInt(&ok);
            if (!ok) {
                row++;
                continue;
            }
        }

        XlsxPoint p;
        p.id   = id;
        p.name = nameStr;
        p.desc = descStr;
        list.append(p);

        row++;
    }

    return list;
}

void XlsxParser::exportDataTable(const QString &filePath, QTableWidget *table)
{
    Document xlsx;
    QString sheetName = "校验结果";
    xlsx.addSheet(sheetName);
    xlsx.selectSheet(sheetName);

    // 导出表头
    for (int col = 0; col < table->columnCount(); ++col) {
        QString header = table->horizontalHeaderItem(col)->text();
        xlsx.write(1, col + 1, header);
    }

    // 导出表格内容
    for (int row = 0; row < table->rowCount(); ++row) {
        for (int col = 0; col < table->columnCount(); ++col) {
            QTableWidgetItem *item = table->item(row, col);
            if (item) {
                xlsx.write(row + 2, col + 1, item->text());
            }
        }
    }

    xlsx.saveAs(filePath);
}

QList<XlsxPoint> XlsxParser::getYXPoints(const QString &filePath)
{
    return parseSheet(filePath, "遥信");
}

QList<XlsxPoint> XlsxParser::getYCPoints(const QString &filePath)
{
    return parseSheet(filePath, "遥测");
}
