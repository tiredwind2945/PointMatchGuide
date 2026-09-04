#pragma once

#include "tools/networktool/core/networktoolservices.h"
#include "tools/networktool/core/networktooltypes.h"

#include <QHostAddress>
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <memory>
class QTcpSocket;
class QTimer;

namespace NetworkTool {

/// 网络排障单页工作台用例编排器。
/// 负责所有异步网络操作的生命周期管理和结果分发。
class NetworkToolController : public QObject
{
    Q_OBJECT
public:
    explicit NetworkToolController(QObject *parent = nullptr);
    /// 放在 cpp 中生成，确保 unique_ptr 所持 Qt 前置声明类型在销毁时已完整定义。
    ~NetworkToolController() override;

    /// 刷新本机网卡、路由、默认出口等基础信息。
    void refreshNetworkInformation();
    /// 执行 Ping 测试。
    void startPing(const PingRequest &request);
    /// 执行 TCP 端口连通性检测。
    void startTcpProbe(const TcpProbeRequest &request);
    /// 快捷检测 IEC 104 默认端口 2404。
    void startQuickIec104Probe(const QString &target);
    /// 快捷检测 IEC 61850 MMS 默认端口 102。
    void startQuickIec61850Probe(const QString &target);
    /// 查询本机指定端口的占用进程。
    void queryLocalPort(const PortLookupRequest &request);
    /// 指定网卡执行 Ping 或 TCP 测试。
    void startInterfaceProbe(const InterfaceProbeRequest &request);
    /// 刷新本机 ARP 缓存表。
    void refreshArpTable();
    /// 开始抓包。
    void startPacketCapture(const PacketCaptureRequest &request);
    /// 停止抓包。
    void stopPacketCapture();
    /// 将临时抓包文件保存到用户指定路径。
    void savePacketCapture(const QString &path);
    /// 执行一键诊断（网卡→路由→Ping→ARP→TCP 端口）。
    void startDiagnosis(const DiagnosisRequest &request);
    /// 导出排障报告。
    void exportReport(const QString &path);
    /// 加载/保存设置。
    NetworkToolSettings settings() const;
    void setSettings(const NetworkToolSettings &settings);
    /// 获取当前计算机名。
    QString hostName() const;
    /// 获取默认出口网卡信息。
    NetworkInterfaceInfo defaultGatewayInterface() const;
    /// 获取当前缓存的路由表。
    QList<RouteInfo> cachedRoutes() const;
    /// 获取当前缓存的网卡列表。
    QList<NetworkInterfaceInfo> cachedInterfaces() const;
    /// 分析目标路由。
    RouteAnalysisResult analyzeTargetRoute(const QString &target) const;
    /// 解析域名后异步分析目标路由，并通过 routeAnalysisReady 返回。
    void requestRouteAnalysis(const QString &target);
    /// 关闭所有运行中的进程和连接。
    void shutdown();

signals:
    void stateChanged(NetworkTool::ToolState state);
    void logAdded(const NetworkTool::LogEntry &entry);
    void operationFinished(const NetworkTool::OperationResult &result);
    void interfacesChanged(const QList<NetworkTool::NetworkInterfaceInfo> &interfaces);
    void routesChanged(const QList<NetworkTool::RouteInfo> &routes);
    void arpTableChanged(const QList<NetworkTool::ArpEntry> &entries);
    void packetCountChanged(quint64 packetCount);
    void pingStatisticsReady(const NetworkTool::PingStatistics &stats);
    void routeAnalysisReady(const NetworkTool::RouteAnalysisResult &result);
    void diagnosisReady(const NetworkTool::DiagnosisReport &report);
    void taskRunningChanged(NetworkTool::TaskType task, bool running);

private:
    void appendLog(LogLevel level, const QString &message);
    void finishOperation(TaskType task, bool success, const QString &summary,
                         const QString &detail = QString());
    void rejectOperation(TaskType task, const QString &summary,
                         const QString &detail = QString());
    bool validateTarget(const QString &target, TaskType task);
    bool validatePort(int port, TaskType task);
    bool validatePingParameters(const PingRequest &request, TaskType task);
    void startPingProcess(const PingRequest &request, TaskType resultTask);
    void startTcpSocketProbe(const TcpProbeRequest &request, TaskType resultTask);
    void runSystemQuery(TaskType task, const QString &program, const QStringList &arguments);
    void handleSystemQueryFinished(int exitCode, QProcess::ExitStatus status);
    void handlePingFinished(int exitCode, QProcess::ExitStatus status);
    void updateDefaultGateway();
    void updateOverallState();
    void beginOperation(TaskType task);
    void resolveRouteAnalysis(const QString &target, bool forDiagnosis);
    void completeRouteAnalysis(const QString &originalTarget,
                               const QList<QHostAddress> &addresses,
                               bool forDiagnosis,
                               const QString &resolutionError = QString());
    void continueDiagnosisAfterRoute(const RouteAnalysisResult &route,
                                     const QString &resolvedTarget);
    void updateCapturePacketCount();
    void advanceDiagnosis(TaskType task, bool success, const QString &summary,
                          const QString &detail);
    void saveSettings() const;
    void loadSettings();

    std::unique_ptr<QProcess> m_pingProcess;
    std::unique_ptr<QProcess> m_queryProcess;
    std::unique_ptr<QProcess> m_captureProcess;
    std::unique_ptr<QTcpSocket> m_tcpSocket;
    std::unique_ptr<QTimer> m_tcpTimer;
    std::unique_ptr<QTimer> m_captureCountTimer;
    TaskType m_queryTask = TaskType::LocalPortLookup;
    TaskType m_pingTask = TaskType::Ping;
    TaskType m_tcpTask = TaskType::TcpProbe;
    QString m_capturePath;
    QList<LogEntry> m_reportLogs;
    NetworkToolSettings m_settings;
    QList<NetworkInterfaceInfo> m_interfaces;
    QList<RouteInfo> m_routes;
    QList<ArpEntry> m_arpEntries;
    NetworkInterfaceInfo m_defaultGatewayIface;
    Services::PcapPacketCounter m_capturePacketCounter;
    QElapsedTimer m_tcpElapsedTimer;
    bool m_pingActive = false;
    bool m_tcpActive = false;
    bool m_queryActive = false;
    bool m_captureActive = false;
    bool m_captureStopRequested = false;
    bool m_captureSaveActive = false;
    bool m_routeLookupActive = false;
    bool m_errorState = false;
    bool m_shuttingDown = false;
    bool m_diagnosisActive = false;
    TaskType m_diagnosisExpectedTask = TaskType::RouteAnalysis;
    DiagnosisReport m_diagnosisReport;
    DiagnosisRequest m_diagnosisRequest;
    RouteAnalysisResult m_diagnosisRoute;
    QString m_diagnosisResolvedTarget;
};

} // namespace NetworkTool
