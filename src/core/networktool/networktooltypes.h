#pragma once

#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QString>

namespace NetworkTool {

/// 网络排障任务类型；用于 Controller 与异步服务之间传递稳定语义。
enum class TaskType {
    Ping,
    TcpProbe,
    LocalPortLookup,
    InterfaceProbe,
    RouteAnalysis,
    ArpLookup,
    PacketCapture,
    Diagnosis
};

enum class LogLevel { Info, Success, Warning, Error };
enum class ToolState { Ready, Probing, Capturing, Error };
enum class Scenario { Iec104, Iec61850, Custom };
enum class InterfaceProbeType { Ping, Tcp };

struct PingRequest {
    QString target;
    int count = 4;
    int timeoutMs = 1000;
    QString localAddress;
};

struct TcpProbeRequest {
    QString target;
    quint16 port = 2404;
    int timeoutMs = 3000;
    QString localAddress;
};

struct PortLookupRequest { quint16 port = 2404; };

struct InterfaceProbeRequest {
    QString interfaceId;
    QString localAddress;
    QString target;
    InterfaceProbeType type = InterfaceProbeType::Ping;
    quint16 port = 2404;
};

struct PacketCaptureRequest {
    QString interfaceId;
    QString filter;
    QString outputPath;
};

struct DiagnosisRequest {
    QString target;
    Scenario scenario = Scenario::Iec104;
    int pingCount = 4;
    int pingTimeoutMs = 1000;
};

struct NetworkInterfaceInfo {
    QString id;
    QString name;
    QString description;
    QString ipv4Address;
    QString netmask;
    QString gateway;
    QString macAddress;
    QString dns;
    QString state;
    int mtu = 0;
    qint64 speedBitsPerSecond = 0;
    int interfaceIndex = -1;
};

struct RouteInfo {
    QString destination;
    QString netmask;
    QString gateway;
    QString interfaceName;
    int metric = 0;
};

struct ArpEntry { QString ipAddress; QString macAddress; QString type; };

struct OperationResult {
    TaskType task = TaskType::Ping;
    bool success = false;
    QString summary;
    QString detail;
};

struct LogEntry {
    QDateTime timestamp;
    LogLevel level = LogLevel::Info;
    QString message;
};

} // namespace NetworkTool

Q_DECLARE_METATYPE(NetworkTool::OperationResult)
Q_DECLARE_METATYPE(NetworkTool::LogEntry)
Q_DECLARE_METATYPE(NetworkTool::ToolState)
