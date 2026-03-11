#include "xlsxparser.h"
#include "xlsxdocument.h"
#include <QFile>
#include <QRegularExpression>
#include <QTableWidget>

using namespace QXlsx;

XlsxParser::XlsxParser()
{

}

XlsxParser::~XlsxParser()
{
}

QList<XlsxPoint> XlsxParser::parseSheet(const QString &filePath, const QString &sheetName){
    QList<XlsxPoint> list;

    if (!QFile::exists(filePath))
        return list;

    Document xlsx(filePath);

    if (!xlsx.selectSheet(sheetName))
        return list;

    int row = 2;

    while (true)
    {
        QVariant idVar   = xlsx.read(row, 1);
        QVariant col2Var = xlsx.read(row, 2);
        QVariant col3Var = xlsx.read(row, 3);

        if (idVar.isNull())
            break;

        QString idStr   = idVar.toString().trimmed();
        QString nameStr = col2Var.toString().trimmed();
        QString descStr = col3Var.toString().trimmed();

        if (idStr.isEmpty())
        {
            row++;
            continue;
        }

        int id = 0;

        // ========= 解析公式 =========
        if (idStr.startsWith("="))
        {
            if (idStr.contains("ROW", Qt::CaseInsensitive))
            {
                QRegularExpression reg(R"(ROW\(\)\s*-\s*(\d+))",
                                       QRegularExpression::CaseInsensitiveOption);

                auto match = reg.match(idStr);

                if (match.hasMatch())
                {
                    int offset = match.captured(1).toInt();
                    id = row - offset;
                }
                else
                {
                    row++;
                    continue;
                }
            }
            else
            {
                row++;
                continue;
            }
        }
        else
        {
            bool ok = false;
            id = idStr.toInt(&ok);

            if (!ok)
            {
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

void XlsxParser::exportDataTable(const QString &filePath, QTableWidget *table){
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

QList<XlsxPoint> XlsxParser::getYXPoints(const QString &filePath){
    return parseSheet(filePath, "遥信");
}

QList<XlsxPoint> XlsxParser::getYCPoints(const QString &filePath){
    return parseSheet(filePath, "遥测");
}