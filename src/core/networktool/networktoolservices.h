#pragma once

#include "networktooltypes.h"

#include <QObject>

namespace NetworkTool {

/// 异步服务公共边界。实现类必须在完成或失败时发出 finished，且不得阻塞 UI 线程。
class NetworkOperationService : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    ~NetworkOperationService() override = default;

public slots:
    virtual void cancel() = 0;

signals:
    void finished(const NetworkTool::OperationResult &result);
    void logGenerated(const NetworkTool::LogEntry &entry);
};

class PingService : public NetworkOperationService
{
    Q_OBJECT
public:
    using NetworkOperationService::NetworkOperationService;
public slots:
    virtual void startPing(const NetworkTool::PingRequest &request) = 0;
};

class TcpProbeService : public NetworkOperationService
{
    Q_OBJECT
public:
    using NetworkOperationService::NetworkOperationService;
public slots:
    virtual void startProbe(const NetworkTool::TcpProbeRequest &request) = 0;
};

class PortService : public NetworkOperationService
{
    Q_OBJECT
public:
    using NetworkOperationService::NetworkOperationService;
public slots:
    virtual void queryLocalPort(const NetworkTool::PortLookupRequest &request) = 0;
};

class NetworkInfoService : public NetworkOperationService
{
    Q_OBJECT
public:
    using NetworkOperationService::NetworkOperationService;
public slots:
    virtual void refreshInterfaces() = 0;
signals:
    void interfacesRefreshed(const QList<NetworkTool::NetworkInterfaceInfo> &interfaces);
};

class RouteService : public NetworkOperationService
{
    Q_OBJECT
public:
    using NetworkOperationService::NetworkOperationService;
public slots:
    virtual void refreshRoutes() = 0;
    virtual void analyzeTargetRoute(const QString &target) = 0;
signals:
    void routesRefreshed(const QList<NetworkTool::RouteInfo> &routes);
};

class ArpService : public NetworkOperationService
{
    Q_OBJECT
public:
    using NetworkOperationService::NetworkOperationService;
public slots:
    virtual void refreshArpTable() = 0;
signals:
    void arpTableRefreshed(const QList<NetworkTool::ArpEntry> &entries);
};

class PacketCaptureService : public NetworkOperationService
{
    Q_OBJECT
public:
    using NetworkOperationService::NetworkOperationService;
public slots:
    virtual void startCapture(const NetworkTool::PacketCaptureRequest &request) = 0;
    virtual void stopCapture() = 0;
    virtual void saveCapture(const QString &path) = 0;
signals:
    void packetCountChanged(quint64 packetCount);
};

} // namespace NetworkTool
