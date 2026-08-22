#include "xlsxparser.h"
#include "xlsxdocument.h"

#include <QFile>
#include <QRegularExpression>
#include <QTableWidget>
#include <QDateTime>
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

void XlsxParser::exportCoherenceReport(const QString &filePath, QTableWidget *table,
                                         const QVariantMap &stats)
{
    Document xlsx;

    // ---- Sheet 1: 校验数据 ----
    {
        QString sheetName = "校验数据";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);

        // 写表头
        for (int col = 0; col < table->columnCount(); ++col) {
            auto *hdr = table->horizontalHeaderItem(col);
            if (hdr && !table->isColumnHidden(col))
                xlsx.write(1, col + 1, hdr->text());
        }

        // 写数据（跳过隐藏列）
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->isRowHidden(row)) continue;
            int xlCol = 1;
            for (int col = 0; col < table->columnCount(); ++col) {
                if (table->isColumnHidden(col)) continue;
                auto *item = table->item(row, col);
                if (item) xlsx.write(row + 2, xlCol, item->text());
                xlCol++;
            }
        }
    }

    // ---- Sheet 2: 统计汇总 ----
    {
        QString sheetName = "统计汇总";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);

        // 标题
        xlsx.write(1, 1, "一致性校验统计报告");
        // 合并标题行
        // 表头：遥信 / 遥测 / 合计（遥控/遥调不统计通过率）
        xlsx.write(3, 1, "统计项");
        xlsx.write(3, 2, "遥信");
        xlsx.write(3, 3, "遥测");
        xlsx.write(3, 4, "合计");

        // 从统计数据填充（键：yx/yc + Total/Pass/Fail/Manual/Synthetic/Unchecked）
        const int yxTotal     = stats.value("yxTotal", 0).toInt();
        const int ycTotal     = stats.value("ycTotal", 0).toInt();
        const int yxPass      = stats.value("yxPass", 0).toInt();
        const int ycPass      = stats.value("ycPass", 0).toInt();
        const int yxFail      = stats.value("yxFail", 0).toInt();
        const int ycFail      = stats.value("ycFail", 0).toInt();
        const int yxManual    = stats.value("yxManual", 0).toInt();
        const int ycManual    = stats.value("ycManual", 0).toInt();
        const int yxSynthetic = stats.value("yxSynthetic", 0).toInt();
        const int ycSynthetic = stats.value("ycSynthetic", 0).toInt();
        const int yxUnchecked = stats.value("yxUnchecked", 0).toInt();
        const int ycUnchecked = stats.value("ycUnchecked", 0).toInt();

        // 通过率口径与页面一致：通过 / (通过+失败)，合成点/人工确认/未检不计入分母
        auto pct = [](int pass, int fail) -> QString {
            const int denom = pass + fail;
            return denom > 0
                ? QString("%1%").arg((double)pass / denom * 100.0, 0, 'f', 1)
                : "—";
        };

        auto writeRow = [&](int row, const QString &label, int yx, int yc, bool isPct) {
            xlsx.write(row, 1, label);
            if (isPct) {
                xlsx.write(row, 2, pct(yxPass, yxFail));
                xlsx.write(row, 3, pct(ycPass, ycFail));
                xlsx.write(row, 4, pct(yxPass + ycPass, yxFail + ycFail));
            } else {
                xlsx.write(row, 2, yx);
                xlsx.write(row, 3, yc);
                xlsx.write(row, 4, yx + yc);
            }
        };
        writeRow(4,  "总点数", yxTotal, ycTotal, false);
        writeRow(5,  "通过数", yxPass, ycPass, false);
        writeRow(6,  "失败数", yxFail, ycFail, false);
        writeRow(7,  "人工确认", yxManual, ycManual, false);
        writeRow(8,  "合成点", yxSynthetic, ycSynthetic, false);
        writeRow(9,  "未检", yxUnchecked, ycUnchecked, false);
        writeRow(10, "通过率", 0, 0, true);

        // 附加信息
        int infoRow = 13;
        xlsx.write(infoRow,     1, "生成时间");
        xlsx.write(infoRow,     2, QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
        xlsx.write(infoRow + 1, 1, "工程名称");
        xlsx.write(infoRow + 1, 2, stats.value("projectName").toString());
        xlsx.write(infoRow + 2, 1, "SCD文件");
        xlsx.write(infoRow + 2, 2, stats.value("scdFile").toString());
        xlsx.write(infoRow + 3, 1, "RCD文件");
        xlsx.write(infoRow + 3, 2, stats.value("rcdFile").toString());
        xlsx.write(infoRow + 4, 1, "主站点表");
        xlsx.write(infoRow + 4, 2, stats.value("excelFile").toString());
    }

    xlsx.saveAs(filePath);
}

void XlsxParser::exportValidationReport(const QString &filePath, QTableWidget *table,
                                        const QVariantMap &stats)
{
    Document xlsx;

    // ---- Sheet 1: 校验数据 ----
    {
        QString sheetName = "校验数据";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);

        for (int col = 0; col < table->columnCount(); ++col) {
            auto *hdr = table->horizontalHeaderItem(col);
            if (hdr && !table->isColumnHidden(col))
                xlsx.write(1, col + 1, hdr->text());
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->isRowHidden(row)) continue;
            int xlCol = 1;
            for (int col = 0; col < table->columnCount(); ++col) {
                if (table->isColumnHidden(col)) continue;
                auto *item = table->item(row, col);
                if (item) xlsx.write(row + 2, xlCol, item->text());
                xlCol++;
            }
        }
    }

    // ---- Sheet 2: 统计汇总 ----
    {
        QString sheetName = "统计汇总";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);

        xlsx.write(1, 1, "文件校验统计报告");

        // 表头：分类 | 错误 | 警告 | 信息 | 小计
        xlsx.write(3, 1, "分类");
        xlsx.write(3, 2, "错误(Error)");
        xlsx.write(3, 3, "警告(Warning)");
        xlsx.write(3, 4, "信息(Info)");
        xlsx.write(3, 5, "小计");

        // 读取统计数据
        QVariantMap cats = stats.value("cats").toMap();
        int totalErr = stats.value("totalError", 0).toInt();
        int totalWarn = stats.value("totalWarning", 0).toInt();
        int totalInfo = stats.value("totalInfo", 0).toInt();
        int grandTotal = totalErr + totalWarn + totalInfo;

        auto pct = [](int part, int total) -> QString {
            return total > 0
                ? QString("%1%").arg((double)part / total * 100.0, 0, 'f', 1)
                : "—";
        };

        int row = 4;
        QStringList catOrder = {"SCD", "RCD", "CIME", "PointTable"};
        for (const auto &cat : catOrder) {
            QVariantMap cm = cats.value(cat).toMap();
            int e = cm.value("Error", 0).toInt();
            int w = cm.value("Warning", 0).toInt();
            int i = cm.value("Info", 0).toInt();
            int sub = e + w + i;
            xlsx.write(row, 1, cat);
            xlsx.write(row, 2, QString::number(e) + " (" + pct(e, sub) + ")");
            xlsx.write(row, 3, QString::number(w) + " (" + pct(w, sub) + ")");
            xlsx.write(row, 4, QString::number(i) + " (" + pct(i, sub) + ")");
            xlsx.write(row, 5, sub);
            row++;
        }

        // 分隔行
        row++;
        // 汇总行
        xlsx.write(row, 1, "汇总");
        xlsx.write(row, 2, QString::number(totalErr) + " (" + pct(totalErr, grandTotal) + ")");
        xlsx.write(row, 3, QString::number(totalWarn) + " (" + pct(totalWarn, grandTotal) + ")");
        xlsx.write(row, 4, QString::number(totalInfo) + " (" + pct(totalInfo, grandTotal) + ")");
        xlsx.write(row, 5, grandTotal);

        // 附加信息
        int infoRow = row + 2;
        xlsx.write(infoRow,     1, "生成时间");
        xlsx.write(infoRow,     2, QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    }

    xlsx.saveAs(filePath);
}

bool XlsxParser::exportAcceptanceReport(const QString &filePath, QTableWidget *table,
                                        const QVariantMap &stats)
{
    Document xlsx;

    // ---- Sheet 1: 验收报告汇总 ----
    {
        QString sheetName = "验收报告";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);

        xlsx.write(1, 1, stats.value("title", "变电站自动对点验收报告").toString());
        const QStringList keys = {"工程名称", "变电站", "电压等级", "厂家", "创建时间",
                                  "报告生成时间", "对点耗时"};
        const QStringList vals = {
            stats.value("projectName").toString(),
            stats.value("station").toString(),
            stats.value("voltage").toString(),
            stats.value("manufacturer").toString(),
            stats.value("createTime").toString(),
            stats.value("generatedTime").toString(),
            stats.value("elapsed").toString(),
        };
        int r = 3;
        for (int i = 0; i < keys.size(); ++i) {
            xlsx.write(r, 1, keys[i]);
            xlsx.write(r, 2, vals.value(i));
            r++;
        }

        const bool masterStationMode = stats.value("mode").toString()
            == QStringLiteral("master_station_point_match");
        if (masterStationMode) {
            for (const auto &entry : QVector<QPair<QString, QString>>{
                     {QStringLiteral("运行开始"), stats.value("runStartTime").toString()},
                     {QStringLiteral("运行结束"), stats.value("runFinishTime").toString()},
                     {QStringLiteral("运行状态"), stats.value("runState").toString()}}) {
                xlsx.write(r, 1, entry.first);
                xlsx.write(r, 2, entry.second);
                ++r;
            }
        }

        r += 1;
          const QString mode = stats.value("mode").toString();
          const bool masterStation = mode == QStringLiteral("master_station_point_match");
          const bool masterSim = mode == QStringLiteral("master_station_simulation");
          const bool station = !masterStation && !masterSim;
        xlsx.write(r, 1, "统计");
          xlsx.write(r, 2, masterStation ? "处理点数" : (masterSim ? "已验点数" : "可测试点数"));
          xlsx.write(r, 3, masterStation ? "P6更新成功" : (masterSim ? "确认通过" : "一致"));
          xlsx.write(r, 4, masterStation ? "处理失败" : (masterSim ? "异常/未通过" : "不一致"));
          xlsx.write(r, 5, masterStation ? "成功率" : "通过率");
          if (masterStation) xlsx.write(r, 6, "暂停期间收到");
          if (!masterStation && !masterSim) {
              xlsx.write(r, 6, "已执行");
              xlsx.write(r, 7, "未执行");
          }
        r++;
        xlsx.write(r, 1, masterStation ? "厂站侧执行结果"
                                : (masterSim ? "预验收结果" : "对点结果"));
        xlsx.write(r, 2, stats.value("total").toInt());
        xlsx.write(r, 3, stats.value("pass").toInt());
        xlsx.write(r, 4, stats.value("fail").toInt());
          xlsx.write(r, 5, stats.value("rate").toString());
          if (masterStation) xlsx.write(r, 6, stats.value("paused").toInt());
          if (!masterStation && !masterSim) {
              xlsx.write(r, 6, stats.value("executed").toInt());
              xlsx.write(r, 7, stats.value("unexecuted").toInt());
          }
          if (masterStation) {
              ++r;
              xlsx.write(r, 1, "说明");
              xlsx.write(r, 2, "P6模型更新成功不代表远动装置已收到，客户端仍需启用RptEna。");
          }

        if (stats.value("showBackend").toBool()) {
            r += 2;
            xlsx.write(r, 1, "后台验证");
            xlsx.write(r, 2, "一致");
            xlsx.write(r, 3, "可疑");
            xlsx.write(r, 4, "未找到");
            r++;
            xlsx.write(r, 1, "后台记录");
            xlsx.write(r, 2, stats.value("backendPass").toInt());
            xlsx.write(r, 3, stats.value("backendSuspect").toInt());
            xlsx.write(r, 4, stats.value("backendNotFound").toInt());
        }

        r += 2;
        xlsx.write(r, 1, "类型");
          xlsx.write(r, 2, station ? "可测试" : (masterStation ? "处理数" : "总数"));
          xlsx.write(r, 3, station ? "已执行" : (masterStation ? "更新成功" : "通过"));
          xlsx.write(r, 4, station ? "一致" : (masterStation ? "处理失败" : "失败"));
          xlsx.write(r, 5, station ? "不一致" : (masterStation ? "成功率" : "通过率"));
          if (station) {
              xlsx.write(r, 6, "未执行");
              xlsx.write(r, 7, "已执行通过率");
          }
        r++;
        const QVariantList types = stats.value("typeRows").toList();
        for (const auto &v : types) {
            const QVariantMap tm = v.toMap();
            xlsx.write(r, 1, tm.value("type").toString());
            xlsx.write(r, 2, tm.value("total").toInt());
              if (station) {
                  xlsx.write(r, 3, tm.value("executed").toInt());
                  xlsx.write(r, 4, tm.value("pass").toInt());
                  xlsx.write(r, 5, tm.value("fail").toInt());
                  xlsx.write(r, 6, tm.value("unexecuted").toInt());
                  xlsx.write(r, 7, tm.value("rate").toString());
              } else {
                  xlsx.write(r, 3, tm.value("pass").toInt());
                  xlsx.write(r, 4, tm.value("fail").toInt());
                  xlsx.write(r, 5, tm.value("rate").toString());
              }
            r++;
        }
    }

      // ---- Sheet 2: 全部执行明细 ----
      {
          QString sheetName = "执行明细";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);

        if (table) {
            int headerColumn = 1;
            for (int col = 0; col < table->columnCount(); ++col) {
                auto *hdr = table->horizontalHeaderItem(col);
                if (hdr && !table->isColumnHidden(col))
                    xlsx.write(1, headerColumn++, hdr->text());
            }
            int xlRow = 2;
            for (int row = 0; row < table->rowCount(); ++row) {
                if (table->isRowHidden(row)) continue;
                int xlCol = 1;
                for (int col = 0; col < table->columnCount(); ++col) {
                    if (table->isColumnHidden(col)) continue;
                    auto *item = table->item(row, col);
                    if (item) xlsx.write(xlRow, xlCol, item->text());
                    xlCol++;
                }
                xlRow++;
            }
        }
    }

    return xlsx.saveAs(filePath);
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

XlsxParser::ColumnMap XlsxParser::detectLayout(QXlsx::Document &xlsx,
                                               const QString &sheetName)
{
    ColumnMap cfg;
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
        { &ColumnMap::colRatio,   QStringList() << "二次变比" << "变比" },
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
    QStringList keywords;
    if (isYX)
        keywords = QStringList() << "遥信表" << "遥信";
    else
        keywords = QStringList() << "遥测表" << "遥测";
    if (!QFile::exists(filePath))
        return {};
    Document xlsx(filePath);
    return parseSheetFlexible(xlsx, keywords);
}

QList<XlsxPointEx> XlsxParser::parseFlexibleControl(const QString &filePath)
{
    if (!QFile::exists(filePath))
        return {};
    Document xlsx(filePath);
    return parseSheetFlexible(xlsx, QStringList() << "遥控表" << "遥控");
}

bool XlsxParser::parseAll(const QString &filePath,
                          QList<XlsxPointEx> *yxList,
                          QList<XlsxPointEx> *ycList,
                          QList<XlsxPointEx> *ykList,
                          const std::function<void(int, int)> &progress)
{
    if (!QFile::exists(filePath))
        return false;

    // 只打开/解压一次工作簿，依次解析三张表，避免重复开销；
    // 行级回调下发给 parseSheetFlexible（每 N 行回调一次），由调用方刷新界面，
    // 避免大表解析期间界面长时间无响应（进度框忙态动画依赖事件循环持续运行）
    Document xlsx(filePath);
    int stage = 0;
    if (yxList) {
        *yxList = parseSheetFlexible(xlsx, {"遥信表", "遥信"}, progress);
        if (progress) progress(++stage, 3);
    }
    if (ycList) {
        *ycList = parseSheetFlexible(xlsx, {"遥测表", "遥测"}, progress);
        if (progress) progress(++stage, 3);
    }
    if (ykList) {
        *ykList = parseSheetFlexible(xlsx, {"遥控表", "遥控"}, progress);
        if (progress) progress(++stage, 3);
    }
    return true;
}

QList<XlsxPointEx> XlsxParser::parseSheetFlexible(QXlsx::Document &xlsx,
                                                  const QStringList &keywords,
                                                  const std::function<void(int, int)> &progress)
{
    QList<XlsxPointEx> result;

    // 1. 查找目标 Sheet
    QStringList sheetNames = xlsx.sheetNames();
    QString sheetName = findSheetByKeyword(sheetNames, keywords);
    if (sheetName.isEmpty())
        return result;

    if (!xlsx.selectSheet(sheetName))
        return result;

    // 2. 自动检测表结构
    ColumnMap cfg = detectLayout(xlsx, sheetName);
    if (cfg.colId < 0 || cfg.colSignal < 0) {
        qDebug() << "[XlsxParser] 未能检测到有效列映射，sheet:" << sheetName;
        return result;
    }

    // 2.1 读取表头区（数据行之前）的 104 通道起始位置：
    //     信息量表标题行形如 "101通道起始位置0B02\n104通道起始位置6002"，
    //     遥控段各工程起始位置不同（荡田变=0x6002），必须按表头换算 104 地址。
    //     例如序号 N → 起始位置 + N - 1（与遥信 0001/遥测 4001 的换算规律一致）。
    int startIoa = 0;
    {
        static const QRegularExpression s_startRe(
            QStringLiteral(R"(104[^\d]{0,16}起始位置\s*([0-9A-Fa-f]{2,6}))"));
        for (int r = 1; r < cfg.headerRow; ++r) {
            for (int c = 1; c <= 8; ++c) {
                const QString text = xlsx.read(r, c).toString();
                const auto m = s_startRe.match(text);
                if (m.hasMatch()) {
                    bool ok = false;
                    const int v = m.captured(1).toInt(&ok, 16);
                    if (ok && v > 0) {
                        startIoa = v;
                        break;
                    }
                }
            }
            if (startIoa > 0)
                break;
        }
    }

    // 3. 读取数据行
    int row = cfg.dataStartRow;
    int consecutiveEmpty = 0;
    const int maxEmpty = 20;
    int processed = 0;

    while (consecutiveEmpty < maxEmpty) {
        // 每 200 行回调一次进度：QXlsx 逐单元格读取较慢，
        // 由调用方 processEvents 维持界面响应与忙态动画
        if ((++processed % 200) == 0 && progress)
            progress(processed, 0);

        QString idStr  = xlsx.read(row, cfg.colId + 1).toString().trimmed();
        QString sigStr = xlsx.read(row, cfg.colSignal + 1).toString().trimmed();
        QString bayStr = (cfg.colBay >= 0)
            ? xlsx.read(row, cfg.colBay + 1).toString().trimmed() : QString();
        QString devStr = (cfg.colDevice >= 0)
            ? xlsx.read(row, cfg.colDevice + 1).toString().trimmed() : QString();
        QString catStr = (cfg.colCategory >= 0)
            ? xlsx.read(row, cfg.colCategory + 1).toString().trimmed() : QString();
        QString ratioStr = (cfg.colRatio >= 0)
            ? xlsx.read(row, cfg.colRatio + 1).toString().trimmed() : QString();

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
        p.startIoa   = startIoa;
        // 解析 "800/5" → 160.0；空/无效 → 1.0
        p.ratio = 1.0;
        if (ratioStr.contains('/')) {
            const QStringList parts = ratioStr.split('/');
            bool aOk = false, bOk = false;
            const double a = parts.value(0).trimmed().toDouble(&aOk);
            const double b = parts.value(1).trimmed().toDouble(&bOk);
            if (aOk && bOk && b != 0.0)
                p.ratio = a / b;
        } else {
            bool ok = false;
            const double v = ratioStr.toDouble(&ok);
            if (ok && v > 0.0)
                p.ratio = v;
        }
        result.append(p);

        row++;
    }

    qDebug() << "[XlsxParser] 灵活解析" << sheetName
             << "共" << result.size() << "条数据";
    return result;
}
