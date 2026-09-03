#include "projectdata/pointtypes.h"
#include "report/excelreportwriter.h"
#include "report/reportpdfwriter.h"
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
    const bool exported = ExcelReportWriter::exportSequenceForwardingReport(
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
    ok &= require(ExcelReportWriter::exportSequenceForwardingReport(path, "test", run, incomplete, {}),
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
    ok &= require(ExcelReportWriter::exportSequenceForwardingReport(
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
    const bool exported = ReportPdfWriter::writeSequenceForwarding(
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
        int result = runExcelReportTests();
        result |= runPdfReportTests();
        return result;
    }
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--excel"))
        return runExcelReportTests();
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--pdf"))
        return runPdfReportTests();
    require(false, "未知测试分组");
    return 2;
}
