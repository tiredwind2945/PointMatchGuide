#include "platform/network/common/networkinterfacequery.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QProcess>
#include <QRegularExpression>

namespace {

QString cidrToNetmask(int cidr)
{
    if (cidr < 0 || cidr > 32)
        return {};
    const quint32 mask = cidr == 0 ? 0 : (~0u << (32 - cidr));
    return QStringLiteral("%1.%2.%3.%4")
        .arg((mask >> 24) & 0xFF)
        .arg((mask >> 16) & 0xFF)
        .arg((mask >> 8) & 0xFF)
        .arg(mask & 0xFF);
}

QString ipProgram()
{
    for (const auto &path : {QStringLiteral("/usr/sbin/ip"), QStringLiteral("/sbin/ip"),
                             QStringLiteral("/usr/bin/ip"), QStringLiteral("/bin/ip")})
        if (QFileInfo(path).isExecutable()) return path;
    return {};
}

bool interfaceIsUp(const QString &interfaceName)
{
    QFile file(QStringLiteral("/sys/class/net/%1/operstate").arg(interfaceName));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    return QString::fromUtf8(file.readAll()).trimmed() == QLatin1String("up");
}

NetworkLinkState interfaceLinkState(const QString &interfaceName)
{
    QFile file(QStringLiteral("/sys/class/net/%1/carrier").arg(interfaceName));
    const auto carrier = file.open(QIODevice::ReadOnly | QIODevice::Text) ? file.readAll() : QByteArray{};
    QFile state(QStringLiteral("/sys/class/net/%1/operstate").arg(interfaceName));
    const auto operstate = state.open(QIODevice::ReadOnly | QIODevice::Text) ? state.readAll() : QByteArray{};
    return NetworkInterfaceQuery::linkStateFromSysfs(carrier, operstate);
}

} // namespace

namespace NetworkInterfaceQuery {

NetworkInterfaceInfo find(const QString &interfaceName)
{
    NetworkInterfaceInfo info;
    info.name = interfaceName;
    info.up = interfaceIsUp(interfaceName);
    info.linkState = interfaceLinkState(interfaceName);

    const auto executable = ipProgram();
    if (executable.isEmpty()) return info;
    QProcess addressProcess;
    addressProcess.start(executable,
                         {QStringLiteral("addr"), QStringLiteral("show"),
                          QStringLiteral("dev"), interfaceName});
    if (!addressProcess.waitForFinished(3000) || addressProcess.exitStatus() != QProcess::NormalExit
        || addressProcess.exitCode() != 0)
        return info;

    const QString output = QString::fromUtf8(addressProcess.readAllStandardOutput());
    const QRegularExpression ipv4Expression(
        QStringLiteral(R"(inet\s+(\d+\.\d+\.\d+\.\d+)/(\d+))"));
    auto matches = ipv4Expression.globalMatch(output);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        const QString address = QHostAddress(match.captured(1)).toString();
        if (!address.isEmpty() && !info.ipv4Addresses.contains(address)) {
            info.ipv4Addresses.append(address);
            info.ipv4Entries.append({address, cidrToNetmask(match.captured(2).toInt())});
        }
        if (info.ip.isEmpty()) {
            info.ip = address;
            info.netmask = cidrToNetmask(match.captured(2).toInt());
        }
    }

    QProcess routeProcess;
    routeProcess.start(executable,
                       {QStringLiteral("route"), QStringLiteral("show"),
                        QStringLiteral("dev"), interfaceName});
    if (!routeProcess.waitForFinished(3000) || routeProcess.exitStatus() != QProcess::NormalExit
        || routeProcess.exitCode() != 0) return info;
    {
        const QRegularExpression gatewayExpression(
            QStringLiteral(R"(default\s+via\s+(\d+\.\d+\.\d+\.\d+))"));
        const auto gatewayMatch = gatewayExpression.match(
            QString::fromUtf8(routeProcess.readAllStandardOutput()));
        if (gatewayMatch.hasMatch())
            info.gateway = gatewayMatch.captured(1);
    }

    info.valid = !info.ip.isEmpty();
    return info;
}

QVector<NetworkInterfaceInfo> all()
{
    QVector<NetworkInterfaceInfo> result;
    QDir directory(QStringLiteral("/sys/class/net"));
    if (!directory.exists())
        return result;

    const QFileInfoList entries = directory.entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (entry.fileName() != QLatin1String("lo"))
            result.append(find(entry.fileName()));
    }
    return result;
}

} // namespace NetworkInterfaceQuery
