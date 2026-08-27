#pragma once

#include "core/networktool/networktooltypes.h"

#include <QObject>

namespace NetworkTool {

/// 网络排障单页工作台用例编排器。
/// 当前阶段仅固定公开函数与信号边界，后续注入各平台异步 Service 实现。
class NetworkToolController : public QObject
{
    Q_OBJECT
public:
    explicit NetworkToolController(QObject *parent = nullptr);

    void refreshNetworkInformation();
    void startPing(const PingRequest &request);
    void startTcpProbe(const TcpProbeRequest &request);
    void startQuickIec104Probe(const QString &target);
    void startQuickIec61850Probe(const QString &target);
    void queryLocalPort(const PortLookupRequest &request);
    void startInterfaceProbe(const InterfaceProbeRequest &request);
    void refreshArpTable();
    void startPacketCapture(const PacketCaptureRequest &request);
    void stopPacketCapture();
    void savePacketCapture(const QString &path);
    void startDiagnosis(const DiagnosisRequest &request);
    void exportReport(const QString &path);
    void shutdown();

signals:
    void stateChanged(NetworkTool::ToolState state);
    void logAdded(const NetworkTool::LogEntry &entry);
    void operationFinished(const NetworkTool::OperationResult &result);
    void interfacesChanged(const QList<NetworkTool::NetworkInterfaceInfo> &interfaces);
    void routesChanged(const QList<NetworkTool::RouteInfo> &routes);
    void arpTableChanged(const QList<NetworkTool::ArpEntry> &entries);
    void packetCountChanged(quint64 packetCount);

private:
    void reportFrameworkPlaceholder(TaskType task, const QString &operationName);
};

} // namespace NetworkTool
