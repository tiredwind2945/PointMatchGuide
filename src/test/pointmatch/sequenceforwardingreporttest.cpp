#include "projectdata/pointtypes.h"
#include "pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h"
#include "pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h"
#include <xlsxdocument.h>

#include <QGuiApplication>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

int runReportBuilderTests()
{
    SequenceForwardingReportContext context;
    context.projectName = QStringLiteral("测试工程");
    context.station = QStringLiteral("测试站");
    context.createTime = QStringLiteral("2026-08-22 09:00:00");
    context.generatedTime = QStringLiteral("2026-08-22 10:00:10");

    SequenceForwardingRunRecord run;
    run.id = 7;
    run.projectId = 1;
    run.pointType = PointType::Unknown;
    run.state = QStringLiteral("COMPLETED_WITH_ERRORS");
    run.totalCount = 4;
    run.startedAt = QDateTime::fromString(QStringLiteral("2026-08-22 10:00:00"),
                                          QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    run.finishedAt = run.startedAt.addSecs(10);

    QVector<SequenceForwardingResultRecord> results;
    for (int index = 0; index < 4; ++index) {
        SequenceForwardingResultRecord result;
        result.runId = run.id;
        result.queueIndex = index + 1;
        result.orderIndex = 10 + index;
        result.pointNo = 101 + index;
        result.pointType = index % 2 == 0 ? PointType::YX : PointType::YC;
        result.pointName = QStringLiteral("点%1").arg(index + 1);
        result.scdReference = QStringLiteral("IED1LD0/LLN0$ST$P%1$stVal").arg(index + 1);
        result.iedName = QStringLiteral("IED1");
        result.finishedAt = run.finishedAt;
        results.append(result);
    }
    results[0].status = QStringLiteral("COMPLETED");
    results[1].status = QStringLiteral("FAILED");
    results[1].reason = QStringLiteral("写入失败");
    results[2].status = QStringLiteral("UNKNOWN");
    results[3].status = QStringLiteral("PENDING");

    SequenceForwardingAttemptRecord firstAttempt;
    firstAttempt.runId = run.id;
    firstAttempt.queueIndex = 1;
    firstAttempt.attemptNo = 1;
    SequenceForwardingAttemptRecord retryAttempt = firstAttempt;
    retryAttempt.attemptNo = 2;

    const auto built = SequenceForwardingReportBuilder::build(
        context, run, results, {firstAttempt, retryAttempt});
    const ReportData &report = built.report;
    bool ok = require(built.summarizedRun.processedCount == 3
                          && built.summarizedRun.succeededCount == 1
                          && built.summarizedRun.failedCount == 2,
                      "报告运行摘要应由逐点结果重新计算")
        && require(report.total == 4 && report.executed == 3
                       && report.pass == 1 && report.fail == 2 && report.unexecuted == 1,
                   "报告汇总应区分成功、异常和未执行")
        && require(report.projectName == context.projectName
                       && report.station == context.station
                       && report.generatedTime == context.generatedTime,
                   "报告应保留调用方传入的工程上下文")
        && require(report.runState == QStringLiteral("已完成（含失败）")
                       && report.elapsed == QStringLiteral("10s"),
                   "报告应转换运行状态并计算耗时")
        && require(report.typeStats.size() == 2
                       && report.typeStats.at(0).total == 2
                       && report.typeStats.at(0).executed == 2
                       && report.typeStats.at(1).total == 2
                       && report.typeStats.at(1).unexecuted == 1,
                   "混合批次应按遥信、遥测分别统计")
        && require(report.rows.size() == 4
                       && report.rows.first().reason == QStringLiteral("共2次写入尝试")
                       && report.rows.at(1).reason == QStringLiteral("写入失败"),
                   "逐点报告应保留失败原因并标记重试次数");

    SequenceForwardingRunRecord emptyRun = run;
    emptyRun.totalCount = 2;
    const auto empty = SequenceForwardingReportBuilder::build(context, emptyRun, {}, {});
    ok &= require(empty.report.total == 2 && empty.report.executed == 0
                      && empty.report.unexecuted == 2 && empty.report.rate == 0.0
                      && empty.report.rows.isEmpty() && empty.report.typeStats.isEmpty(),
                  "无逐点结果时应保留计划总数并安全返回零统计");

    QVector<SequenceForwardingAttemptRecord> scatteredAttempts;
    for (int queueIndex : {4, 2, 1, 2, 99, 2}) {
        auto attempt = firstAttempt;
        attempt.queueIndex = queueIndex;
        scatteredAttempts.append(attempt);
    }
    const auto scattered = SequenceForwardingReportBuilder::build(
        context, run, results, scatteredAttempts);
    ok &= require(scattered.report.rows.at(0).reason.isEmpty()
                      && scattered.report.rows.at(1).reason
                          == QStringLiteral("写入失败；共3次写入尝试")
                      && scattered.report.rows.at(2).reason.isEmpty()
                      && scattered.report.rows.at(3).reason.isEmpty(),
                  "乱序尝试应按队列归属计数，零次/一次和无对应点的尝试不追加重试说明");
    const auto noAttempts = SequenceForwardingReportBuilder::build(context, run, results, {});
    ok &= require(noAttempts.report.rows.at(1).reason == QStringLiteral("写入失败")
                      && noAttempts.report.rows.at(0).reason.isEmpty(),
                  "尝试记录为空时应保留原原因，不沿用上次构建的计数");
    return ok ? 0 : 1;
}

// Excel 和 PDF 共用测试入口，各自保留原有导出断言。
int runExcelReportTests()
{
    SequenceForwardingRunRecord run;
    run.id = 1;
    run.projectId = 1;
    run.pointType = PointType::YX;
    run.state = QStringLiteral("COMPLETED");
    run.totalCount = 2;
    run.processedCount = 2;
    run.succeededCount = 1;
    run.failedCount = 1;
    run.transferMode = SequenceForwardingTransferMode::Manual;
    run.config.sendIntervalMs = 300;
    run.config.ycValueOffset = 25.0;
    run.operatorName = QStringLiteral("operator");
    run.startedAt = QDateTime::currentDateTime().addSecs(-1);
    run.finishedAt = QDateTime::currentDateTime();

    SequenceForwardingResultRecord result;
    result.runId = run.id;
    result.projectId = run.projectId;
    result.queueIndex = 1;
    result.orderIndex = 2;
    result.pointNo = 101;
    result.pointType = PointType::YX;
    result.pointName = QStringLiteral("断路器位置");
    result.scdReference = QStringLiteral("IED1LD0/XCBR1.Pos.stVal");
    result.status = QStringLiteral("COMPLETED");
    result.sentValue = QStringLiteral("分");
    result.finishedAt = run.finishedAt;

    SequenceForwardingAttemptRecord attempt;
    attempt.runId = run.id;
    attempt.queueIndex = result.queueIndex;
    attempt.rcdPointId = 1;
    attempt.attemptNo = 1;
    attempt.action = QStringLiteral("YX_ON");
    attempt.value = result.sentValue;
    attempt.success = true;
    attempt.startedAt = run.startedAt;
    attempt.finishedAt = run.finishedAt;

    // 每次执行独立目录，两个报告分组并行运行也不会覆盖彼此的产物。
    QTemporaryDir output;
    if (!require(output.isValid(), "报告临时目录应可创建"))
        return 1;
    const QString filePath = output.filePath(QStringLiteral("report.xlsx"));
    const bool exported = SequenceForwardingReportExport::exportExcel(
        filePath, QStringLiteral("测试工程"), run, {result}, {attempt});
    const QFileInfo fileInfo(filePath);
    bool ok = require(exported, "顺序转发报告应可导出")
        && require(fileInfo.exists() && fileInfo.size() > 0, "导出的报告文件应非空");
    // 故意传入过期摘要。导出统计必须取明细，而不是照抄内存中的成功/失败数。
    QXlsx::Document first(filePath);
    first.selectSheet(QStringLiteral("转发报告"));
    ok &= require(first.read(15, 2).toInt() == 1 && first.read(17, 2).toInt() == 0,
                  "export counts must be derived from persisted details");
    QVector<SequenceForwardingResultRecord> incomplete;
    for (const QString &status : {QStringLiteral("PARTIAL"), QStringLiteral("UNKNOWN"), QStringLiteral("PENDING")}) {
        auto copy = result;
        copy.queueIndex = incomplete.size() + 1;
        copy.status = status;
        incomplete.append(copy);
    }
    run.totalCount = 3;
    const auto path = output.filePath(QStringLiteral("incomplete.xlsx"));
    ok &= require(SequenceForwardingReportExport::exportExcel(path, "test", run, incomplete, {}),
                  "incomplete report should export");
    QXlsx::Document saved(path);
    saved.selectSheet(QStringLiteral("转发报告"));
    ok &= require(saved.read(15, 2).toInt() == 2 && saved.read(16, 2).toInt() == 0
                  && saved.read(17, 2).toInt() == 2 && saved.read(18, 2).toInt() == 1,
                  "unknown and partial must count as exceptions, never success or unexecuted");
    saved.selectSheet(QStringLiteral("逐点记录"));
    ok &= require(saved.read(2, 9).toString() == QStringLiteral("部分完成")
                  && saved.read(3, 9).toString() == QStringLiteral("结果未知")
                  && saved.read(4, 9).toString() == QStringLiteral("未执行"),
                  "export must distinguish partial, unknown and pending");

    // 一个手动批次合并遥信和遥测，但总计下仍要按类型显示覆盖情况。
    run.pointType = PointType::Unknown;
    run.state = QStringLiteral("MANUALLY_ENDED_INCOMPLETE");
    run.totalCount = 2;
    auto ycPending = result;
    ycPending.queueIndex = 2;
    ycPending.pointType = PointType::YC;
    ycPending.pointName = QStringLiteral("母线电压");
    ycPending.status = QStringLiteral("PENDING");
    ycPending.sentValue.clear();
    const QString mixedPath = output.filePath(QStringLiteral("mixed-manual.xlsx"));
    ok &= require(SequenceForwardingReportExport::exportExcel(
                      mixedPath, QStringLiteral("测试工程"), run, {result, ycPending}, {attempt}),
                  "mixed manual report should export");
    QXlsx::Document mixed(mixedPath);
    mixed.selectSheet(QStringLiteral("转发报告"));
    ok &= require(mixed.read(4, 2).toString() == QStringLiteral("遥信+遥测")
                      && mixed.read(6, 2).toString() == QStringLiteral("手动结束（未完成）"),
                  "mixed manual run should use readable type and terminal state");
    ok &= require(mixed.read(19, 2).toString() == QStringLiteral("1 / 1 / 1 / 0 / 0")
                      && mixed.read(20, 2).toString() == QStringLiteral("1 / 0 / 0 / 0 / 1"),
                  "mixed manual report should preserve per-type coverage statistics");
    return ok ? 0 : 1;
}

int runPdfReportTests()
{

    SequenceForwardingRunRecord run;
    run.id = 1;
    run.projectId = 1;
    run.pointType = PointType::YX;
    run.state = QStringLiteral("COMPLETED");
    run.totalCount = 1;
    run.processedCount = 1;
    run.succeededCount = 1;
    run.transferMode = SequenceForwardingTransferMode::Automatic;
    run.config.sendIntervalMs = 200;
    run.config.retryCount = 1;
    run.startedAt = QDateTime::currentDateTime().addSecs(-1);
    run.finishedAt = QDateTime::currentDateTime();

    SequenceForwardingResultRecord result;
    result.runId = run.id;
    result.queueIndex = 1;
    result.orderIndex = 7;
    result.pointNo = 101;
    result.pointType = PointType::YX;
    result.pointName = QStringLiteral("断路器位置");
    result.iedName = QStringLiteral("IED1");
    result.scdReference = QStringLiteral("IED1LD0/XCBR1.Pos.stVal");
    result.status = QStringLiteral("COMPLETED");
    result.sentValue = QStringLiteral("分→合");
    result.finishedAt = run.finishedAt;

    SequenceForwardingAttemptRecord attempt;
    attempt.runId = run.id;
    attempt.queueIndex = result.queueIndex;
    attempt.attemptNo = 1;
    attempt.action = QStringLiteral("YX_ON");
    attempt.value = QStringLiteral("合");
    attempt.success = true;
    attempt.startedAt = run.startedAt;
    attempt.finishedAt = run.finishedAt;

    // 每次执行独立目录，两个报告分组并行运行也不会覆盖彼此的产物。
    QTemporaryDir output;
    if (!require(output.isValid(), "报告临时目录应可创建"))
        return 1;
    const QString filePath = output.filePath(QStringLiteral("report.pdf"));
    QString error;
    const bool exported = SequenceForwardingReportExport::exportPdf(
        QStringLiteral("测试工程"), run, {result}, {attempt}, filePath, &error);
    const QFileInfo fileInfo(filePath);
    const bool ok = require(exported, "顺序转发 PDF 应可导出")
        && require(error.isEmpty(), "成功导出不应返回错误")
        && require(fileInfo.exists() && fileInfo.size() > 0, "导出的 PDF 文件应非空");
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[])
{
    // Windows 使用已部署的原生平台插件；Linux 无显示服务时默认离屏绘制。
    // 允许测试调用方通过环境或 -platform 指定平台，不覆盖其选择。
#ifndef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
#endif
    QGuiApplication app(argc, argv);
    // 合并源码和测试目标，但保留 CTest 的独立分组及单项失败定位。
    const QStringList arguments = app.arguments();
    if (arguments.size() == 1) {
        int result = runReportBuilderTests();
        result |= runExcelReportTests();
        result |= runPdfReportTests();
        return result;
    }
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--builder"))
        return runReportBuilderTests();
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--excel"))
        return runExcelReportTests();
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--pdf"))
        return runPdfReportTests();
    require(false, "未知测试分组");
    return 2;
}
