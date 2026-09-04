#include "networktoolvalidation.h"
#include <QHostAddress>
#include <QRegularExpression>
#include <limits>
namespace NetworkTool {
namespace {

QString netmaskFromPrefix(int prefixLength)
{
    if (prefixLength < 0 || prefixLength > 32) return {};
    const quint32 mask = prefixLength == 0 ? 0 : (~0u << (32 - prefixLength));
    return QStringLiteral("%1.%2.%3.%4")
        .arg((mask >> 24) & 0xFF).arg((mask >> 16) & 0xFF)
        .arg((mask >> 8) & 0xFF).arg(mask & 0xFF);
}

int tokenIndex(const QStringList &tokens, const QString &token)
{
    for (int index = 0; index < tokens.size(); ++index) {
        if (tokens.at(index) == token) return index;
    }
    return -1;
}

bool endpointUsesPort(const QString &endpoint, quint16 port)
{
    const int separator = endpoint.lastIndexOf(QLatin1Char(':'));
    if (separator < 0) return false;
    bool ok = false;
    const uint value = endpoint.mid(separator + 1).toUInt(&ok);
    return ok && value == port;
}

} // namespace

bool isValidTarget(const QString &target)
{
    const QString value = target.trimmed();
    if (value.isEmpty() || value.size() > 253) return false;
    QHostAddress address;
    if (address.setAddress(value)) return address.protocol() == QAbstractSocket::IPv4Protocol;
    static const QRegularExpression pattern(QStringLiteral(
        R"(^(?=.{1,253}$)(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\.)*[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?$)"));
    return pattern.match(value).hasMatch();
}

bool isValidPort(int port)
{
    return port >= 1 && port <= 65535;
}

QString captureFilter(const QString &target, quint16 port)
{
    return target.trimmed().isEmpty() ? QStringLiteral("tcp port %1").arg(port)
        : QStringLiteral("host %1 and tcp port %2").arg(target.trimmed()).arg(port);
}

PingStatistics parsePingOutput(const QString &output)
{
    PingStatistics stats;
    if (output.isEmpty()) return stats;

    // Windows 格式: "Packets: Sent = 4, Received = 3, Lost = 1 (25% loss),"
    static const QRegularExpression rxPacketsWin(
        QStringLiteral(R"(Sent\s*=\s*(\d+)\s*,\s*Received\s*=\s*(\d+)\s*,\s*Lost\s*=\s*(\d+))"));
    static const QRegularExpression rxPacketsWinZh(
        QStringLiteral(R"(已发送\s*=\s*(\d+)\s*[，,]\s*已接收\s*=\s*(\d+)\s*[，,]\s*丢失\s*=\s*(\d+))"));
    // Linux 格式: "3 packets transmitted, 3 received, 0% packet loss"
    static const QRegularExpression rxPacketsLinux(
        QStringLiteral(R"((\d+)\s+packets?\s+transmitted.*?(\d+)\s+received.*?(\d+)%?\s+(?:packet\s+)?loss)"));

    auto matchWin = rxPacketsWin.match(output);
    auto matchLinux = rxPacketsLinux.match(output);

    if (matchWin.hasMatch()) {
        stats.sent = matchWin.captured(1).toInt();
        stats.received = matchWin.captured(2).toInt();
        stats.lost = matchWin.captured(3).toInt();
    } else if (rxPacketsWinZh.match(output).hasMatch()) {
        const auto match = rxPacketsWinZh.match(output);
        stats.sent = match.captured(1).toInt();
        stats.received = match.captured(2).toInt();
        stats.lost = match.captured(3).toInt();
    } else if (matchLinux.hasMatch()) {
        stats.sent = matchLinux.captured(1).toInt();
        stats.received = matchLinux.captured(2).toInt();
        stats.lost = stats.sent - stats.received;
    } else {
        return stats;
    }

    stats.lossRate = stats.sent > 0 ? (stats.lost * 100.0 / stats.sent) : 0.0;

    // 延迟: Windows "Minimum = 1ms, Maximum = 5ms, Average = 2ms"
    // Linux "rtt min/avg/max/mdev = 0.123/0.456/0.789/0.012 ms"
    static const QRegularExpression rxDelayWin(
        QStringLiteral(R"(Minimum\s*=\s*([\d.]+)\s*ms.*Maximum\s*=\s*([\d.]+)\s*ms.*Average\s*=\s*([\d.]+)\s*ms)"));
    static const QRegularExpression rxDelayWinZh(
        QStringLiteral(R"(最短\s*=\s*([\d.]+)ms.*最长\s*=\s*([\d.]+)ms.*平均\s*=\s*([\d.]+)ms)"));
    static const QRegularExpression rxDelayLinux(
        QStringLiteral(R"(min/avg/max(?:/mdev)?\s*=\s*([\d.]+)/([\d.]+)/([\d.]+))"));

    auto matchDelayWin = rxDelayWin.match(output);
    auto matchDelayLinux = rxDelayLinux.match(output);

    if (matchDelayWin.hasMatch()) {
        stats.minMs = matchDelayWin.captured(1).toDouble();
        stats.maxMs = matchDelayWin.captured(2).toDouble();
        stats.avgMs = matchDelayWin.captured(3).toDouble();
        stats.valid = true;
    } else if (rxDelayWinZh.match(output).hasMatch()) {
        const auto match = rxDelayWinZh.match(output);
        stats.minMs = match.captured(1).toDouble();
        stats.maxMs = match.captured(2).toDouble();
        stats.avgMs = match.captured(3).toDouble();
        stats.valid = true;
    } else if (matchDelayLinux.hasMatch()) {
        stats.minMs = matchDelayLinux.captured(1).toDouble();
        stats.avgMs = matchDelayLinux.captured(2).toDouble();
        stats.maxMs = matchDelayLinux.captured(3).toDouble();
        stats.valid = true;
    }

    return stats;
}

QList<RouteInfo> parseRouteOutput(const QString &output, RouteOutputPlatform platform)
{
    QList<RouteInfo> routes;
    if (platform == RouteOutputPlatform::Windows) {
        const QRegularExpression pattern(QStringLiteral(
            R"((\d{1,3}(?:\.\d{1,3}){3})\s+(\d{1,3}(?:\.\d{1,3}){3})\s+(\S+)\s+(\S+)\s+(\d+))"));
        auto matches = pattern.globalMatch(output);
        while (matches.hasNext()) {
            const auto match = matches.next();
            QHostAddress destination;
            QHostAddress netmask;
            if (!destination.setAddress(match.captured(1))
                || !netmask.setAddress(match.captured(2))) {
                continue;
            }
            routes.append({match.captured(1), match.captured(2), match.captured(3),
                           match.captured(4), match.captured(5).toInt()});
        }
        return routes;
    }

    for (const QString &rawLine : output.split(QLatin1Char('\n'))) {
        const QStringList tokens = rawLine.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (tokens.isEmpty()) continue;

        RouteInfo route;
        if (tokens.first() == QStringLiteral("default")) {
            route.destination = QStringLiteral("0.0.0.0");
            route.netmask = QStringLiteral("0.0.0.0");
        } else {
            const QStringList network = tokens.first().split(QLatin1Char('/'));
            QHostAddress address;
            if (network.isEmpty() || network.size() > 2 || !address.setAddress(network.first())
                || address.protocol() != QAbstractSocket::IPv4Protocol) {
                continue;
            }
            bool prefixOk = network.size() == 1;
            const int prefix = network.size() == 1 ? 32 : network.at(1).toInt(&prefixOk);
            route.netmask = prefixOk ? netmaskFromPrefix(prefix) : QString();
            if (route.netmask.isEmpty()) continue;
            route.destination = address.toString();
        }

        const int deviceIndex = tokenIndex(tokens, QStringLiteral("dev"));
        if (deviceIndex < 0 || deviceIndex + 1 >= tokens.size()) continue;
        route.interfaceName = tokens.at(deviceIndex + 1);

        const int gatewayIndex = tokenIndex(tokens, QStringLiteral("via"));
        route.gateway = gatewayIndex >= 0 && gatewayIndex + 1 < tokens.size()
            ? tokens.at(gatewayIndex + 1) : QStringLiteral("On-link");

        const int metricIndex = tokenIndex(tokens, QStringLiteral("metric"));
        route.metric = metricIndex >= 0 && metricIndex + 1 < tokens.size()
            ? tokens.at(metricIndex + 1).toInt() : 0;
        routes.append(route);
    }
    return routes;
}

RouteAnalysisResult analyzeRouteFromTable(const QString &target,
                                          const QList<RouteInfo> &routes,
                                          const QList<NetworkInterfaceInfo> &interfaces)
{
    RouteAnalysisResult result;
    result.target = target;

    QHostAddress targetAddr;
    if (!targetAddr.setAddress(target.trimmed())
        || targetAddr.protocol() != QAbstractSocket::IPv4Protocol
        || routes.isEmpty()) return result;

    // 查找最匹配的路由（最长前缀匹配）
    const quint32 targetIPv4 = targetAddr.toIPv4Address();
    int bestPrefixLen = -1;
    int bestMetric = std::numeric_limits<int>::max();

    for (const RouteInfo &route : routes) {
        QHostAddress routeDest;
        QHostAddress routeMask;
        if (!routeDest.setAddress(route.destination) || !routeMask.setAddress(route.netmask))
            continue;

        const quint32 destIPv4 = routeDest.toIPv4Address();
        const quint32 maskIPv4 = routeMask.toIPv4Address();

        if ((targetIPv4 & maskIPv4) == (destIPv4 & maskIPv4)) {
            // 计算前缀长度
            quint32 maskBits = maskIPv4;
            int prefixLen = 0;
            while (maskBits & 0x80000000u) { ++prefixLen; maskBits <<= 1; }

            if (prefixLen > bestPrefixLen
                || (prefixLen == bestPrefixLen && route.metric < bestMetric)) {
                bestPrefixLen = prefixLen;
                bestMetric = route.metric;
                result.interfaceName = route.interfaceName;
                result.nextHop = route.gateway;
                result.isOnLink = (route.gateway.compare(QStringLiteral("On-link"), Qt::CaseInsensitive) == 0
                                   || route.gateway.isEmpty());
            }
        }
    }

    // 查找对应网卡的 IP
    if (!result.interfaceName.isEmpty()) {
        for (const NetworkInterfaceInfo &iface : interfaces) {
            if (iface.name == result.interfaceName || iface.id == result.interfaceName
                || iface.ipv4Address == result.interfaceName) {
                result.localIp = iface.ipv4Address;
                result.interfaceName = iface.name;
                break;
            }
        }
    }

    result.valid = bestPrefixLen >= 0;
    return result;
}

QString formatPingStatistics(const PingStatistics &stats)
{
    if (!stats.valid && stats.sent == 0)
        return QStringLiteral("无有效统计信息");

    return QStringLiteral("已发送 %1，已接收 %2，丢失 %3（丢包率 %4%）\n最小延迟 %5ms，最大延迟 %6ms，平均延迟 %7ms")
        .arg(stats.sent).arg(stats.received).arg(stats.lost)
        .arg(stats.lossRate, 0, 'f', 1)
        .arg(stats.minMs, 0, 'f', 2)
        .arg(stats.maxMs, 0, 'f', 2)
        .arg(stats.avgMs, 0, 'f', 2);
}

QString formatRouteAnalysis(const RouteAnalysisResult &result)
{
    if (!result.valid)
        return QStringLiteral("无法分析到目标 %1 的路由").arg(result.target);

    return QStringLiteral("目标：%1\n预计出口网卡：%2\n本地 IP：%3\n下一跳：%4")
        .arg(result.target, result.interfaceName, result.localIp, result.nextHop);
}

QList<ArpEntry> parseArpOutput(const QString &output)
{
    QList<ArpEntry> entries;
    const QStringList lines = output.split('\n');
    const QRegularExpression windowsPattern(QStringLiteral(
        R"(^\s*(\d{1,3}(?:\.\d{1,3}){3})\s+([0-9A-Fa-f]{2}(?:-[0-9A-Fa-f]{2}){5})\s+(\S+))"));
    const QRegularExpression linuxPattern(QStringLiteral(
        R"(^\s*(\d{1,3}(?:\.\d{1,3}){3})\s+dev\s+\S+\s+lladdr\s+([0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5})\s+(\S+))"));
    for (const QString &line : lines) {
        auto match = windowsPattern.match(line);
        if (!match.hasMatch()) match = linuxPattern.match(line);
        if (match.hasMatch()) entries.append({match.captured(1), match.captured(2), match.captured(3)});
    }
    return entries;
}

QStringList filterListeningPort(const QString &output, quint16 port)
{
    QStringList result;
    for (const QString &line : output.split('\n')) {
        const QStringList fields = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        QString localEndpoint;
        const bool windowsListening = fields.size() >= 4
            && (fields.at(3).compare(QStringLiteral("LISTENING"), Qt::CaseInsensitive) == 0
                || fields.at(3) == QStringLiteral("侦听"));
        if (fields.size() >= 4 && fields.first().compare(QStringLiteral("TCP"), Qt::CaseInsensitive) == 0
            && windowsListening) {
            localEndpoint = fields.at(1);
        } else if (fields.size() >= 4
                   && fields.first().compare(QStringLiteral("LISTEN"), Qt::CaseInsensitive) == 0) {
            localEndpoint = fields.at(3);
        }
        if (!localEndpoint.isEmpty() && endpointUsesPort(localEndpoint, port))
            result.append(line.trimmed());
    }
    return result;
}

} // namespace NetworkTool
