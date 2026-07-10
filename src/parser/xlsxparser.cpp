#include "xlsxparser.h"
#include "xlsxdocument.h"

#include <QFile>
#include <QRegularExpression>
#include <QTableWidget>
#include <QDebug>

using namespace QXlsx;

XlsxParser::XlsxParser() {}
XlsxParser::~XlsxParser() {}

// ============================================================================
// 原有的固定模板解析（向后兼容）
// ============================================================================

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

    int row = headerRow + 1;
    int consecutiveEmpty = 0;
    const int maxEmpty = 20;

    while (consecutiveEmpty < maxEmpty)
    {
        QVariant idVar   = xlsx.read(row, 1);
        QVariant col2Var = xlsx.read(row, 2);
        QVariant col3Var = xlsx.read(row, 3);

        if (idVar.isNull() && col2Var.isNull() && col3Var.isNull()) {
            consecutiveEmpty++;
            row++;
            continue;
        }
        consecutiveEmpty = 0;

        QString idStr   = idVar.toString().trimmed();
        QString nameStr = col2Var.toString().trimmed();
        QString descStr = col3Var.toString().trimmed();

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

    for (int col = 0; col < table->columnCount(); ++col) {
        QString header = table->horizontalHeaderItem(col)->text();
        xlsx.write(1, col + 1, header);
    }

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

// ============================================================================
// 原接口：内部改为调用灵活解析，保持返回类型不变
// ============================================================================

QList<XlsxPoint> XlsxParser::getYXPoints(const QString &filePath)
{
    auto exList = parseFlexible(filePath, true);
    QList<XlsxPoint> result;
    result.reserve(exList.size());
    for (const auto &ex : exList) {
        XlsxPoint p;
        p.id   = ex.id;
        p.name = ex.bayName;
        p.desc = ex.signalName;
        result.append(p);
    }
    // 降级：若灵活解析未找到数据，尝试原固定模板
    if (result.isEmpty()) {
        // 尝试多种 Sheet 名
        QStringList candidates = {"遥信表", "遥信"};
        for (const auto &s : candidates) {
            result = parseSheet(filePath, s);
            if (!result.isEmpty()) break;
        }
    }
    return result;
}

QList<XlsxPoint> XlsxParser::getYCPoints(const QString &filePath)
{
    auto exList = parseFlexible(filePath, false);
    QList<XlsxPoint> result;
    result.reserve(exList.size());
    for (const auto &ex : exList) {
        XlsxPoint p;
        p.id   = ex.id;
        p.name = ex.bayName;
        p.desc = ex.signalName;
        result.append(p);
    }
    if (result.isEmpty()) {
        QStringList candidates = {"遥测表", "遥测"};
        for (const auto &s : candidates) {
            result = parseSheet(filePath, s);
            if (!result.isEmpty()) break;
        }
    }
    return result;
}

// ============================================================================
// 灵活解析实现
// ============================================================================

QString XlsxParser::findSheetByKeyword(const QStringList &sheetNames,
                                        const QStringList &keywords)
{
    for (const auto &kw : keywords) {
        for (const auto &name : sheetNames) {
            if (name.contains(kw, Qt::CaseInsensitive))
                return name;
        }
    }
    return {};
}

XlsxParser::ColumnMap XlsxParser::detectLayout(const QString &filePath,
                                                 const QString &sheetName)
{
    ColumnMap cfg;
    if (!QFile::exists(filePath))
        return cfg;

    Document xlsx(filePath);
    if (!xlsx.selectSheet(sheetName))
        return cfg;

    const int maxScanRows = 5;
    const int maxCols = 10;

    // 关键词规则
    struct KeywordRule {
        int ColumnMap::*field;
        QStringList keywords;
    };

    const KeywordRule rules[] = {
        { &ColumnMap::colId,      QStringList() << "序号" << "点号" << "遥信点号" << "遥测点号" << "遥控点号" },
        { &ColumnMap::colBay,     QStringList() << "回路名称" << "间隔名称" },
        { &ColumnMap::colSignal,  QStringList() << "遥信量名称" << "遥测量名称" << "遥控量名称"
                                                << "信号描述" << "信号名称" << "遥信量" << "遥测量" },
        { &ColumnMap::colDevice,  QStringList() << "采样装置名称" << "采样装置" },
        { &ColumnMap::colCategory,QStringList() << "信号分类" << "分类" },
    };

    for (int row = 1; row <= maxScanRows; ++row) {
        // 读该行所有文本
        QStringList rowTexts;
        bool foundAny = false;
        for (int c = 1; c <= maxCols; ++c) {
            QString text = xlsx.read(row, c).toString().trimmed();
            rowTexts.append(text);
            if (!text.isEmpty()) foundAny = true;
        }
        if (!foundAny) continue;

        // 检查是否包含表头关键词
        bool isHeader = false;
        for (const auto &rule : rules) {
            for (const auto &kw : rule.keywords) {
                for (int c = 0; c < rowTexts.size(); ++c) {
                    if (rowTexts[c].contains(kw, Qt::CaseInsensitive)) {
                        isHeader = true;
                        break;
                    }
                }
                if (isHeader) break;
            }
            if (isHeader) break;
        }
        if (!isHeader) continue;

        cfg.headerRow = row;
        for (const auto &rule : rules) {
            for (int c = 0; c < rowTexts.size(); ++c) {
                for (const auto &kw : rule.keywords) {
                    if (rowTexts[c].contains(kw, Qt::CaseInsensitive)) {
                        (cfg.*(rule.field)) = c;
                        break;
                    }
                }
            }
        }
        cfg.dataStartRow = row + 1;
        break;
    }

    return cfg;
}

QList<XlsxPointEx> XlsxParser::parseFlexible(const QString &filePath, bool isYX)
{
    QList<XlsxPointEx> result;

    if (!QFile::exists(filePath))
        return result;

    Document xlsx(filePath);

    // 1. 查找目标 Sheet
    QStringList sheetNames = xlsx.sheetNames();
    QStringList keywords;
    if (isYX)
        keywords = QStringList() << "遥信表" << "遥信";
    else
        keywords = QStringList() << "遥测表" << "遥测";

    QString sheetName = findSheetByKeyword(sheetNames, keywords);
    if (sheetName.isEmpty())
        return result;

    if (!xlsx.selectSheet(sheetName))
        return result;

    // 2. 自动检测表结构
    ColumnMap cfg = detectLayout(filePath, sheetName);
    if (cfg.colId < 0 || cfg.colSignal < 0) {
        qDebug() << "[XlsxParser] 未能检测到有效列映射，sheet:" << sheetName;
        return result;
    }

    // 3. 读取数据行
    int row = cfg.dataStartRow;
    int consecutiveEmpty = 0;
    const int maxEmpty = 20;

    while (consecutiveEmpty < maxEmpty) {
        QString idStr  = xlsx.read(row, cfg.colId + 1).toString().trimmed();
        QString sigStr = xlsx.read(row, cfg.colSignal + 1).toString().trimmed();
        QString bayStr = (cfg.colBay >= 0)
            ? xlsx.read(row, cfg.colBay + 1).toString().trimmed() : QString();
        QString devStr = (cfg.colDevice >= 0)
            ? xlsx.read(row, cfg.colDevice + 1).toString().trimmed() : QString();
        QString catStr = (cfg.colCategory >= 0)
            ? xlsx.read(row, cfg.colCategory + 1).toString().trimmed() : QString();

        if (idStr.isEmpty() && sigStr.isEmpty() && bayStr.isEmpty()) {
            consecutiveEmpty++;
            row++;
            continue;
        }
        consecutiveEmpty = 0;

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

        XlsxPointEx p;
        p.id         = id;
        p.bayName    = bayStr;
        p.signalName = sigStr;
        p.device     = devStr;
        p.category   = catStr;
        result.append(p);

        row++;
    }

    qDebug() << "[XlsxParser] 灵活解析" << sheetName
             << "共" << result.size() << "条数据";
    return result;
}
