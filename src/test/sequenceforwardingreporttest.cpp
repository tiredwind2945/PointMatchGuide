#include "report/excelreportwriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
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

    const QString filePath = QDir::temp().filePath(
        QStringLiteral("pmg_sequence_forwarding_report_test.xlsx"));
    QFile::remove(filePath);
    const bool exported = ExcelReportWriter::exportSequenceForwardingReport(
        filePath, QStringLiteral("测试工程"), run, {result}, {attempt});
    const QFileInfo fileInfo(filePath);
    const bool ok = require(exported, "顺序转发报告应可导出")
        && require(fileInfo.exists() && fileInfo.size() > 0, "导出的报告文件应非空");
    QFile::remove(filePath);
    return ok ? 0 : 1;
}
