#include "reportpdfwriter.h"

#include <QDateTime>
#include <QPdfWriter>
#include <QPainter>
#include <QFont>
#include <QFontMetrics>
#include <QPageSize>
#include <QRect>
#include <QStringList>
#include <QVector>
#include <QTextLayout>
#include <QtMath>

// 报告模式字符串与 pointmatch/common/core/projectmode.h 中的模式常量保持一致，
// 由对点模块在填充 ReportData::mode 时写入。report 通用输出层不反向依赖点匹配模块。
namespace ReportModeText {
// kStationRemoteCheck
constexpr const char *kStationRemoteCheck = "station_remote_check";
// kMasterStationSimulation
constexpr const char *kMasterStationSimulation = "master_station_simulation";
// kMasterStationPointMatch
constexpr const char *kMasterStationPointMatch = "master_station_point_match";
}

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
    if (status == QLatin1String("UPDATED")) return QStringLiteral("本地更新成功");
    if (status == QLatin1String("SEND_FAILED")) return QStringLiteral("发送失败");
    if (status == QLatin1String("UNMAPPED")) return QStringLiteral("未映射");
    if (status == QLatin1String("AMBIGUOUS")) return QStringLiteral("映射歧义");
    if (status == QLatin1String("INVALID_VALUE")) return QStringLiteral("数据无效");
    if (status == QLatin1String("PAUSED")) return QStringLiteral("暂停期间收到");
    if (status == QLatin1String("CANCELLED")) return QStringLiteral("取消未转发");
    if (status == QLatin1String("NOT_RECEIVED")) return QStringLiteral("未收到");
    if (status == QLatin1String("PENDING")) return QStringLiteral("待处理");
    return status;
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
    const bool station = data.mode == QLatin1String(ReportModeText::kStationRemoteCheck);
    const bool automatic = data.backendLog.sourceKind == QLatin1String("STATION_AUTO_YX");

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
        if (station) painter.setPen(Qt::black);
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
    QVector<QStringList> stationHeaderLines;
    QVector<int> stationHeaderWidths;
    QFont stationHeaderFont;
    // Station tables retain complete cell text, including rows longer than one page.
    auto wrappedCells = [&](const QStringList &cells, const QVector<int> &widths, const QFont &font) {
        QVector<QStringList> result;
        for (int i = 0; i < cells.size(); ++i) {
            QStringList lines;
            for (const auto &paragraph : cells[i].split('\n')) {
                QTextLayout layout(paragraph, font, painter.device());
                QTextOption option;
                option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
                layout.setTextOption(option);
                layout.beginLayout();
                while (true) {
                    auto line = layout.createLine();
                    if (!line.isValid()) break;
                    line.setLineWidth(widths[i] - 6);
                    lines.append(paragraph.mid(line.textStart(), line.textLength()));
                }
                layout.endLayout();
                if (paragraph.isEmpty()) lines.append(QString());
            }
            result.append(lines);
        }
        return result;
    };
    auto lineCount = [](const QVector<QStringList> &cells) {
        int count = 1;
        for (const auto &cell : cells) count = qMax(count, int(cell.size()));
        return count;
    };
    auto drawWrappedRow = [&](const QVector<QStringList> &cells, const QVector<int> &widths,
                              const QFont &font, bool header, int offset, int count) {
        painter.setFont(font);
        painter.setPen(Qt::black);
        const auto fm = painter.fontMetrics();
        const int lineHeight = fm.height() + 2;
        const int height = count * lineHeight + 6;
        int x = kMargin;
        for (int i = 0; i < cells.size(); ++i) {
            if (header) painter.fillRect(x, y, widths[i], height, QColor(240, 242, 245));
            painter.drawRect(x, y, widths[i], height);
            // Keep short identity cells visible when a long cell continues on another page.
            const int cellOffset = offset > 0 && cells[i].size() <= offset ? 0 : offset;
            for (int j = 0; j < count; ++j)
                painter.drawText(x + 3, y + 3 + j * lineHeight + fm.ascent(), cells[i].value(cellOffset + j));
            x += widths[i];
        }
        y += height;
    };
    // 表头/表行（cells 与 widths 等长）；其它模式保持原紧凑表格。
    auto tableRow = [&](const QStringList &cells, const QVector<int> &widths,
                        const QFont &f, bool header) {
        if (station) {
            const auto lines = wrappedCells(cells, widths, f);
            const int count = lineCount(lines);
            painter.setFont(f);
            const int lineHeight = painter.fontMetrics().height() + 2;
            if (header) {
                stationHeaderLines = lines; stationHeaderWidths = widths; stationHeaderFont = f;
                ensureSpace(count * lineHeight + 6 + lineHeight + 6);
                drawWrappedRow(lines, widths, f, true, 0, count);
                return;
            }
            painter.setFont(stationHeaderFont);
            const int headerHeight = lineCount(stationHeaderLines) * (painter.fontMetrics().height() + 2) + 6;
            const auto tablePage = [&] {
                newPage();
                if (!stationHeaderLines.isEmpty())
                    drawWrappedRow(stationHeaderLines, stationHeaderWidths, stationHeaderFont,
                                   true, 0, lineCount(stationHeaderLines));
            };
            const int height = count * lineHeight + 6;
            if (y + height > kBottom && height <= kBottom - kTop - headerHeight) tablePage();
            int offset = 0;
            while (offset < count) {
                const int available = (kBottom - y - 6) / lineHeight;
                if (available < 1) { tablePage(); continue; }
                const int chunk = qMin(count - offset, available);
                drawWrappedRow(lines, widths, f, false, offset, chunk);
                offset += chunk;
                if (offset < count) tablePage();
            }
            return;
        }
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
    // 完整任务证据不使用紧凑表格的省略显示；逐行分页保留长引用和审计说明。
    auto evidenceParagraph = [&](const QString &text) {
        painter.setFont(smallFont);
        if (station) painter.setPen(Qt::black);
        for (const auto &paragraph : text.split('\n')) {
            QTextLayout layout(paragraph, smallFont);
            QTextOption option;
            option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            layout.setTextOption(option);
            layout.beginLayout();
            QVector<QTextLine> lines;
            while (true) {
                auto line = layout.createLine();
                if (!line.isValid()) break;
                line.setLineWidth(usable);
                lines.append(line);
            }
            layout.endLayout();
            if (lines.isEmpty()) { ensureSpace(12); y += 12; }
            for (const auto &line : lines) {
                const int height = qCeil(line.height()) + 3;
                ensureSpace(height);
                line.draw(&painter, QPointF(kMargin, y));
                y += height;
            }
        }
        y += 4;
    };

    // ================= 标题 =================
    painter.setFont(titleFont);
    const QString title = data.title.isEmpty()
        ? QStringLiteral("变电站自动对点验收报告") : data.title;
    if (data.mode == QLatin1String(ReportModeText::kMasterStationSimulation)) {
        painter.drawText(QRect(kMargin, y, usable, 56), Qt::AlignHCenter | Qt::TextWordWrap, title);
        y += 62;
    } else {
        painter.drawText((pdf.width() - painter.fontMetrics().horizontalAdvance(title)) / 2, y + 18, title);
        y += 26;
    }
    painter.setFont(baseFont);
    painter.drawText(kMargin, y + 12,
        "生成时间：" + data.generatedTime +
        (data.elapsed.isEmpty() ? "" : "    对点耗时：" + data.elapsed));
    y += 26;

    // ================= 工程信息 =================
    sectionTitle("一、工程信息");
    const QStringList keys = {"工程名称", "变电站", "电压等级", "厂家",
                              "创建时间", "报告生成时间", "报告编号", "验收签署人",
                              "签署时间"};
    const QStringList vals = {data.projectName, data.station, data.voltage,
                              data.manufacturer, data.createTime, data.generatedTime,
                              data.reportId, data.signedBy, data.signedAt};
    for (int i = 0; i < keys.size(); i += 2) {
        const int half = usable / 2;
        kvRow(keys[i], vals.value(i), kMargin, half - 8);
        if (i + 1 < keys.size())
            kvRow(keys[i + 1], vals.value(i + 1), kMargin + half, half - 8);
        y += 19;
    }
    for (const auto &note : data.contextNotes) {
        painter.setFont(smallFont);
        const int height = qMax(18, painter.fontMetrics().boundingRect(QRect(0,0,usable,2000), Qt::TextWordWrap, note).height());
        ensureSpace(height + 4);
        painter.drawText(QRect(kMargin,y,usable,height), Qt::TextWordWrap, note);
        y += height + 4;
    }
    if (data.mode == QLatin1String(ReportModeText::kMasterStationPointMatch) || data.mode == QLatin1String(ReportModeText::kMasterStationSimulation)) {
        if (data.mode == QLatin1String(ReportModeText::kMasterStationPointMatch)) {
            kvRow(QStringLiteral("任务编号"), data.taskId, kMargin, usable - 8); y += 19;
            kvRow(QStringLiteral("任务创建人"), data.operatorName, kMargin, usable - 8); y += 19;
        }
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
    const bool masterStation = data.mode == QLatin1String(ReportModeText::kMasterStationPointMatch);
    const bool masterSim = data.mode == QLatin1String(ReportModeText::kMasterStationSimulation);
    const QString totalLabel = masterStation ? QStringLiteral("任务点数")
                                      : (masterSim ? QStringLiteral("已验点数")
                                                   : QStringLiteral("总点数"));
    const QString passLabel = masterStation ? QStringLiteral("本地更新成功")
                                     : (masterSim ? QStringLiteral("确认通过")
                                                  : QStringLiteral("一致"));
    const QString failLabel = masterStation ? QStringLiteral("处理失败")
                                     : (masterSim ? QStringLiteral("异常/未通过")
                                                  : QStringLiteral("不一致"));
    const QVector<int> statW = calcWidths(masterStation
        ? QVector<qreal>{0.14, 0.13, 0.18, 0.13, 0.13, 0.15, 0.14}
        : masterSim
        ? QVector<qreal>{0.16,0.17,0.17,0.16,0.17,0.17}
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
        statHeaders = {"任务点数", "已执行", "本地更新成功", "处理失败", "未执行", "执行覆盖率", "本地成功率"};
        statValues = {QString::number(data.total), QString::number(data.executed), QString::number(data.pass),
                      QString::number(data.fail), QString::number(data.unexecuted),
                      data.total > 0 ? QString("%1%").arg(100.0*data.executed/data.total,0,'f',1) : QStringLiteral("—"),
                      data.executed > 0 ? QString("%1%").arg(data.rate,0,'f',1) : QStringLiteral("—")};
    }
    if (masterSim) {
        statHeaders = {"基准点数","已确认","人工通过","人工失败","未测","人工通过率"};
        statValues = {QString::number(data.total),QString::number(data.executed),QString::number(data.pass),QString::number(data.fail),QString::number(data.unexecuted),data.executed?QString("%1%").arg(data.rate,0,'f',1):QStringLiteral("—")};
    }
    if (station) {
        statHeaders = QStringList{QStringLiteral("可测试(点)"), automatic ? QStringLiteral("已判定(点)") : QStringLiteral("已执行(点)"),
                                  QStringLiteral("通过(点)"), QStringLiteral("异常(点)"),
                                  QStringLiteral("未执行(点)"), automatic ? QStringLiteral("本批通过率") : QStringLiteral("已执行通过率"),
                                  QStringLiteral("后台一致(条)")};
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
                         QStringLiteral("说明：本地更新成功不代表远动装置实收或正式验收通过；主站验收结论未提供。"));
        y += 20;
    }
    y += 6;

    // ================= 后台验证统计 =================
    if (station) {
        sectionTitle(automatic?QStringLiteral("三、本轮必需后台日志核对统计"):QStringLiteral("三、普通日志核对统计（未关联验收批次）"));
        const QVector<int> bkStatW = calcWidths({0.34, 0.33, 0.33}, usable);
        tableRow({"一致(条)", "可疑(条)", "缺报/多报等异常(条)"}, bkStatW, tableFont, true);
        tableRow({QString::number(data.backendPass),
                  QString::number(data.backendSuspect),
                  QString::number(data.backendNotFound)},
                 bkStatW, tableFont, false);
        if (automatic)
            evidenceParagraph(QStringLiteral("后台按事件计数；同一点的各通道、各变位阶段分别核对，一个点可能对应多条事件，事件条数不等于点数。"));
        y += 6;
    }

    // ================= 类型统计 =================
    sectionTitle(station ? "四、类型统计" : "三、类型统计");
    const QVector<int> typeW = calcWidths(station || masterSim || masterStation
        ? QVector<qreal>{0.16, 0.17, 0.17, 0.16, 0.17, 0.17}
        : QVector<qreal>{0.2, 0.2, 0.2, 0.2, 0.2}, usable);
    tableRow(masterStation
        ? QStringList{"类型", "任务点数", "已执行", "本地更新成功", "处理失败", "未执行"}
        : masterSim
        ? QStringList{"类型", "基准点数", "已确认", "人工通过", "人工失败", "未测"}
        : station
        ? QStringList{"类型", "可测试", "已执行", "一致", "不一致", "未执行"}
        : QStringList{"类型", "总点数", "一致", "不一致", "通过率"},
        typeW, tableFont, true);
    for (const auto &s : data.typeStats) {
        tableRow(station || masterSim || masterStation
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
        sectionTitle("五、普通日志核对明细");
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

    if (data.backendLog.runId>0) {
        const auto &log=data.backendLog;
        sectionTitle(log.checkKind=="SOE"?QStringLiteral("严格 SOE 核对来源与完整证据"):QStringLiteral("普通日志核对来源与完整证据"));
        evidenceParagraph(QStringLiteral("轮次：")+QString::number(log.runId)+" / "+log.runState+QStringLiteral("；后台日志：")+log.sourceFile);
        evidenceParagraph(QStringLiteral("核对方式：")+log.checkKind+QStringLiteral("；名称阈值 %1；候选窗 %2 s。").arg(log.nameThreshold,0,'g',17).arg(log.windowSeconds));
        if(log.checkKind=="SOE")evidenceParagraph(QStringLiteral("源时标容差：±%1 ms。").arg(log.toleranceMs));
        evidenceParagraph(log.reason);
        evidenceParagraph(QStringLiteral("所选日志修订：%1；核对修订：%2；核对人：%3；核对时间：%4；当时源事件：%5；文件 SHA-256：%6。")
            .arg(log.historyRevisionId).arg(log.checkRevisionId).arg(log.checkedBy,log.checkedAt).arg(log.sourceEventCount).arg(log.sourceSha256));
        const auto rows=[&](const QString &title,const QStringList &headers,const QVector<QStringList> &values){
            sectionTitle(title);for(const auto &row:values){QStringList cells;for(int i=0;i<headers.size();++i)cells.append(headers[i]+QStringLiteral("：")+row.value(i));evidenceParagraph(cells.join(QStringLiteral("；")));}
        };
        rows(QStringLiteral("事件级核对结果"),log.resultHeaders,log.resultRows);
        rows(QStringLiteral("核对实收原始事件"),log.masterHeaders,log.masterRows);
        rows(QStringLiteral("后台原始日志"),log.historyHeaders,log.historyRows);
        rows(QStringLiteral("日志修订台账"),log.historyRevisionHeaders,log.historyRevisionRows);
        rows(QStringLiteral("核对修订台账"),log.checkRevisionHeaders,log.checkRevisionRows);
        rows(QStringLiteral("采集与继验全过程审计"),log.lifecycleHeaders,log.lifecycleRows);
        rows(QStringLiteral("历史日志完整原文"),log.historicalLogHeaders,log.historicalLogRows);
        rows(QStringLiteral("历史核对完整结果"),log.historicalResultHeaders,log.historicalResultRows);
        rows(QStringLiteral("全过程原始源事件"),log.masterHeaders,log.allMasterRows);
    }
    if ((station || masterStation || (masterSim && data.soe.runId>0)) && !automatic) {
        const auto &soe=data.soe;
        sectionTitle(QStringLiteral("SOE 专项核对（独立来源批次）"));
        evidenceParagraph(QStringLiteral("专项结论：")+soe.status+QStringLiteral("；来源：")+soe.sourceKind+" / "+soe.sourceRunId
            +QStringLiteral("；核对轮次：")+QString::number(soe.runId)+" / "+soe.runState);
        evidenceParagraph(QStringLiteral("操作员：")+soe.operatorName+QStringLiteral("；后台日志：")+soe.sourceFile);
        evidenceParagraph(QStringLiteral("所选日志修订：%1；核对修订：%2；核对人：%3；核对时间：%4；当时源事件：%5；文件 SHA-256：%6。")
            .arg(soe.historyRevisionId).arg(soe.checkRevisionId).arg(soe.checkedBy,soe.checkedAt).arg(soe.sourceEventCount).arg(soe.sourceSha256));
        evidenceParagraph(QStringLiteral("规则：")+soe.checkKind+QStringLiteral("；源时标容差 ±%1 ms；名称阈值 %2；候选窗 %3 s。").arg(soe.toleranceMs).arg(soe.nameThreshold,0,'g',17).arg(soe.windowSeconds));
        evidenceParagraph(soe.reason);
        evidenceParagraph(QStringLiteral("核对本来源批次实收变位与后台日志，总召不作为 SOE；本地执行、全动作/复归覆盖及外部主站正式验收分别判断。"));
        const auto evidenceRows=[&](const QString &title,const QStringList &headers,const QVector<QStringList> &rows){
            sectionTitle(title);
            if(rows.isEmpty())evidenceParagraph(QStringLiteral("尚无本来源批次的记录。"));
            for(const auto &row:rows){QStringList fields;for(int i=0;i<headers.size();++i)fields.append(headers[i]+QStringLiteral("：")+row.value(i));evidenceParagraph(fields.join(QStringLiteral("；")));}
        };
        evidenceRows(QStringLiteral("SOE 事件级完整核对证据"),soe.resultHeaders,soe.resultRows);
        evidenceRows(QStringLiteral("104 实收 SOE 原始事件"),soe.masterHeaders,soe.masterRows);
        evidenceRows(QStringLiteral("SOE 后台原始日志"),soe.historyHeaders,soe.historyRows);
        evidenceRows(QStringLiteral("SOE 日志修订台账"),soe.historyRevisionHeaders,soe.historyRevisionRows);
        evidenceRows(QStringLiteral("SOE 核对修订台账"),soe.checkRevisionHeaders,soe.checkRevisionRows);
        evidenceRows(QStringLiteral("SOE 采集与继验全过程审计"),soe.lifecycleHeaders,soe.lifecycleRows);
        evidenceRows(QStringLiteral("SOE 历史日志完整原文"),soe.historicalLogHeaders,soe.historicalLogRows);
        evidenceRows(QStringLiteral("SOE 历史核对完整结果"),soe.historicalResultHeaders,soe.historicalResultRows);
        evidenceRows(QStringLiteral("SOE 全过程原始源事件"),soe.masterHeaders,soe.allMasterRows);
        sectionTitle(QStringLiteral("SOE 冻结依据"));evidenceParagraph(soe.basis);
    }

    // ================= 对点明细（含后台验证结果） =================
    sectionTitle(station ? "六、逐点结果明细" : "四、执行明细");
    const QVector<int> detailW = masterStation
        ? calcWidths({0.08, 0.12, 0.06, 0.07, 0.09, 0.09, 0.07, 0.08,
                      0.14, 0.11, 0.09}, usable)
        : station
        ? calcWidths({0.09, 0.22, 0.07, 0.08, 0.18, 0.36}, usable)
        : calcWidths({0.1, 0.18, 0.08, 0.16, 0.08, 0.1, 0.1, 0.2}, usable);
    tableRow(masterStation
        ? QStringList{"状态", "主站点名", "IOA", "类型", "104接收值", "61850转换值",
                      "104品质", "IED", "Reference", "处理原因", "点位时间"}
        : station
        ? QStringList{"状态", "点名称", "IOA", "类型", "104 检查/实收", "问题说明"}
        : QStringList{"状态", "点名称", "IOA", "Reference", "类型", "发送值", "接收值", "原因"},
        detailW, smallFont, true);
    for (const auto &r : data.rows) {
        QStringList cells;
        if (masterStation)
            cells = QStringList{masterStationStatusText(r.status), r.name,
                                r.ioa > 0 ? QString::number(r.ioa) : "",
                                r.type, r.recv, r.converted, r.quality, r.ied, r.ref,
                                r.reason, r.testTime};
        else if (station)
            cells = QStringList{r.status, r.name, r.ioa > 0 ? QString::number(r.ioa) : "",
                                r.type, r.recv, r.reason};
        else
            cells = QStringList{r.status, r.name, r.ioa > 0 ? QString::number(r.ioa) : "",
                                r.ref, r.type, r.sent, r.recv, r.reason};
        tableRow(cells, detailW, smallFont, false);
    }
    if(masterSim){
        for (const auto &type : {QStringLiteral("遥信"), QStringLiteral("遥测")}) {
            bool hasType = false;
            for (const auto &r : data.rows) hasType |= r.type == type;
            if (!hasType) continue;
            const bool yx = type == QStringLiteral("遥信");
            const auto widths = yx ? calcWidths({0.08,0.19,0.21,0.21,0.15,0.10,0.06},usable)
                                   : calcWidths({0.08,0.19,0.35,0.16,0.14,0.08},usable);
            const QStringList headers = yx
                ? QStringList{"点号","遥信名称","动作时间","复归时间","验收时间","验收人","状态"}
                : QStringList{"点号","遥测名称","各通道遥测值","验收时间","验收人","状态"};
            const auto headerLines = wrappedCells(headers,widths,smallFont);
            painter.setFont(smallFont);
            const int lineHeight = painter.fontMetrics().height() + 2;
            const int headerCount = lineCount(headerLines);
            ensureSpace(40 + (headerCount + 1) * lineHeight + 12);
            y += 8;
            painter.setPen(Qt::black);
            sectionTitle(type + QStringLiteral("验收报告"));
            drawWrappedRow(headerLines,widths,smallFont,true,0,headerCount);
            for (const auto &r : data.rows) if (r.type == type) {
                const QStringList cells = yx
                    ? QStringList{r.pointNumber,r.name,r.actionTime,r.resetTime,r.acceptanceTime,r.acceptorName,r.status}
                    : QStringList{r.pointNumber,r.name,r.channelValues,r.acceptanceTime,r.acceptorName,r.status};
                const auto lines = wrappedCells(cells,widths,smallFont);
                const int count = lineCount(lines);
                int offset = 0;
                while (offset < count) {
                    int available = (kBottom - y - 6) / lineHeight;
                    if (available < 1) {
                        newPage();
                        drawWrappedRow(headerLines,widths,smallFont,true,0,headerCount);
                        available = (kBottom - y - 6) / lineHeight;
                    }
                    const int chunk = qMin(count - offset,available);
                    drawWrappedRow(lines,widths,smallFont,false,offset,chunk);
                    offset += chunk;
                }
            }
        }
        y += 8;
        auto evidenceRow = [&](const QStringList& cells, const QVector<int>& widths, bool header) {
            painter.setFont(smallFont);
            const QFontMetrics fm(smallFont);
            int height=18;
            for(int i=0;i<cells.size();++i)
                height=qMax(height,fm.boundingRect(QRect(0,0,widths[i]-6,2000),Qt::TextWrapAnywhere,cells[i]).height()+6);
            ensureSpace(height);
            painter.setPen(Qt::black);
            int x=kMargin;
            for(int i=0;i<cells.size();++i) {
                if(header)painter.fillRect(x,y,widths[i],height,QColor(240,242,245));
                painter.drawRect(x,y,widths[i],height);
                painter.drawText(QRect(x+3,y+3,widths[i]-6,height-6),Qt::TextWrapAnywhere,cells[i]);
                x+=widths[i];
            }
            y+=height;
        };
        ensureSpace(110);
        sectionTitle("人工确认与接收品质");const auto widths=calcWidths({0.07,0.1,0.1,0.13,0.14,0.14,0.32},usable);
        evidenceRow({"IOA","类型","品质","协议时标","确认人","确认时间","现场说明"},widths,true);
        for(const auto &r:data.rows)evidenceRow({QString::number(r.ioa),r.type,r.quality,r.testTime,r.acceptorName,r.acceptanceTime,r.reason},widths,false);
        ensureSpace(100);
        sectionTitle("多通道验收证据与遥信时序");
        painter.setPen(Qt::black);
        // 通道证据包含多行时标，不能使用会省略文本的紧凑表格。
        for (const auto& r : data.rows) {
            const QStringList paragraphs = {r.type + " · IOA " + QString::number(r.ioa) + " · " + r.name,
                r.channelResults, QStringLiteral("动作：") + r.actionTime, QStringLiteral("复归：") + r.resetTime};
            for (const auto& paragraph : paragraphs) for (const auto& line : paragraph.split('\n')) {
                painter.setFont(smallFont);
                const int height=qMax(18,painter.fontMetrics().boundingRect(QRect(0,0,usable,2000),Qt::TextWordWrap,line).height());
                ensureSpace(height+4);
                painter.drawText(QRect(kMargin,y,usable,height),Qt::TextWordWrap,line);
                y+=height+4;
            }
            y+=6;
        }
        ensureSpace(110);
        sectionTitle("104 接收与命令记录");const auto auditW=calcWidths({0.04,0.05,0.06,0.07,0.06,0.05,0.07,0.15,0.15,0.25,0.05},usable);
        evidenceRow(data.auditHeaders,auditW,true);for(const auto &r:data.auditRows)evidenceRow(r,auditW,false);
    }
    if (data.rows.isEmpty())
        tableRow(masterStation
            ? QStringList{"（最近一次运行暂无正式点级处理记录）", "", "", "", "", "", "", "", "", "", ""}
            : station
            ? QStringList{"（暂无对点数据）", "", "", "", "", ""}
            : QStringList{"（暂无预验收记录）",
                          "", "", "", "", "", "", ""}, detailW, smallFont, false);

    if (masterStation) {
        sectionTitle("任务点完整执行证据");
        for (const auto &r : data.rows) {
            evidenceParagraph(r.type + QStringLiteral(" · IOA ") + QString::number(r.ioa) + QStringLiteral(" · ") + r.name);
            evidenceParagraph(QStringLiteral("状态：") + masterStationStatusText(r.status)
                + QStringLiteral("；接收值：") + r.recv + QStringLiteral("；转换值：") + r.converted
                + QStringLiteral("；104 品质：") + r.quality + QStringLiteral("；时标：") + r.testTime);
            evidenceParagraph(QStringLiteral("IED：") + r.ied + QStringLiteral("；Reference：") + r.ref);
            evidenceParagraph(QStringLiteral("说明：") + r.reason);
        }
        if (!data.taskBasis.isEmpty()) {
            sectionTitle("任务冻结依据");
            evidenceParagraph(QStringLiteral("任务编号：") + data.taskId + QStringLiteral("；创建人：") + data.operatorName);
            evidenceParagraph(data.taskBasis);
        }
        if (!data.lifecycleHeaders.isEmpty()) {
            sectionTitle("任务生命周期审计");
            for (const auto &row : data.lifecycleRows) {
                QStringList cells;
                for (int i = 0; i < data.lifecycleHeaders.size(); ++i)
                    cells.append(data.lifecycleHeaders[i] + QStringLiteral("：") + row.value(i));
                evidenceParagraph(cells.join(QStringLiteral("；")));
            }
        }
        if (!data.auditHeaders.isEmpty()) {
            sectionTitle("104 接收与重试事件明细");
            for (const auto &row : data.auditRows) {
                QStringList cells;
                for (int i = 0; i < data.auditHeaders.size(); ++i)
                    cells.append(data.auditHeaders[i] + QStringLiteral("：") + row.value(i));
                evidenceParagraph(cells.join(QStringLiteral("；")));
            }
        }
    }

    if (station) {
        y += 8;
        sectionTitle("七、逐点完整证据与时序留痕");
        for (const auto &r : data.rows) {
            evidenceParagraph(r.type + QStringLiteral(" · IOA ") + QString::number(r.ioa) + QStringLiteral(" · ") + r.name);
            evidenceParagraph(QStringLiteral("结论：") + r.status + QStringLiteral("；问题说明：") + r.reason);
            evidenceParagraph(QStringLiteral("Reference：") + r.ref);
            evidenceParagraph(QStringLiteral("预期/测试值：") + r.sent + QStringLiteral("；104 检查/实收：") + r.recv
                + QStringLiteral("；判定时间：") + r.testTime);
            evidenceParagraph(QStringLiteral("后台结果：") + r.backendStatus + QStringLiteral("；后台对象：") + r.backendObject
                + QStringLiteral("；后台动作：") + r.backendAction + QStringLiteral("；后台时间：") + r.backendTime);
            evidenceParagraph(QStringLiteral("动作时间：") + r.actionTime + QStringLiteral("；复归时间：") + r.resetTime
                + QStringLiteral("；验收时间：") + r.acceptanceTime + QStringLiteral("；验收人：") + r.acceptorName);
            evidenceParagraph(QStringLiteral("阶段与通道证据：\n") + r.channelResults);
        }
        if (data.rows.isEmpty())
            evidenceParagraph(QStringLiteral("暂无逐点验收留痕。"));
    }

    for (const auto& r : data.rows) if ((r.sent == QStringLiteral("0→1→0") || r.sent == QStringLiteral("延时自动复归") || r.sent == QStringLiteral("合成逻辑") || r.sent == QStringLiteral("通讯中断") || r.sent == QStringLiteral("遥测自动") || r.sent == QStringLiteral("全点遥信"))) {
        ensureSpace(80);
        sectionTitle(QStringLiteral("自动策略过程 · ") + r.name);
        painter.setFont(smallFont); painter.setPen(Qt::black);
        for (const auto& line : r.channelResults.split('\n')) {
            const int height=qMax(18,painter.fontMetrics().boundingRect(QRect(0,0,usable,2000),Qt::TextWrapAnywhere,line).height()+4);
            ensureSpace(height);painter.drawText(QRect(kMargin,y,usable,height),Qt::TextWrapAnywhere,line);y+=height;
        }
    }
    painter.end();
    return true;
}
