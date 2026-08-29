#include "core/reportpdfwriter.h"

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QDir>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

} // namespace

int main(int argc, char *argv[])
{
    // PDF 仅依赖 QtGui 的离屏绘制；测试不需要连接实际显示服务。
    qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    QGuiApplication app(argc, argv);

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

    const QString filePath = QDir::temp().filePath(
        QStringLiteral("pmg_sequence_forwarding_pdf_report_test.pdf"));
    QFile::remove(filePath);
    QString error;
    const bool exported = ReportPdfWriter::writeSequenceForwarding(
        QStringLiteral("测试工程"), run, {result}, {attempt}, filePath, &error);
    const QFileInfo fileInfo(filePath);
    const bool ok = require(exported, "顺序转发 PDF 应可导出")
        && require(error.isEmpty(), "成功导出不应返回错误")
        && require(fileInfo.exists() && fileInfo.size() > 0, "导出的 PDF 文件应非空");
    QFile::remove(filePath);
    return ok ? 0 : 1;
}
