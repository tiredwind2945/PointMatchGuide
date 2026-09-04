#include "networktoolservices.h"

#include "networktoolvalidation.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#endif

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <QtEndian>

#include <iterator>
#include <vector>

namespace NetworkTool::Services {
namespace {

QStringList systemDnsServers()
{
#ifdef Q_OS_WIN
    return {};
#else
    QFile file(QStringLiteral("/etc/resolv.conf"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};

    QStringList result;
    const QRegularExpression expression(QStringLiteral(R"(^\s*nameserver\s+(\S+))"));
    while (!file.atEnd()) {
        const auto match = expression.match(QString::fromUtf8(file.readLine()));
        if (match.hasMatch() && !result.contains(match.captured(1)))
            result.append(match.captured(1));
    }
    return result;
#endif
}

qint64 linuxInterfaceSpeed(const QString &interfaceId)
{
#ifdef Q_OS_WIN
    Q_UNUSED(interfaceId)
    return 0;
#else
    QFile file(QStringLiteral("/sys/class/net/%1/speed").arg(interfaceId));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return 0;
    bool ok = false;
    const qint64 megabits = QString::fromLatin1(file.readAll()).trimmed().toLongLong(&ok);
    return ok && megabits > 0 ? megabits * 1000 * 1000 : 0;
#endif
}

#ifdef Q_OS_WIN
QString socketAddressText(const SOCKET_ADDRESS &address)
{
    if (!address.lpSockaddr || address.iSockaddrLength <= 0) return {};
    if (address.lpSockaddr->sa_family == AF_INET) {
        const auto *ipv4 = reinterpret_cast<const sockaddr_in *>(address.lpSockaddr);
        return QHostAddress(ntohl(ipv4->sin_addr.s_addr)).toString();
    }
    return {};
}

void enrichWindowsInterfaces(QList<NetworkInterfaceInfo> *interfaces)
{
    if (!interfaces) return;

    ULONG size = 0;
    ULONG status = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS,
                                        nullptr, nullptr, &size);
    if (status != ERROR_BUFFER_OVERFLOW || size == 0 || size > 4u * 1024u * 1024u)
        return;

    std::vector<unsigned char> buffer(size);
    auto *adapters = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    status = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS,
                                  nullptr, adapters, &size);
    if (status != NO_ERROR) return;

    for (PIP_ADAPTER_ADDRESSES adapter = adapters; adapter; adapter = adapter->Next) {
        QStringList dns;
        for (PIP_ADAPTER_DNS_SERVER_ADDRESS item = adapter->FirstDnsServerAddress;
             item; item = item->Next) {
            const QString address = socketAddressText(item->Address);
            if (!address.isEmpty() && !dns.contains(address)) dns.append(address);
        }
        QString gateway;
        if (adapter->FirstGatewayAddress) {
            gateway = socketAddressText(adapter->FirstGatewayAddress->Address);
        }

        const QString adapterName = QString::fromLatin1(adapter->AdapterName);
        const QString friendlyName = QString::fromWCharArray(adapter->FriendlyName);
        for (NetworkInterfaceInfo &info : *interfaces) {
            if (info.interfaceIndex != static_cast<int>(adapter->IfIndex)
                && info.id.compare(adapterName, Qt::CaseInsensitive) != 0
                && info.name.compare(friendlyName, Qt::CaseInsensitive) != 0) {
                continue;
            }
            info.id = adapterName;
            info.description = QString::fromWCharArray(adapter->Description);
            info.mtu = static_cast<int>(adapter->Mtu);
            info.speedBitsPerSecond = static_cast<qint64>(adapter->TransmitLinkSpeed);
            info.state = adapter->OperStatus == IfOperStatusUp
                ? QStringLiteral("已连接") : QStringLiteral("未连接");
            info.dns = dns.join(QStringLiteral(", "));
            if (!gateway.isEmpty()) info.gateway = gateway;
        }
    }
}

QString processName(quint32 processId)
{
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return {};
    wchar_t path[32768] = {};
    DWORD length = static_cast<DWORD>(std::size(path));
    const bool success = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
    CloseHandle(process);
    return success ? QFileInfo(QString::fromWCharArray(path, static_cast<int>(length))).fileName()
                   : QString();
}
#endif

quint32 readUint32(const char *data, bool littleEndian)
{
    return littleEndian ? qFromLittleEndian<quint32>(data)
                        : qFromBigEndian<quint32>(data);
}

} // namespace

QList<NetworkInterfaceInfo> networkInterfaces()
{
    QList<NetworkInterfaceInfo> result;
    const QString dns = systemDnsServers().join(QStringLiteral(", "));
    for (const QNetworkInterface &item : QNetworkInterface::allInterfaces()) {
        if (!(item.flags() & QNetworkInterface::IsUp)
            || (item.flags() & QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry &address : item.addressEntries()) {
            if (address.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;
            NetworkInterfaceInfo info;
            info.id = item.name();
            info.name = item.humanReadableName();
            info.description = item.humanReadableName();
            info.ipv4Address = address.ip().toString();
            info.netmask = address.netmask().toString();
            info.macAddress = item.hardwareAddress();
            info.dns = dns;
            info.state = item.flags() & QNetworkInterface::IsRunning
                ? QStringLiteral("已连接") : QStringLiteral("已启用");
            info.mtu = item.maximumTransmissionUnit();
            info.speedBitsPerSecond = linuxInterfaceSpeed(item.name());
            info.interfaceIndex = item.index();
            result.append(info);
        }
    }
#ifdef Q_OS_WIN
    enrichWindowsInterfaces(&result);
#endif
    return result;
}

CommandSpec pingCommand(const PingRequest &request)
{
    CommandSpec command;
    command.program = QStringLiteral("ping");
#ifdef Q_OS_WIN
    command.arguments << QStringLiteral("-n") << QString::number(request.count)
                      << QStringLiteral("-w") << QString::number(request.timeoutMs);
    if (!request.localAddress.isEmpty())
        command.arguments << QStringLiteral("-S") << request.localAddress;
#else
    command.arguments << QStringLiteral("-c") << QString::number(request.count)
                      << QStringLiteral("-W")
                      << QString::number(qMax(1, (request.timeoutMs + 999) / 1000));
    if (!request.localAddress.isEmpty())
        command.arguments << QStringLiteral("-I") << request.localAddress;
#endif
    command.arguments << request.target.trimmed();
    return command;
}

CommandSpec routeQueryCommand()
{
#ifdef Q_OS_WIN
    return {QStringLiteral("route"), {QStringLiteral("print")}};
#else
    return {QStringLiteral("ip"), {QStringLiteral("route"), QStringLiteral("show")}};
#endif
}

CommandSpec arpQueryCommand()
{
#ifdef Q_OS_WIN
    return {QStringLiteral("arp"), {QStringLiteral("-a")}};
#else
    return {QStringLiteral("ip"), {QStringLiteral("neigh"), QStringLiteral("show")}};
#endif
}

CommandSpec localPortQueryCommand()
{
#ifdef Q_OS_WIN
    return {QStringLiteral("netstat"),
            {QStringLiteral("-ano"), QStringLiteral("-p"), QStringLiteral("tcp")}};
#else
    return {QStringLiteral("ss"), {QStringLiteral("-ltnp")}};
#endif
}

QString captureInterfaceName(const QString &interfaceId)
{
#ifdef Q_OS_WIN
    if (interfaceId.startsWith(QStringLiteral("\\Device\\NPF_"), Qt::CaseInsensitive))
        return interfaceId;
    if (interfaceId.startsWith(QLatin1Char('{')) && interfaceId.endsWith(QLatin1Char('}')))
        return QStringLiteral("\\Device\\NPF_%1").arg(interfaceId);
#endif
    return interfaceId;
}

CommandSpec captureCommand(const PacketCaptureRequest &request, const QString &outputPath)
{
    const QString interfaceName = captureInterfaceName(request.interfaceId);
#ifdef Q_OS_WIN
    CommandSpec command{QStringLiteral("dumpcap"),
                        {QStringLiteral("-P"), QStringLiteral("-i"), interfaceName,
                         QStringLiteral("-w"), outputPath}};
    if (!request.filter.isEmpty())
        command.arguments << QStringLiteral("-f") << request.filter;
#else
    CommandSpec command{QStringLiteral("tcpdump"),
                        {QStringLiteral("-i"), interfaceName,
                         QStringLiteral("-w"), outputPath}};
    if (!request.filter.isEmpty()) command.arguments << request.filter;
#endif
    return command;
}

QList<RouteInfo> parseSystemRouteOutput(const QString &output)
{
#ifdef Q_OS_WIN
    return parseRouteOutput(output, RouteOutputPlatform::Windows);
#else
    return parseRouteOutput(output, RouteOutputPlatform::Linux);
#endif
}

bool isValidCaptureFilter(const QString &filter)
{
    if (filter.size() > 1024 || filter.contains(QLatin1Char('\n'))
        || filter.contains(QLatin1Char('\r')) || filter.contains(QChar::Null)) {
        return false;
    }
    for (const QChar character : filter) {
        if (!character.isPrint() && character != QLatin1Char('\t')) return false;
    }
    return true;
}

QString captureFailureSummary(const QString &standardError)
{
    const QString error = standardError.toLower();
    if (error.contains(QStringLiteral("syntax error"))
        || error.contains(QStringLiteral("parse error"))
        || error.contains(QStringLiteral("invalid filter"))
        || error.contains(QStringLiteral("can't parse filter"))) {
        return QStringLiteral("过滤表达式无效，请检查后重试");
    }
    if (error.contains(QStringLiteral("permission"))
        || error.contains(QStringLiteral("not permitted"))
        || error.contains(QStringLiteral("access denied"))
        || error.contains(QStringLiteral("权限"))) {
        return QStringLiteral("抓包权限不足");
    }
    if (error.contains(QStringLiteral("no such device"))
        || error.contains(QStringLiteral("interface not found"))) {
        return QStringLiteral("所选抓包网卡不可用");
    }
    return QStringLiteral("抓包异常结束");
}

QString pingFailureSummary(const QString &output)
{
    const QString text = output.toLower();
    if (text.contains(QStringLiteral("could not find host"))
        || text.contains(QStringLiteral("name or service not known"))
        || text.contains(QStringLiteral("temporary failure in name resolution"))
        || text.contains(QStringLiteral("找不到主机"))) {
        return QStringLiteral("Ping 域名解析失败");
    }
    if (text.contains(QStringLiteral("general failure"))
        || text.contains(QStringLiteral("network is unreachable"))
        || text.contains(QStringLiteral("connect: network is unreachable"))
        || text.contains(QStringLiteral("一般故障"))) {
        return QStringLiteral("本地网络异常");
    }
    if (text.contains(QStringLiteral("destination host unreachable"))
        || text.contains(QStringLiteral("destination net unreachable"))
        || text.contains(QStringLiteral("目标主机不可达"))
        || text.contains(QStringLiteral("目标网络不可达"))) {
        return QStringLiteral("Ping 目标不可达");
    }
    if (text.contains(QStringLiteral("request timed out"))
        || text.contains(QStringLiteral("100% packet loss"))
        || text.contains(QStringLiteral("请求超时"))) {
        return QStringLiteral("Ping 超时");
    }
    return QStringLiteral("Ping 失败");
}

QString formatLocalPortResult(const QString &output, quint16 port)
{
    const QStringList matched = filterListeningPort(output, port);
    if (matched.isEmpty())
        return QStringLiteral("TCP %1 当前未发现监听进程").arg(port);

    QStringList formatted;
    for (const QString &line : matched) {
#ifdef Q_OS_WIN
        const QStringList fields = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                              Qt::SkipEmptyParts);
        const QString state = fields.size() > 3 ? fields.at(3) : QStringLiteral("LISTENING");
        bool pidOk = false;
        const quint32 pid = fields.isEmpty() ? 0 : fields.last().toUInt(&pidOk);
        QString detail = QStringLiteral("端口：%1，协议：TCP，状态：%2")
            .arg(port).arg(state);
        if (pidOk) {
            detail += QStringLiteral("，PID：%1").arg(pid);
            const QString name = processName(pid);
            if (!name.isEmpty()) detail += QStringLiteral("，进程：%1").arg(name);
        }
        formatted.append(detail);
#else
        formatted.append(line);
#endif
    }
    return formatted.join(QLatin1Char('\n'));
}

QString createCapturePath(const PacketCaptureRequest &request,
                          const QString &defaultDirectory,
                          QString *error)
{
    if (error) error->clear();
    if (!request.outputPath.trimmed().isEmpty()) {
        const QFileInfo requested(request.outputPath.trimmed());
        if (requested.exists()) {
            if (error) *error = QStringLiteral("抓包输出文件已存在，请选择新文件名");
            return {};
        }
        QDir directory = requested.dir();
        if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
            if (error) *error = QStringLiteral("无法创建抓包保存目录：%1").arg(directory.path());
            return {};
        }
        return requested.absoluteFilePath();
    }

    const QString directoryPath = defaultDirectory.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::TempLocation)
        : defaultDirectory;
    QDir directory(directoryPath);
    if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
        if (error) *error = QStringLiteral("无法创建抓包保存目录：%1").arg(directoryPath);
        return {};
    }

    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"));
    const QString suffix = QUuid::createUuid().toString(QUuid::Id128).left(8);
    return directory.absoluteFilePath(
        QStringLiteral("pointmatchguide_network_capture_%1_%2.pcap")
            .arg(timestamp, suffix));
}

CaptureCopyResult copyCaptureFile(const QString &sourcePath, const QString &destinationPath)
{
    if (destinationPath.trimmed().isEmpty())
        return {false, QStringLiteral("保存路径不能为空")};
    if (QFileInfo(sourcePath).absoluteFilePath()
        == QFileInfo(destinationPath).absoluteFilePath()) {
        return {true, destinationPath};
    }

    QFile source(sourcePath);
    QSaveFile destination(destinationPath);
    if (!source.open(QIODevice::ReadOnly)) return {false, source.errorString()};
    if (!destination.open(QIODevice::WriteOnly)) return {false, destination.errorString()};

    constexpr qint64 chunkSize = 1024 * 1024;
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(chunkSize);
        if (chunk.isEmpty() && source.error() != QFile::NoError)
            return {false, source.errorString()};
        if (destination.write(chunk) != chunk.size())
            return {false, destination.errorString()};
    }
    if (!destination.commit()) return {false, destination.errorString()};
    return {true, destinationPath};
}

void PcapPacketCounter::reset()
{
    m_offset = 0;
    m_count = 0;
    m_headerRead = false;
    m_littleEndian = true;
}

quint64 PcapPacketCounter::update(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return m_count;

    if (!m_headerRead) {
        const QByteArray header = file.read(24);
        if (header.size() < 24) return m_count;
        const QByteArray magic = header.left(4).toHex();
        if (magic == QByteArrayLiteral("d4c3b2a1") || magic == QByteArrayLiteral("4d3cb2a1")) {
            m_littleEndian = true;
        } else if (magic == QByteArrayLiteral("a1b2c3d4") || magic == QByteArrayLiteral("a1b23c4d")) {
            m_littleEndian = false;
        } else {
            return m_count;
        }
        m_headerRead = true;
        m_offset = 24;
    }

    while (file.size() - m_offset >= 16) {
        if (!file.seek(m_offset)) break;
        const QByteArray recordHeader = file.read(16);
        if (recordHeader.size() != 16) break;
        const quint32 capturedLength = readUint32(recordHeader.constData() + 8, m_littleEndian);
        if (capturedLength > 64u * 1024u * 1024u) break;
        const qint64 nextOffset = m_offset + 16 + static_cast<qint64>(capturedLength);
        if (file.size() < nextOffset) break;
        m_offset = nextOffset;
        ++m_count;
    }
    return m_count;
}

quint64 PcapPacketCounter::count() const
{
    return m_count;
}

} // namespace NetworkTool::Services
