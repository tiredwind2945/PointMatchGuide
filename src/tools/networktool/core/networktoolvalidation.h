#pragma once
#include "networktooltypes.h"
#include <QString>
#include <QStringList>
namespace NetworkTool {
enum class RouteOutputPlatform { Windows, Linux };
/// 校验 IPv4 或域名，避免将任意文本交给系统命令。
bool isValidTarget(const QString &target);
/// 校验端口范围 1~65535。
bool isValidPort(int port);
/// 生成场景抓包过滤建议。
QString captureFilter(const QString &target, quint16 port);
/// 解析 Windows/Linux ping 输出，提取统计信息。
PingStatistics parsePingOutput(const QString &output);
/// 解析 route print 或 ip route show 输出，保留全部候选路由及 Metric。
QList<RouteInfo> parseRouteOutput(const QString &output, RouteOutputPlatform platform);
/// 从路由表文本中分析目标 IP 的出口网卡。
RouteAnalysisResult analyzeRouteFromTable(const QString &target,
                                          const QList<RouteInfo> &routes,
                                          const QList<NetworkInterfaceInfo> &interfaces);
/// 将 Ping 统计格式化为可读摘要。
QString formatPingStatistics(const PingStatistics &stats);
/// 格式化路由分析结果为可读文本。
QString formatRouteAnalysis(const RouteAnalysisResult &result);
/// 解析 Windows arp -a 与 Linux ip neigh show 输出。
QList<ArpEntry> parseArpOutput(const QString &output);
/// 从 netstat/ss 输出中筛选精确的本地监听端口。
QStringList filterListeningPort(const QString &output, quint16 port);
} // namespace NetworkTool
