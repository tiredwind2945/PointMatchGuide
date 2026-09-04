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
    CaptureSave,
    Diagnosis,
    ReportExport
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

/// V1.0 网络排障工具全局设置。
struct NetworkToolSettings {
    int pingCount = 4;
    int pingTimeoutMs = 1000;
    int tcpTimeoutMs = 3000;
    QString captureSaveDir;
    int logMaxEntries = 2000;
    bool autoScrollResults = true;
    bool rememberLastTarget = false;
    QString lastTarget;
};

/// Ping 统计结果（由 Ping 输出解析得到）。
struct PingStatistics {
    int sent = 0;
    int received = 0;
    int lost = 0;
    double lossRate = 0.0;
    double minMs = 0.0;
    double maxMs = 0.0;
    double avgMs = 0.0;
    bool valid = false;
};

/// 路由分析结果：目标 IP 经由哪张网卡出去。
struct RouteAnalysisResult {
    QString target;
    QString interfaceName;
    QString localIp;
    QString nextHop;
    bool isOnLink = false;
    bool valid = false;
};

/// 一键诊断的综合结果。
struct DiagnosisStep {
    QString name;
    bool passed = false;
    QString description;
    QString suggestion;
};

struct DiagnosisReport {
    QString target;
    Scenario scenario = Scenario::Iec104;
    QList<DiagnosisStep> steps;
    QString conclusion;
    QList<QString> suggestions;
};

} // namespace NetworkTool

Q_DECLARE_METATYPE(NetworkTool::OperationResult)
Q_DECLARE_METATYPE(NetworkTool::LogEntry)
Q_DECLARE_METATYPE(NetworkTool::ToolState)
Q_DECLARE_METATYPE(NetworkTool::TaskType)
Q_DECLARE_METATYPE(NetworkTool::PingStatistics)
Q_DECLARE_METATYPE(NetworkTool::RouteAnalysisResult)
Q_DECLARE_METATYPE(NetworkTool::DiagnosisReport)
