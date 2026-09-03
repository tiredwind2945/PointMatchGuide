#include "projectdata/pointtypes.h"
#include "reportpdfwriter.h"
#include "pointmatch/common/core/projectmode.h"

#include <QPdfWriter>
#include <QPainter>
#include <QFont>
#include <QFontMetrics>
#include <QPageSize>

namespace {

const int kMargin  = 40;   // 左右页边距
const int kTop     = 52;   // 顶部起始
const int kBottom  = 790;  // 底部边界（A4@100dpi 高约 842）

/// 列宽：按比例分配可用宽度（最后一列补齐取整误差）
QVector<int> calcWidths(const QVector<qreal> &fracs, int usable)
{
    QVector<int> w;
    qreal sum = 0;
    for (qreal f : fracs) sum += f;
    int acc = 0;
    for (int i = 0; i < fracs.size(); ++i) {
        const int cw = (i == fracs.size() - 1)
            ? usable - acc : qRound(usable * fracs[i] / sum);
        w.append(cw);
        acc += cw;
    }
    return w;
}

QString masterStationStatusText(const QString &status)
{
    if (status == QLatin1String("UPDATED")) return QStringLiteral("P6更新成功");
    if (status == QLatin1String("SEND_FAILED")) return QStringLiteral("发送失败");
    if (status == QLatin1String("UNMAPPED")) return QStringLiteral("未映射");
    if (status == QLatin1String("AMBIGUOUS")) return QStringLiteral("映射歧义");
    if (status == QLatin1String("INVALID_VALUE")) return QStringLiteral("数据无效");
    if (status == QLatin1String("PAUSED")) return QStringLiteral("暂停期间收到");
    return status;
}

QString sequenceRunStateText(const QString &state)
{
    if (state == QLatin1String("COMPLETED")) return QStringLiteral("完成");
    if (state == QLatin1String("COMPLETED_WITH_ERRORS")) return QStringLiteral("完成（含失败）");
    if (state == QLatin1String("MANUALLY_ENDED_INCOMPLETE")) return QStringLiteral("手动结束（未完成）");
    if (state == QLatin1String("STOPPED")) return QStringLiteral("已停止");
    if (state == QLatin1String("INTERRUPTED")) return QStringLiteral("异常中断");
    if (state == QLatin1String("PERSISTENCE_FAILED")) return QStringLiteral("记录保存失败");
    if (state == QLatin1String("START_FAILED")) return QStringLiteral("启动失败");
    if (state == QLatin1String("RUNNING")) return QStringLiteral("运行中");
    return state.isEmpty() ? QStringLiteral("未知") : state;
}

QString sequencePointStatusText(const QString &status)
{
    return SequenceForwardingPolicy::resultStatusText(status);
}

QString sequencePointTypeText(int pointType)
{
    return pointType == PointType::YX ? QStringLiteral("遥信")
        : pointType == PointType::YC ? QStringLiteral("遥测")
        : pointType == PointType::Unknown ? QStringLiteral("遥信+遥测")
                                         : QStringLiteral("未知");
}

} // namespace

bool ReportPdfWriter::write(const ReportData &data, const QString &filePath,
                            QString *errorOut)
{
    QPdfWriter pdf(filePath);
    pdf.setPageSize(QPageSize(QPageSize::A4));
    pdf.setResolution(100);
    pdf.setTitle(data.title.isEmpty() ? QStringLiteral("变电站自动对点验收报告")
                                      : data.title);
    pdf.setCreator("PointMatchGuide");

    QPainter painter;
    if (!painter.begin(&pdf)) {
        if (errorOut) *errorOut = "无法创建 PDF 文件";
        return false;
    }

    const QFont titleFont("Microsoft YaHei", 16, QFont::Bold);
    const QFont sectionFont("Microsoft YaHei", 11, QFont::Bold);
    const QFont baseFont("Microsoft YaHei", 9);
    const QFont tableFont("Microsoft YaHei", 8);
    const QFont smallFont("Microsoft YaHei", 7);
    const int usable = pdf.width() - 2 * kMargin;

    int y = kTop;

    // 分页：结束当前页并开启新页
    auto newPage = [&]() {
        // QPagedPaintDevice 必须在活动的 Painter 上直接翻页，不能结束后重开。
        pdf.newPage();
        y = kTop;
    };
    // 预留空间不足时自动分页
    auto ensureSpace = [&](int need) {
        if (y + need > kBottom) newPage();
    };
    // 段标题
    auto sectionTitle = [&](const QString &s) {
        ensureSpace(32);
        painter.setFont(sectionFont);
        painter.drawText(kMargin, y + 14, s);
        y += 24;
        painter.setPen(QPen(Qt::darkGray, 1));
        painter.drawLine(kMargin, y, kMargin + usable, y);
        y += 8;
    };
    // 键值行（工程信息）
    auto kvRow = [&](const QString &k, const QString &v, int x, int w) {
        painter.setFont(baseFont);
        painter.drawText(x + 2, y + 13, k + "：");
        const int vw = w - 6 - painter.fontMetrics().horizontalAdvance(k + "：");
        painter.drawText(x + 4 + painter.fontMetrics().horizontalAdvance(k + "："),
                         y + 13, painter.fontMetrics().elidedText(v, Qt::ElideRight, vw));
    };
    // 表头/表行（cells 与 widths 等长）
    auto tableRow = [&](const QStringList &cells, const QVector<int> &widths,
                        const QFont &f, bool header) {
        ensureSpace(20);
        const int h = 18;
        painter.setFont(f);
        const QFontMetrics fm(f);
        int x = kMargin;
        for (int i = 0; i < cells.size(); ++i) {
            if (header)
                painter.fillRect(x, y, widths[i], h, QColor(240, 242, 245));
            painter.drawRect(x, y, widths[i], h);
            const QString t = fm.elidedText(cells[i], Qt::ElideRight, widths[i] - 6);
            painter.drawText(x + 3, y + (h - fm.height()) / 2 + fm.ascent(), t);
            x += widths[i];
        }
        y += h;
    };

    // ================= 标题 =================
    painter.setFont(titleFont);
    const QString title = data.title.isEmpty()
        ? QStringLiteral("变电站自动对点验收报告") : data.title;
    painter.drawText((pdf.width() - painter.fontMetrics().horizontalAdvance(title)) / 2,
                     y + 18, title);
    y += 26;
    painter.setFont(baseFont);
    painter.drawText(kMargin, y + 12,
        "生成时间：" + data.generatedTime +
        (data.elapsed.isEmpty() ? "" : "    对点耗时：" + data.elapsed));
    y += 26;

    // ================= 工程信息 =================
    sectionTitle("一、工程信息");
    const QStringList keys = {"工程名称", "变电站", "电压等级", "厂家",
                              "创建时间", "报告生成时间"};
    const QStringList vals = {data.projectName, data.station, data.voltage,
                              data.manufacturer, data.createTime, data.generatedTime};
    for (int i = 0; i < keys.size(); i += 2) {
        const int half = usable / 2;
        kvRow(keys[i], vals.value(i), kMargin, half - 8);
        if (i + 1 < keys.size())
            kvRow(keys[i + 1], vals.value(i + 1), kMargin + half, half - 8);
        y += 19;
    }
    if (data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        kvRow(QStringLiteral("运行开始"), data.runStartTime, kMargin, usable / 2 - 8);
        kvRow(QStringLiteral("运行结束"), data.runFinishTime,
              kMargin + usable / 2, usable / 2 - 8);
        y += 19;
        kvRow(QStringLiteral("运行状态"), data.runState, kMargin, usable - 8);
        y += 19;
    }
    y += 6;

    // ================= 对点统计 =================
    sectionTitle("二、对点统计");
    const bool station = data.mode == QLatin1String(ProjectMode::kStationRemoteCheck);
    const bool masterStation = data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch);
    const bool masterSim = data.mode == QLatin1String(ProjectMode::kMasterStationSimulation);
    const QString totalLabel = masterStation ? QStringLiteral("处理点数")
                                      : (masterSim ? QStringLiteral("已验点数")
                                                   : QStringLiteral("总点数"));
    const QString passLabel = masterStation ? QStringLiteral("P6更新成功")
                                     : (masterSim ? QStringLiteral("确认通过")
                                                  : QStringLiteral("一致"));
    const QString failLabel = masterStation ? QStringLiteral("处理失败")
                                     : (masterSim ? QStringLiteral("异常/未通过")
                                                  : QStringLiteral("不一致"));
    const QVector<int> statW = calcWidths(masterStation
        ? QVector<qreal>{0.2, 0.2, 0.2, 0.2, 0.2}
        : station
        ? QVector<qreal>{0.15, 0.14, 0.14, 0.14, 0.15, 0.14, 0.14}
        : QVector<qreal>{0.25, 0.25, 0.25, 0.25}, usable);
    QStringList statHeaders{totalLabel, passLabel, failLabel,
                            masterStation ? QStringLiteral("成功率") : QStringLiteral("通过率")};
    QStringList statValues{QString::number(data.total), QString::number(data.pass),
                           QString::number(data.fail),
                           (masterStation ? data.executed > 0 : data.total > 0)
                               ? QString("%1%").arg(data.rate, 0, 'f', 1) : "—"};
    if (masterStation) {
        statHeaders << QStringLiteral("暂停期间收到");
        statValues << QString::number(data.paused);
    }
    if (station) {
        statHeaders = QStringList{QStringLiteral("可测试"), QStringLiteral("已执行"),
                                  QStringLiteral("一致"), QStringLiteral("不一致"),
                                  QStringLiteral("未执行"), QStringLiteral("已执行通过率"),
                                  QStringLiteral("后台一致")};
        statValues = QStringList{QString::number(data.total), QString::number(data.executed),
                                 QString::number(data.pass), QString::number(data.fail),
                                 QString::number(data.unexecuted),
                                 data.executed > 0
                                     ? QString("%1%").arg(data.rate, 0, 'f', 1) : "—",
                                 QString::number(data.backendPass)};
    }
    tableRow(statHeaders, statW, tableFont, true);
    tableRow(statValues, statW, tableFont, false);
    if (masterStation) {
        y += 4;
        painter.setFont(smallFont);
        painter.drawText(QRect(kMargin, y, usable, 18), Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("说明：P6模型更新成功不代表远动装置已收到，客户端仍需启用RptEna。"));
        y += 20;
    }
    y += 6;

    // ================= 后台验证统计 =================
    if (station) {
        sectionTitle("三、后台验证统计");
        const QVector<int> bkStatW = calcWidths({0.34, 0.33, 0.33}, usable);
        tableRow({"一致", "可疑", "未找到"}, bkStatW, tableFont, true);
        tableRow({QString::number(data.backendPass),
                  QString::number(data.backendSuspect),
                  QString::number(data.backendNotFound)},
                 bkStatW, tableFont, false);
        y += 6;
    }

    // ================= 类型统计 =================
    sectionTitle(station ? "四、类型统计" : "三、类型统计");
    const QVector<int> typeW = calcWidths(station
        ? QVector<qreal>{0.16, 0.17, 0.17, 0.16, 0.17, 0.17}
        : QVector<qreal>{0.2, 0.2, 0.2, 0.2, 0.2}, usable);
    tableRow(masterStation
        ? QStringList{"类型", "处理数", "更新成功", "处理失败", "成功率"}
        : station
        ? QStringList{"类型", "可测试", "已执行", "一致", "不一致", "未执行"}
        : QStringList{"类型", "总点数", "一致", "不一致", "通过率"},
        typeW, tableFont, true);
    for (const auto &s : data.typeStats) {
        tableRow(station
            ? QStringList{s.type, QString::number(s.total), QString::number(s.executed),
                          QString::number(s.pass), QString::number(s.fail),
                          QString::number(s.unexecuted)}
            : QStringList{s.type, QString::number(s.total), QString::number(s.pass),
                          QString::number(s.fail),
                          s.executed > 0 ? QString("%1%").arg(s.rate, 0, 'f', 1) : "—"},
            typeW, tableFont, false);
    }
    y += 6;

    // ================= 后台验证明细 =================
    if (station) {
        sectionTitle("五、后台验证明细");
        const QVector<int> backendW = calcWidths({0.12, 0.18, 0.08, 0.2, 0.16, 0.26}, usable);
        tableRow({"结果", "点名称", "IOA", "后台对象", "后台动作", "后台时间"},
                 backendW, smallFont, true);
        int backendCount = 0;
        for (const auto &r : data.backendResults) {
            tableRow({r.status, r.name,
                      r.ioa > 0 ? QString::number(r.ioa) : "",
                      r.backendObject, r.backendAction,
                      r.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz")},
                     backendW, smallFont, false);
            backendCount++;
        }
        if (backendCount == 0)
            tableRow({"（未导入告警记录或未执行后台验证）", "", "", "", "", ""},
                     backendW, smallFont, false);
        y += 6;
    }

    // ================= 对点明细（含后台验证结果） =================
    sectionTitle(station ? "六、对点明细（含后台验证结果）" : "四、执行明细");
    const QVector<int> detailW = masterStation
        ? calcWidths({0.08, 0.12, 0.06, 0.07, 0.09, 0.09, 0.07, 0.08,
                      0.14, 0.11, 0.09}, usable)
        : station
        ? calcWidths({0.06, 0.11, 0.05, 0.08, 0.05, 0.06, 0.06, 0.12,
                      0.07, 0.09, 0.07, 0.11}, usable)
        : calcWidths({0.1, 0.18, 0.08, 0.16, 0.08, 0.1, 0.1, 0.2}, usable);
    tableRow(masterStation
        ? QStringList{"状态", "点名称", "IOA", "类型", "104接收值", "61850转换值",
                      "104品质", "IED", "Reference", "处理原因", "点位时间"}
        : station
        ? QStringList{"状态", "点名称", "IOA", "Reference", "类型", "发送值", "接收值",
                      "原因", "后台结果", "后台对象", "后台动作", "后台时间"}
        : QStringList{"状态", "点名称", "IOA", "Reference", "类型", "发送值", "接收值", "原因"},
        detailW, smallFont, true);
    for (const auto &r : data.rows) {
        QStringList cells;
        if (masterStation)
            cells = QStringList{masterStationStatusText(r.status), r.name,
                                r.ioa > 0 ? QString::number(r.ioa) : "",
                                r.type, r.recv, r.converted, r.quality, r.ied, r.ref,
                                r.reason, r.testTime};
        else
            cells = QStringList{r.status, r.name, r.ioa > 0 ? QString::number(r.ioa) : "",
                                r.ref, r.type, r.sent, r.recv, r.reason};
        if (station)
            cells << r.backendStatus << r.backendObject << r.backendAction << r.backendTime;
        tableRow(cells, detailW, smallFont, false);
    }
    if (data.rows.isEmpty())
        tableRow(masterStation
            ? QStringList{"（最近一次运行暂无正式点级处理记录）", "", "", "", "", "", "", "", "", "", ""}
            : station
            ? QStringList{"（暂无对点数据）", "", "", "", "", "", "", "", "", "", "", ""}
            : QStringList{"（暂无预验收记录）",
                          "", "", "", "", "", "", ""}, detailW, smallFont, false);

    painter.end();
    return true;
}

bool ReportPdfWriter::writeSequenceForwarding(
    const QString &projectName, const SequenceForwardingRunRecord &savedRun,
    const QVector<SequenceForwardingResultRecord> &results,
    const QVector<SequenceForwardingAttemptRecord> &attempts,
    const QString &filePath, QString *errorOut)
{
    const auto run = SequenceForwardingPolicy::summarizeResults(savedRun, results);
    if (!run.isValid()) {
        if (errorOut)
            *errorOut = QStringLiteral("缺少有效的顺序转发运行记录");
        return false;
    }

    QPdfWriter pdf(filePath);
    pdf.setPageSize(QPageSize(QPageSize::A4));
    pdf.setResolution(100);
    pdf.setTitle(QStringLiteral("顺序转发执行记录"));
    pdf.setCreator(QStringLiteral("PointMatchGuide"));

    QPainter painter;
    if (!painter.begin(&pdf)) {
        if (errorOut)
            *errorOut = QStringLiteral("无法创建 PDF 文件");
        return false;
    }

    const QFont titleFont(QStringLiteral("Microsoft YaHei"), 16, QFont::Bold);
    const QFont sectionFont(QStringLiteral("Microsoft YaHei"), 11, QFont::Bold);
    const QFont baseFont(QStringLiteral("Microsoft YaHei"), 9);
    const QFont tableFont(QStringLiteral("Microsoft YaHei"), 7);
    const int usable = pdf.width() - 2 * kMargin;
    int y = kTop;

    auto newPage = [&]() {
        pdf.newPage();
        y = kTop;
    };
    auto ensureSpace = [&](int height) {
        if (y + height > kBottom)
            newPage();
    };
    auto sectionTitle = [&](const QString &title) {
        ensureSpace(32);
        painter.setFont(sectionFont);
        painter.drawText(kMargin, y + 14, title);
        y += 24;
        painter.setPen(QPen(Qt::darkGray, 1));
        painter.drawLine(kMargin, y, kMargin + usable, y);
        y += 8;
    };
    auto keyValue = [&](const QString &key, const QString &value, int x, int width) {
        painter.setFont(baseFont);
        const QString keyText = key + QStringLiteral("：");
        painter.drawText(x + 2, y + 13, keyText);
        const int keyWidth = painter.fontMetrics().horizontalAdvance(keyText);
        painter.drawText(x + keyWidth + 4, y + 13,
                         painter.fontMetrics().elidedText(value, Qt::ElideRight,
                                                          width - keyWidth - 8));
    };
    auto tableRow = [&](const QStringList &cells, const QVector<int> &widths, bool header) {
        const int height = 18;
        painter.setFont(tableFont);
        const QFontMetrics metrics(tableFont);
        int x = kMargin;
        for (int index = 0; index < cells.size(); ++index) {
            if (header)
                painter.fillRect(x, y, widths.at(index), height, QColor(240, 242, 245));
            painter.drawRect(x, y, widths.at(index), height);
            const QString text = metrics.elidedText(cells.at(index), Qt::ElideRight,
                                                    widths.at(index) - 6);
            painter.drawText(x + 3, y + (height - metrics.height()) / 2 + metrics.ascent(),
                             text);
            x += widths.at(index);
        }
        y += height;
    };
    auto writeTableHeader = [&](const QStringList &headers, const QVector<int> &widths) {
        ensureSpace(18);
        tableRow(headers, widths, true);
    };

    painter.setFont(titleFont);
    const QString title = QStringLiteral("顺序转发执行记录");
    painter.drawText((pdf.width() - painter.fontMetrics().horizontalAdvance(title)) / 2,
                     y + 18, title);
    y += 28;
    painter.setFont(baseFont);
    painter.drawText(kMargin, y + 12,
                     QStringLiteral("生成时间：")
                         + QDateTime::currentDateTime().toString(
                             QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    y += 24;

    sectionTitle(QStringLiteral("一、运行摘要"));
    const int half = usable / 2;
    const QString pointType = sequencePointTypeText(run.pointType);
    const QString interval = run.transferMode == SequenceForwardingTransferMode::Manual
        ? QStringLiteral("不适用") : QString::number(run.config.sendIntervalMs);
    const QString yxRule = run.transferMode == SequenceForwardingTransferMode::Manual
        ? QStringLiteral("双击时读取实时值并发送反值") : QStringLiteral("每点依次发送分、合");
    const QString ycRule = run.transferMode == SequenceForwardingTransferMode::Manual
        ? QStringLiteral("双击发送下次值，成功后按偏移量递增")
        : QStringLiteral("RCD 点号 + %1").arg(run.config.ycValueOffset, 0, 'f', 3);
    QVector<QPair<QString, QString>> summary{
        {QStringLiteral("工程名称"), projectName},
        {QStringLiteral("转发类型"), pointType},
        {QStringLiteral("转发方式"), sequenceForwardingTransferModeName(run.transferMode)},
        {QStringLiteral("运行状态"), sequenceRunStateText(run.state)},
        {QStringLiteral("开始时间"), run.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
        {QStringLiteral("结束时间"), run.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
        {QStringLiteral("相邻点间隔(ms)"), interval},
        {QStringLiteral("每阶段重试"), run.transferMode == SequenceForwardingTransferMode::Manual
            ? QStringLiteral("不适用") : QString::number(run.config.retryCount)},
        {QStringLiteral("遥信规则"), yxRule},
        {QStringLiteral("遥测规则"), ycRule},
        {QStringLiteral("任务点数"), QString::number(run.totalCount)},
        {QStringLiteral("已处理/成功/异常"), QStringLiteral("%1 / %2 / %3")
            .arg(run.processedCount).arg(run.succeededCount).arg(run.failedCount)}};
    if (run.pointType == PointType::Unknown) {
        // 综合手动批次按类型补充覆盖统计，便于现场直接识别漏测的整类点。
        for (int type : {PointType::YX, PointType::YC}) {
            QVector<SequenceForwardingResultRecord> typeResults;
            for (const auto &result : results) {
                if (result.pointType == type)
                    typeResults.append(result);
            }
            if (typeResults.isEmpty())
                continue;
            SequenceForwardingRunRecord typeRun;
            typeRun.totalCount = typeResults.size();
            typeRun = SequenceForwardingPolicy::summarizeResults(typeRun, typeResults);
            summary.append({pointTypeName(type) + QStringLiteral("（总/已处理/成功/异常/未执行）"),
                QStringLiteral("%1 / %2 / %3 / %4 / %5")
                    .arg(typeRun.totalCount).arg(typeRun.processedCount)
                    .arg(typeRun.succeededCount).arg(typeRun.failedCount)
                    .arg(typeRun.totalCount - typeRun.processedCount)});
        }
    }
    for (int index = 0; index < summary.size(); index += 2) {
        ensureSpace(20);
        keyValue(summary.at(index).first, summary.at(index).second, kMargin, half - 8);
        if (index + 1 < summary.size()) {
            keyValue(summary.at(index + 1).first, summary.at(index + 1).second,
                     kMargin + half, half - 8);
        }
        y += 19;
    }
    ensureSpace(30);
    painter.setFont(tableFont);
    painter.drawText(QRect(kMargin, y, usable, 28), Qt::AlignLeft | Qt::TextWordWrap,
                     QStringLiteral("说明：逐点“完成”仅表示本工具完成 IEC 61850 Server 本地模型更新。"
                                    "Report 提交按 Client Association/RCB 会话观测，"
                                    "不代表远动机、监控后台或调度主站已处理。"));
    y += 32;

    sectionTitle(QStringLiteral("二、逐点本地模型更新记录"));
    const QStringList resultHeaders{QStringLiteral("队列"), QStringLiteral("RCD顺序"),
                                    QStringLiteral("点号"), QStringLiteral("点名"),
                                    QStringLiteral("IED"), QStringLiteral("61850 Reference"),
                                    QStringLiteral("发送值"), QStringLiteral("结果"),
                                    QStringLiteral("原因"), QStringLiteral("完成时间")};
    const QVector<int> resultWidths = calcWidths(
        {0.05, 0.07, 0.06, 0.12, 0.09, 0.17, 0.08, 0.07, 0.16, 0.13}, usable);
    writeTableHeader(resultHeaders, resultWidths);
    for (const auto &result : results) {
        if (y + 18 > kBottom) {
            newPage();
            painter.setFont(sectionFont);
            painter.drawText(kMargin, y + 14, QStringLiteral("二、逐点本地模型更新记录（续）"));
            y += 22;
            writeTableHeader(resultHeaders, resultWidths);
        }
        tableRow({QString::number(result.queueIndex), QString::number(result.orderIndex),
                  QString::number(result.pointNo), result.pointName, result.iedName,
                  result.scdReference, result.sentValue, sequencePointStatusText(result.status),
                  result.reason,
                  result.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
                 resultWidths, false);
    }
    if (results.isEmpty())
        tableRow({QStringLiteral("（本轮暂无逐点记录）"), "", "", "", "", "", "", "", "", ""},
                 resultWidths, false);

    y += 8;
    sectionTitle(QStringLiteral("三、本地写入尝试记录"));
    const QStringList attemptHeaders{QStringLiteral("队列"), QStringLiteral("尝试"),
                                     QStringLiteral("动作"), QStringLiteral("写入值"),
                                     QStringLiteral("结果"), QStringLiteral("原因"),
                                     QStringLiteral("开始时间"), QStringLiteral("结束时间")};
    const QVector<int> attemptWidths = calcWidths(
        {0.07, 0.07, 0.12, 0.11, 0.08, 0.24, 0.16, 0.15}, usable);
    writeTableHeader(attemptHeaders, attemptWidths);
    for (const auto &attempt : attempts) {
        if (y + 18 > kBottom) {
            newPage();
            painter.setFont(sectionFont);
            painter.drawText(kMargin, y + 14, QStringLiteral("三、本地写入尝试记录（续）"));
            y += 22;
            writeTableHeader(attemptHeaders, attemptWidths);
        }
        tableRow({QString::number(attempt.queueIndex), QString::number(attempt.attemptNo),
                  attempt.action, attempt.value,
                  attempt.success ? QStringLiteral("成功") : QStringLiteral("异常"),
                  attempt.reason,
                  attempt.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                  attempt.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
                 attemptWidths, false);
    }
    if (attempts.isEmpty())
        tableRow({QStringLiteral("（本轮无写入尝试记录）"), "", "", "", "", "", "", ""},
                 attemptWidths, false);

    painter.end();
    return true;
}
