#include "networktoolcontroller.h"

namespace NetworkTool {

NetworkToolController::NetworkToolController(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<OperationResult>();
    qRegisterMetaType<LogEntry>();
    qRegisterMetaType<ToolState>();
}

void NetworkToolController::refreshNetworkInformation()
{ reportFrameworkPlaceholder(TaskType::RouteAnalysis, QStringLiteral("刷新网卡、IP 与路由")); }

void NetworkToolController::startPing(const PingRequest &)
{ reportFrameworkPlaceholder(TaskType::Ping, QStringLiteral("Ping")); }

void NetworkToolController::startTcpProbe(const TcpProbeRequest &)
{ reportFrameworkPlaceholder(TaskType::TcpProbe, QStringLiteral("TCP 端口检测")); }

void NetworkToolController::startQuickIec104Probe(const QString &target)
{
    TcpProbeRequest request;
    request.target = target;
    request.port = 2404;
    startTcpProbe(request);
}

void NetworkToolController::startQuickIec61850Probe(const QString &target)
{
    TcpProbeRequest request;
    request.target = target;
    request.port = 102;
    startTcpProbe(request);
}

void NetworkToolController::queryLocalPort(const PortLookupRequest &)
{ reportFrameworkPlaceholder(TaskType::LocalPortLookup, QStringLiteral("本机端口占用查询")); }

void NetworkToolController::startInterfaceProbe(const InterfaceProbeRequest &)
{ reportFrameworkPlaceholder(TaskType::InterfaceProbe, QStringLiteral("指定网卡连接测试")); }

void NetworkToolController::refreshArpTable()
{ reportFrameworkPlaceholder(TaskType::ArpLookup, QStringLiteral("ARP 表刷新")); }

void NetworkToolController::startPacketCapture(const PacketCaptureRequest &)
{ reportFrameworkPlaceholder(TaskType::PacketCapture, QStringLiteral("开始抓包")); }

void NetworkToolController::stopPacketCapture()
{ reportFrameworkPlaceholder(TaskType::PacketCapture, QStringLiteral("停止抓包")); }

void NetworkToolController::savePacketCapture(const QString &)
{ reportFrameworkPlaceholder(TaskType::PacketCapture, QStringLiteral("保存抓包文件")); }

void NetworkToolController::startDiagnosis(const DiagnosisRequest &)
{ reportFrameworkPlaceholder(TaskType::Diagnosis, QStringLiteral("一键诊断")); }

void NetworkToolController::exportReport(const QString &)
{ reportFrameworkPlaceholder(TaskType::Diagnosis, QStringLiteral("导出排障报告")); }

void NetworkToolController::shutdown()
{
    // 后续统一取消短任务并等待抓包 Worker 安全退出。
}

void NetworkToolController::reportFrameworkPlaceholder(TaskType task, const QString &operationName)
{
    const QString message = QStringLiteral("%1：功能接口已就绪，平台实现待确认后接入。")
                                .arg(operationName);
    emit logAdded({QDateTime::currentDateTime(), LogLevel::Info, message});
    emit operationFinished({task, false, message, QString()});
}

} // namespace NetworkTool
