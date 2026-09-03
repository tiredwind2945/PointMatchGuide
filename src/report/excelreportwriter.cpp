#include "projectdata/pointtypes.h"
#include "excelreportwriter.h"
#include "xlsxdocument.h"

#include <QDateTime>
#include <QPair>
#include <QStringList>
#include <QTableWidget>
#include <QVariantList>
#include <QVector>

using namespace QXlsx;

namespace {
QString sequenceRunStateText(const QString &state)
{
    if (state == QLatin1String("COMPLETED")) return QStringLiteral("完成");
    if (state == QLatin1String("COMPLETED_WITH_ERRORS")) return QStringLiteral("完成（含失败）");
    if (state == QLatin1String("MANUALLY_ENDED_INCOMPLETE")) return QStringLiteral("手动结束（未完成）");
    if (state == QLatin1String("STOPPED")) return QStringLiteral("已停止");
    if (state == QLatin1String("INTERRUPTED")) return QStringLiteral("异常中断");
    if (state == QLatin1String("PERSISTENCE_FAILED")) return QStringLiteral("记录保存失败");
    if (state == QLatin1String("START_FAILED")) return QStringLiteral("启动失败");
    return state;
}

// 表头与数据共用可见列索引；隐藏行不占用Excel行号。
void writeVisibleValidationTable(Document &xlsx, QTableWidget *table)
{
    QVector<int> columns;
    for (int col = 0; col < table->columnCount(); ++col) {
        if (table->isColumnHidden(col)) continue;
        columns.append(col);
        if (const auto *header = table->horizontalHeaderItem(col))
            xlsx.write(1, columns.size(), header->text());
    }
    int outputRow = 2;
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->isRowHidden(row)) continue;
        for (int col = 0; col < columns.size(); ++col)
            if (const auto *item = table->item(row, columns[col]))
                xlsx.write(outputRow, col + 1, item->text());
        ++outputRow;
    }
}
} // namespace

void ExcelReportWriter::exportDataTable(const QString &filePath, QTableWidget *table)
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

bool ExcelReportWriter::exportCoherenceReport(const QString &filePath, QTableWidget *table,
                                         const QVariantMap &stats)
{
    if (!table) return false;
    Document xlsx;

    // ---- Sheet 1: 校验数据 ----
    {
        QString sheetName = "校验数据";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);
        writeVisibleValidationTable(xlsx, table);
    }

    // ---- Sheet 2: 统计汇总 ----
    {
        QString sheetName = "统计汇总";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);

        // 标题
        xlsx.write(1, 1, "一致性校验统计报告");
        // 合并标题行
        // 一致性校验只统计遥信、遥测两种 RCD 点类型。
        xlsx.write(3, 1, "统计项");
        xlsx.write(3, 2, "遥信");
        xlsx.write(3, 3, "遥测");
        xlsx.write(3, 4, "合计");

        const QStringList keys = {QStringLiteral("yx"), QStringLiteral("yc")};
        auto values = [&](const QString &suffix) {
            QVector<int> result;
            for (const QString &key : keys)
                result.append(stats.value(key + suffix, 0).toInt());
            return result;
        };
        const QVector<int> totals = values(QStringLiteral("Total"));
        const QVector<int> passes = values(QStringLiteral("Pass"));
        const QVector<int> fails = values(QStringLiteral("Fail"));
        const QVector<int> manuals = values(QStringLiteral("Manual"));
        const QVector<int> synthetics = values(QStringLiteral("Synthetic"));
        const QVector<int> gateways = values(QStringLiteral("Gateway"));
        const QVector<int> unchecked = values(QStringLiteral("Unchecked"));
        int allPass = 0;
        int allFail = 0;
        for (int i = 0; i < keys.size(); ++i) {
            allPass += passes.value(i);
            allFail += fails.value(i);
        }

        // 通过率口径与页面一致：通过 / (通过+失败)，特殊点/人工确认/未检不计入分母
        auto pct = [](int pass, int fail) -> QString {
            const int denom = pass + fail;
            return denom > 0
                ? QString("%1%").arg((double)pass / denom * 100.0, 0, 'f', 1)
                : "—";
        };

        auto writeRow = [&](int row, const QString &label, const QVector<int> &values,
                            bool isPct) {
            xlsx.write(row, 1, label);
            int totalValue = 0;
            for (int i = 0; i < keys.size(); ++i) {
                if (isPct)
                    xlsx.write(row, i + 2, pct(passes.value(i), fails.value(i)));
                else {
                    xlsx.write(row, i + 2, values.value(i));
                    totalValue += values.value(i);
                }
            }
            if (isPct)
                xlsx.write(row, 4, pct(allPass, allFail));
            else
                xlsx.write(row, 4, totalValue);
        };
        writeRow(4,  "总点数", totals, false);
        writeRow(5,  "通过数", passes, false);
        writeRow(6,  "失败数", fails, false);
        writeRow(7,  "人工确认", manuals, false);
        writeRow(8,  "合成点", synthetics, false);
        writeRow(9,  "网关监视", gateways, false);
        writeRow(10, "未检", unchecked, false);
        writeRow(11, "通过率", {}, true);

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

    return xlsx.saveAs(filePath);
}

bool ExcelReportWriter::exportValidationReport(const QString &filePath, QTableWidget *table,
                                        const QVariantMap &stats)
{
    if (!table) return false;
    Document xlsx;

    // ---- Sheet 1: 校验数据 ----
    {
        QString sheetName = "校验数据";
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);
        writeVisibleValidationTable(xlsx, table);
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
        QStringList catOrder = {"SCD", "RCD", "Mapping", "CIME", "PointTable"};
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

    return xlsx.saveAs(filePath);
}

bool ExcelReportWriter::exportAcceptanceReport(const QString &filePath, QTableWidget *table,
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

bool ExcelReportWriter::exportSequenceForwardingReport(
    const QString &filePath, const QString &projectName,
    const SequenceForwardingRunRecord &savedRun,
    const QVector<SequenceForwardingResultRecord> &results,
    const QVector<SequenceForwardingAttemptRecord> &attempts)
{
    const auto run = SequenceForwardingPolicy::summarizeResults(savedRun, results);
    if (!run.isValid())
        return false;

    Document xlsx;
    {
        const QString sheetName = QStringLiteral("转发报告");
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);
        xlsx.write(1, 1, QStringLiteral("顺序转发执行记录"));
        const QString typeName = run.pointType == PointType::Unknown
            ? QStringLiteral("遥信+遥测") : pointTypeName(run.pointType);
        QVector<QPair<QString, QString>> details{
            {QStringLiteral("工程名称"), projectName},
            {QStringLiteral("转发类型"), typeName},
            {QStringLiteral("转发方式"), sequenceForwardingTransferModeName(run.transferMode)},
            {QStringLiteral("运行状态"), sequenceRunStateText(run.state)},
            {QStringLiteral("操作人"), run.operatorName},
            {QStringLiteral("开始时间"), run.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
            {QStringLiteral("结束时间"), run.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
            {QStringLiteral("相邻点间隔(ms)"), run.transferMode == SequenceForwardingTransferMode::Manual
                ? QStringLiteral("不适用") : run.pointType == PointType::Unknown
                ? QStringLiteral("各类型独立配置") : QString::number(run.config.sendIntervalMs)},
            {QStringLiteral("遥信执行规则"), run.transferMode == SequenceForwardingTransferMode::Manual
                ? QStringLiteral("双击时读取实时值并发送反值") : QStringLiteral("每点依次发送分、合")},
            {QStringLiteral("遥测发送规则"), run.transferMode == SequenceForwardingTransferMode::Manual
                ? QStringLiteral("双击发送下次值，成功后按偏移量递增") : run.pointType == PointType::Unknown
                ? QStringLiteral("点号 + 各类型独立偏移量")
                : QStringLiteral("点号 + %1").arg(run.config.ycValueOffset, 0, 'f', 3)},
            {QStringLiteral("每阶段重试"), run.transferMode == SequenceForwardingTransferMode::Manual
                ? QStringLiteral("不适用") : run.pointType == PointType::Unknown
                ? QStringLiteral("各类型独立配置") : QString::number(run.config.retryCount)},
            {QStringLiteral("任务点数"), QString::number(run.totalCount)},
            {QStringLiteral("已处理"), QString::number(run.processedCount)},
            {QStringLiteral("成功"), QString::number(run.succeededCount)},
            {QStringLiteral("异常"), QString::number(run.failedCount)},
            {QStringLiteral("未执行"), QString::number(qMax(0, run.totalCount - run.processedCount))}};
        if (run.pointType == PointType::Unknown) {
            // 综合手动批次除总计外再列出两类点，避免一种类型未转发被总数掩盖。
            for (int pointType : {PointType::YX, PointType::YC}) {
                QVector<SequenceForwardingResultRecord> typeResults;
                for (const auto &result : results) {
                    if (result.pointType == pointType)
                        typeResults.append(result);
                }
                if (typeResults.isEmpty())
                    continue;
                SequenceForwardingRunRecord typeRun;
                typeRun.totalCount = typeResults.size();
                typeRun = SequenceForwardingPolicy::summarizeResults(typeRun, typeResults);
                details.append({pointTypeName(pointType) + QStringLiteral("统计（总/已处理/成功/异常/未执行）"),
                    QStringLiteral("%1 / %2 / %3 / %4 / %5")
                        .arg(typeRun.totalCount).arg(typeRun.processedCount)
                        .arg(typeRun.succeededCount).arg(typeRun.failedCount)
                        .arg(typeRun.totalCount - typeRun.processedCount)});
            }
        }
        int row = 3;
        for (const auto &detail : details) {
            xlsx.write(row, 1, detail.first);
            xlsx.write(row, 2, detail.second);
            ++row;
        }
        row += 1;
        xlsx.write(row, 1, QStringLiteral("本地模型写入结果说明"));
        xlsx.write(row, 2, QStringLiteral("“完成”仅表示本工具已完成本地 IEC 61850 模型更新；"
                                         "Report 提交按 Client Association/RCB 会话汇总观测，"
                                         "不代表远动机、监控后台或调度主站已正确接收并通过验收。"));
    }

    {
        const QString sheetName = QStringLiteral("逐点记录");
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);
        const QStringList headers{
            QStringLiteral("队列位置"), QStringLiteral("RCD顺序"), QStringLiteral("RCD点号"),
            QStringLiteral("类型"), QStringLiteral("点名"), QStringLiteral("RCD Reference"),
            QStringLiteral("61850 Reference"), QStringLiteral("IED"), QStringLiteral("结果"),
            QStringLiteral("发送值"), QStringLiteral("原因"), QStringLiteral("完成时间")};
        for (int column = 0; column < headers.size(); ++column)
            xlsx.write(1, column + 1, headers.at(column));
        int row = 2;
        for (const auto &result : results) {
            xlsx.write(row, 1, result.queueIndex);
            xlsx.write(row, 2, result.orderIndex);
            xlsx.write(row, 3, result.pointNo);
            xlsx.write(row, 4, pointTypeName(result.pointType));
            xlsx.write(row, 5, result.pointName);
            xlsx.write(row, 6, result.rcdReference);
            xlsx.write(row, 7, result.scdReference);
            xlsx.write(row, 8, result.iedName);
            xlsx.write(row, 9, SequenceForwardingPolicy::resultStatusText(result.status));
            xlsx.write(row, 10, result.sentValue);
            xlsx.write(row, 11, result.reason);
            xlsx.write(row, 12,
                       result.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
            ++row;
        }
    }
    {
        const QString sheetName = QStringLiteral("写入尝试");
        xlsx.addSheet(sheetName);
        xlsx.selectSheet(sheetName);
        const QStringList headers{QStringLiteral("队列位置"), QStringLiteral("尝试序号"),
                                  QStringLiteral("动作"), QStringLiteral("写入值"),
                                  QStringLiteral("结果"), QStringLiteral("原因"),
                                  QStringLiteral("开始时间"), QStringLiteral("结束时间")};
        for (int column = 0; column < headers.size(); ++column)
            xlsx.write(1, column + 1, headers.at(column));
        int row = 2;
        for (const auto &attempt : attempts) {
            xlsx.write(row, 1, attempt.queueIndex);
            xlsx.write(row, 2, attempt.attemptNo);
            xlsx.write(row, 3, attempt.action);
            xlsx.write(row, 4, attempt.value);
            xlsx.write(row, 5, attempt.success ? QStringLiteral("成功") : QStringLiteral("异常"));
            xlsx.write(row, 6, attempt.reason);
            xlsx.write(row, 7, attempt.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
            xlsx.write(row, 8, attempt.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
            ++row;
        }
    }
    return xlsx.saveAs(filePath);
}
