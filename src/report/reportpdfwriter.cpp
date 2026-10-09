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
    if (status == QLatin1String("UPDATED")) return QStringLiteral("P6更新成功");
    if (status == QLatin1String("SEND_FAILED")) return QStringLiteral("发送失败");
    if (status == QLatin1String("UNMAPPED")) return QStringLiteral("未映射");
    if (status == QLatin1String("AMBIGUOUS")) return QStringLiteral("映射歧义");
    if (status == QLatin1String("INVALID_VALUE")) return QStringLiteral("数据无效");
    if (status == QLatin1String("PAUSED")) return QStringLiteral("暂停期间收到");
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
    const bool station = data.mode == QLatin1String(ReportModeText::kStationRemoteCheck);
    const bool masterStation = data.mode == QLatin1String(ReportModeText::kMasterStationPointMatch);
    const bool masterSim = data.mode == QLatin1String(ReportModeText::kMasterStationSimulation);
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
        statHeaders << QStringLiteral("暂停期间收到");
        statValues << QString::number(data.paused);
    }
    if (masterSim) {
        statHeaders = {"基准点数","已确认","人工通过","人工失败","未测","人工通过率"};
        statValues = {QString::number(data.total),QString::number(data.executed),QString::number(data.pass),QString::number(data.fail),QString::number(data.unexecuted),data.executed?QString("%1%").arg(data.rate,0,'f',1):QStringLiteral("—")};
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
    const QVector<int> typeW = calcWidths(station || masterSim
        ? QVector<qreal>{0.16, 0.17, 0.17, 0.16, 0.17, 0.17}
        : QVector<qreal>{0.2, 0.2, 0.2, 0.2, 0.2}, usable);
    tableRow(masterStation
        ? QStringList{"类型", "处理数", "更新成功", "处理失败", "成功率"}
        : masterSim
        ? QStringList{"类型", "基准点数", "已确认", "人工通过", "人工失败", "未测"}
        : station
        ? QStringList{"类型", "可测试", "已执行", "一致", "不一致", "未执行"}
        : QStringList{"类型", "总点数", "一致", "不一致", "通过率"},
        typeW, tableFont, true);
    for (const auto &s : data.typeStats) {
        tableRow(station || masterSim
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
        ? QStringList{"状态", "RCD点名", "IOA", "类型", "104接收值", "61850转换值",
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
    if(masterSim){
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
            ? QStringList{"（暂无对点数据）", "", "", "", "", "", "", "", "", "", "", ""}
            : QStringList{"（暂无预验收记录）",
                          "", "", "", "", "", "", ""}, detailW, smallFont, false);

    if (station) {
        y += 8;
        sectionTitle("七、逐点验收签署与时序留痕");
        const QVector<int> traceW = calcWidths(
            {0.12, 0.16, 0.14, 0.14, 0.14, 0.12, 0.18}, usable);
        tableRow({"IOA", "点名称", "动作时间", "复归时间", "验收时间",
                  "验收人", "通道结果"}, traceW, smallFont, true);
        for (const auto &r : data.rows) {
            tableRow({r.ioa > 0 ? QString::number(r.ioa) : QString(), r.name,
                      r.actionTime, r.resetTime, r.acceptanceTime,
                      r.acceptorName, r.channelResults},
                     traceW, smallFont, false);
        }
        if (data.rows.isEmpty())
            tableRow({"（暂无逐点验收留痕）", "", "", "", "", "", ""},
                     traceW, smallFont, false);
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
