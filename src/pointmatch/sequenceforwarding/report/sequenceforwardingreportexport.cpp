#include "pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h"

#include "projectdata/pointtypes.h"

#include <QDateTime>
#include <QPair>
#include <QStringList>
#include <QVector>

#include "xlsxdocument.h"
#include <QPdfWriter>
#include <QPainter>
#include <QFont>
#include <QFontMetrics>
#include <QPageSize>

using namespace QXlsx;

namespace {

const int kMargin = 40;   // 左右页边距
const int kTop    = 52;   // 顶部起始
const int kBottom = 790;  // 底部边界（A4@100dpi 高约 842）

QString sequenceRunStateText(const QString &state)
{
    if (state == QLatin1String("RUNNING")) return QStringLiteral("运行中");
    if (state == QLatin1String("COMPLETED")) return QStringLiteral("完成");
    if (state == QLatin1String("COMPLETED_WITH_ERRORS")) return QStringLiteral("完成（含失败）");
    if (state == QLatin1String("MANUALLY_ENDED_INCOMPLETE")) return QStringLiteral("手动结束（未完成）");
    if (state == QLatin1String("STOPPED")) return QStringLiteral("已停止");
    if (state == QLatin1String("INTERRUPTED")) return QStringLiteral("异常中断");
    if (state == QLatin1String("PERSISTENCE_FAILED")) return QStringLiteral("记录保存失败");
    if (state == QLatin1String("START_FAILED")) return QStringLiteral("启动失败");
    return state.isEmpty() ? QStringLiteral("未知") : state;
}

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

bool exportExcelImpl(const QString &filePath, const QString &projectName,
                     const SequenceForwardingRunRecord &savedRun,
                     const QVector<SequenceForwardingResultRecord> &results,
                     const QVector<SequenceForwardingAttemptRecord> &attempts,
                     const QString &reportId, const QString &signedBy,
                     const QString &signedAt)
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
        if (!reportId.isEmpty()) {
            details.append({QStringLiteral("报告编号"), reportId});
            details.append({QStringLiteral("验收签署人"), signedBy});
            details.append({QStringLiteral("签署时间"), signedAt});
        }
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

bool exportPdfImpl(const QString &projectName, const SequenceForwardingRunRecord &savedRun,
                   const QVector<SequenceForwardingResultRecord> &results,
                   const QVector<SequenceForwardingAttemptRecord> &attempts,
                   const QString &filePath, QString *errorOut,
                   const QString &reportId, const QString &signedBy,
                   const QString &signedAt)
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
    const QString pointTypeText = run.pointType == PointType::YX ? QStringLiteral("遥信")
        : run.pointType == PointType::YC ? QStringLiteral("遥测")
        : QStringLiteral("遥信+遥测");
    const QString interval = run.transferMode == SequenceForwardingTransferMode::Manual
        ? QStringLiteral("不适用") : QString::number(run.config.sendIntervalMs);
    const QString yxRule = run.transferMode == SequenceForwardingTransferMode::Manual
        ? QStringLiteral("双击时读取实时值并发送反值") : QStringLiteral("每点依次发送分、合");
    const QString ycRule = run.transferMode == SequenceForwardingTransferMode::Manual
        ? QStringLiteral("双击发送下次值，成功后按偏移量递增")
        : QStringLiteral("RCD 点号 + %1").arg(run.config.ycValueOffset, 0, 'f', 3);
    QVector<QPair<QString, QString>> summary{
        {QStringLiteral("工程名称"), projectName},
        {QStringLiteral("转发类型"), pointTypeText},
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
    if (!reportId.isEmpty()) {
        summary.append({QStringLiteral("报告编号"), reportId});
        summary.append({QStringLiteral("验收签署人"), signedBy});
        summary.append({QStringLiteral("签署时间"), signedAt});
    }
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
                  result.scdReference, result.sentValue, SequenceForwardingPolicy::resultStatusText(result.status),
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

} // namespace

namespace SequenceForwardingReportExport {

bool exportExcel(const QString &filePath, const QString &projectName,
                 const SequenceForwardingRunRecord &run,
                 const QVector<SequenceForwardingResultRecord> &results,
                 const QVector<SequenceForwardingAttemptRecord> &attempts,
                 const QString &reportId, const QString &signedBy,
                 const QString &signedAt)
{
    return exportExcelImpl(filePath, projectName, run, results, attempts,
                           reportId, signedBy, signedAt);
}

bool exportPdf(const QString &projectName,
               const SequenceForwardingRunRecord &run,
               const QVector<SequenceForwardingResultRecord> &results,
               const QVector<SequenceForwardingAttemptRecord> &attempts,
               const QString &filePath, QString *errorOut,
               const QString &reportId, const QString &signedBy,
               const QString &signedAt)
{
    return exportPdfImpl(projectName, run, results, attempts, filePath, errorOut,
                         reportId, signedBy, signedAt);
}

}  // namespace SequenceForwardingReportExport
