#pragma once

#include <QStringList>
#include <QSet>
#include <QDir>
#include <QFileInfo>
#include <QFileInfoList>
#include <QFile>
#include <QTextStream>
#include <QProcess>
#include <QHostAddress>
#include <QDebug>
#include <qglobal.h>
#include <thread>
#include <chrono>
#include <vector>
#include <QRegularExpression>
#include <QDateTime>
#include <QSysInfo>
#include <QOperatingSystemVersion>

// Windows 网络枚举依赖 IP Helper API（iphlpapi）；
// NOMINMAX 避免 windows.h 的 min/max 宏与 std::min/max 冲突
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
#include <shellapi.h>
#include <iphlpapi.h>
#else
#include <unistd.h>
#endif

namespace WISCOM::NETWORK
{
    // 结构体定义 ------------------------------------------------------------------
    struct OsInfo {
        QString id;          // debian / ubuntu / kylin
        QString versionId;   // 8 / 20.04 / V3.4
        QString name;        // Debian GNU/Linux / Ubuntu / Kylin OS
    };
    struct NetcardInfo {
        QString ip;
        QStringList ipv4Addresses; // 包含主 IP 与全部辅助 IPv4
        QString netmask;
        QString gateway;
        bool valid = false;
    };
    // endl 结构体定义 -------------------------------------------------------------

#ifdef Q_OS_WIN
    /// Windows：适配器概要信息（FriendlyName 与「网络连接」面板 / netsh 命名一致）
    struct WinAdapterInfo {
        QString name;       // 友好名称（如 "以太网"）
        QString ip;
        QStringList ipv4Addresses;
        QString netmask;
        QString gateway;
        QString mac;
        bool up = false;
        bool valid = false;
    };

    /// 枚举所有非回环、已配置 IPv4 的适配器（GetAdaptersAddresses，各查询函数共用）
    inline QVector<WinAdapterInfo> winAdapters()
    {
        QVector<WinAdapterInfo> result;

        // 防御性上限：正常系统的适配器列表远小于 4MB，超限视为异常直接放弃
        constexpr ULONG kMaxAdapterBuf = 4u * 1024u * 1024u;

        // 1. 查询所需缓冲区大小（首次调用只取尺寸）
        ULONG bufLen = 0;
        ULONG ret = GetAdaptersAddresses(AF_INET, 0, nullptr, nullptr, &bufLen);
        if (ret != ERROR_BUFFER_OVERFLOW || bufLen == 0)
            return result;
        if (bufLen > kMaxAdapterBuf)
            return result;

        // 2. 分配缓冲区并枚举；适配器列表可能在两次调用间变化，
        //    遇到 ERROR_BUFFER_OVERFLOW 时用新大小重试（最多 3 次）
        for (int attempt = 0; attempt < 3; ++attempt) {
            std::vector<char> buffer(static_cast<size_t>(bufLen));
            PIP_ADAPTER_ADDRESSES adapters =
                reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
            ULONG size = bufLen;
            ret = GetAdaptersAddresses(AF_INET, 0, nullptr, adapters, &size);
            if (ret == ERROR_BUFFER_OVERFLOW) {
                bufLen = size;
                if (bufLen == 0 || bufLen > kMaxAdapterBuf)
                    return result;
                continue;   // 扩容后重试
            }
            if (ret != NO_ERROR)
                return result;

            // 3. 遍历链表（每次取节点前校验指针位于缓冲区内，防止异常越界读取）
            const char *bufBegin = buffer.data();
            const char *bufEnd   = bufBegin + bufLen;
            const auto inRange = [bufBegin, bufEnd](const void *p) {
                const char *c = static_cast<const char *>(p);
                return c >= bufBegin && c < bufEnd;
            };

            for (PIP_ADAPTER_ADDRESSES p = adapters; p != nullptr; p = p->Next) {
                if (!inRange(p))
                    break;
                if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
                    continue;

                // 是否至少有一个 IPv4 单播地址
                bool hasIpv4 = false;
                for (PIP_ADAPTER_UNICAST_ADDRESS ua = p->FirstUnicastAddress;
                     ua != nullptr; ua = ua->Next) {
                    if (!inRange(ua) || ua->Address.lpSockaddr == nullptr)
                        break;
                    if (ua->Address.lpSockaddr->sa_family == AF_INET) {
                        hasIpv4 = true;
                        break;
                    }
                }
                // 物理以太网卡即使暂时无 IP 也保留（便于在页面中看到并配置）
                if (!hasIpv4 && p->IfType != IF_TYPE_ETHERNET_CSMACD)
                    continue;

                WinAdapterInfo info;
                info.name = QString::fromWCharArray(p->FriendlyName);
                info.up = (p->OperStatus == IfOperStatusUp);

                // MAC 地址
                QStringList macParts;
                for (DWORD i = 0; i < p->PhysicalAddressLength && i < 6; ++i)
                    macParts << QString::number(p->PhysicalAddress[i], 16).rightJustified(2, '0');
                if (macParts.size() == 6)
                    info.mac = macParts.join(':').toUpper();

                // 一张 Windows 网卡可能同时有主地址、辅助地址和 169.254 自动配置地址。
                // 不能直接取链表第一项，应优先选择状态正常且非自动配置的 IPv4。
                PIP_ADAPTER_UNICAST_ADDRESS selected = nullptr;
                int selectedScore = -1;
                for (PIP_ADAPTER_UNICAST_ADDRESS ua = p->FirstUnicastAddress;
                     ua != nullptr; ua = ua->Next) {
                    if (!inRange(ua) || ua->Address.lpSockaddr == nullptr)
                        break;
                    if (ua->Address.lpSockaddr->sa_family != AF_INET)
                        continue;
                    const auto *candidate = reinterpret_cast<const sockaddr_in *>(
                        ua->Address.lpSockaddr);
                    const quint32 hostIp = ntohl(candidate->sin_addr.s_addr);
                    const QString candidateIp = QHostAddress(hostIp).toString();
                    if (!candidateIp.isEmpty() && !info.ipv4Addresses.contains(candidateIp))
                        info.ipv4Addresses.append(candidateIp);
                    const bool linkLocal = (hostIp & 0xFFFF0000u) == 0xA9FE0000u;
                    int score = 0;
                    if (ua->DadState == IpDadStatePreferred)
                        score += 4;
                    if (!linkLocal)
                        score += 1;
                    if (score > selectedScore) {
                        selected = ua;
                        selectedScore = score;
                    }
                }
                if (selected != nullptr) {
                    const auto *sa = reinterpret_cast<const sockaddr_in *>(
                        selected->Address.lpSockaddr);
                    info.ip = QHostAddress(ntohl(sa->sin_addr.s_addr)).toString();
                    const int cidr = static_cast<int>(selected->OnLinkPrefixLength);
                    const quint32 mask = (cidr <= 0) ? 0 : (~0u << (32 - cidr));
                    info.netmask = QString("%1.%2.%3.%4")
                                       .arg((mask >> 24) & 0xFF)
                                       .arg((mask >> 16) & 0xFF)
                                       .arg((mask >> 8) & 0xFF)
                                       .arg(mask & 0xFF);
                }

                // 默认网关
                if (p->FirstGatewayAddress != nullptr
                    && inRange(p->FirstGatewayAddress)
                    && p->FirstGatewayAddress->Address.lpSockaddr != nullptr
                    && p->FirstGatewayAddress->Address.lpSockaddr->sa_family == AF_INET) {
                    sockaddr_in *ga = reinterpret_cast<sockaddr_in *>(
                        p->FirstGatewayAddress->Address.lpSockaddr);
                    info.gateway = QHostAddress(ntohl(ga->sin_addr.s_addr)).toString();
                }

                info.valid = !info.ip.isEmpty();
                result.append(info);
            }
            break;
        }
        return result;
    }
#endif

    inline OsInfo getOSInfo() {
#ifdef Q_OS_WIN
        // Windows：统一标识为 windows，交由 setNetConfig_Windows 处理
        OsInfo info;
        info.id = "windows";
        const QOperatingSystemVersion version = QOperatingSystemVersion::current();
        info.versionId = QStringLiteral("%1.%2.%3")
                             .arg(version.majorVersion())
                             .arg(version.minorVersion())
                             .arg(version.microVersion());
        info.name = QSysInfo::prettyProductName();
        return info;
#else
        OsInfo info;
        QFile file("/etc/os-release");
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return info;

        QTextStream in(&file);
        while (!in.atEnd()) {
            QString line = in.readLine().trimmed();
            if (line.startsWith("#") || !line.contains("="))
                continue;

            QStringList parts = line.split("=", Qt::KeepEmptyParts);
            QString key = parts[0];
            QString value = parts[1].remove("\"");

            // 归一化：发行版 ID 大小写不保证一致（如 Kylin/KYLIN），统一小写后
            // 再与白名单（kylin/ubuntu/linx 等）比较，避免大小写差异导致误判不支持
            if (key == "ID")
                info.id = value.trimmed().toLower();
            else if (key == "VERSION_ID")
                info.versionId = value;
            else if (key == "NAME")
                info.name = value;
        }
        return info;
#endif
    }

    inline QStringList getAllNetworkCards() {
#ifdef Q_OS_WIN
        QStringList netcards;
        const auto adapters = winAdapters();
        for (const auto &a : adapters)
            netcards << a.name;
        return netcards;
#else
        QStringList netcards;
        QDir dir("/sys/class/net");
        if (!dir.exists())
            return netcards;

        QFileInfoList list = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &info : list) {
            QString name = info.fileName();
            if (name != "lo")
                netcards << name;
        }
        return netcards;
#endif
    }

    inline bool restartInterface(const QString &iface){
        QProcess downProc;
        downProc.start("ifdown", {iface});
        downProc.waitForFinished(10000);
        // 注意：有时 ifdown 返回非0也不影响 ifup，可视情况忽略
        if (downProc.exitCode() != 0) {
            qWarning() << "ifdown exit code:" << downProc.exitCode()
                       << downProc.readAllStandardError().trimmed();
        }

        // 等3秒，确保网卡完全关闭
        std::this_thread::sleep_for(std::chrono::seconds(3));

        QProcess upProc;
        upProc.start("ifup", {iface});
        upProc.waitForFinished(10000);
        if (upProc.exitCode() != 0) {
            qWarning() << "Failed to bring up interface" << iface
                       << upProc.readAllStandardError().trimmed();
            return false;
        }

        qDebug() << "Interface" << iface << "restarted successfully";
        return true;
    }

    inline bool ipExists(const QString &iface, const QString &ip){
        QProcess proc;
        proc.start("ip", {"-4", "-o", "addr", "show", "dev", iface});
        proc.waitForFinished(5000);
        QString out = QString::fromUtf8(proc.readAllStandardOutput());
        // 精确匹配：找 "inet <ip>/" 行，避免 192.168.1.1 误匹配 192.168.1.100
        return out.contains(QRegularExpression(QString("\\binet\\s+%1/").arg(QRegularExpression::escape(ip))));
    }

    inline bool isGatewayMatchIp(const QString &ipStr, const QString &gatewayStr){
        QStringList ipParts = ipStr.split('.');
        QStringList gwParts = gatewayStr.split('.');

        if(ipParts.size() != 4 || gwParts.size() != 4)
            return false;

        // 只比较前三段
        for(int i = 0; i < 3; ++i) {
            if(ipParts[i] != gwParts[i])
                return false;
        }
        return true;
    }

    // 把 CIDR 前缀长度（如 24）转换成点分十进制子网掩码
    inline QString cidrToNetmask(int cidr) {
        if (cidr < 0 || cidr > 32)
            return QString();

        quint32 mask = cidr == 0 ? 0 : (~0u << (32 - cidr));
        return QString("%1.%2.%3.%4")
                .arg((mask >> 24) & 0xFF)
                .arg((mask >> 16) & 0xFF)
                .arg((mask >> 8) & 0xFF)
                .arg(mask & 0xFF);
    }
    // 把点分十进制子网掩码（如 255.255.255.0）转换成 CIDR 前缀长度（如 24）
    inline int netmaskToCidr(const QString &netmask){
        QHostAddress addr;
        if (!addr.setAddress(netmask))
            return -1;

        quint32 mask = addr.toIPv4Address();

        quint32 inv = ~mask;
        if ((inv & (inv + 1)) != 0)
            return -1;

        // 统计 1 的位数（兼容 MSVC / GCC / Clang）
        int count = 0;
        for (quint32 v = mask; v != 0; v >>= 1)
            count += static_cast<int>(v & 1u);
        return count;
    }

    // 提权助手启动参数构造（跨平台纯函数，便于单元测试）--------------------------------

    /// POSIX shell 单引号转义：整体包裹为 '...'，内部单引号替换为 '\''
    /// 保证路径中的空格、$、引号等特殊字符不会被 shell 二次解释
    inline QString shellSingleQuote(const QString &raw)
    {
        QString escaped = raw;
        escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        return QLatin1Char('\'') + escaped + QLatin1Char('\'');
    }

    /// 构造经 pkexec 启动提权助手的完整参数列表：{ /bin/sh, -c, <脚本> }
    ///
    /// 为什么不直接 pkexec <主程序>：
    /// 1. pkexec 只肯执行属主为 root 且位于安全目录中的程序；发布包通常解压在
    ///    用户可写目录（如 /tmp/pmg_xxx/bin），直接执行会在认证后被拒绝
    ///    （exit 127 Not authorized），这正是 Windows 成功而 Ubuntu/Kylin 失败的主因。
    /// 2. pkexec 会把环境重置为最小安全集合，发布启动器导出的 LD_LIBRARY_PATH /
    ///    QT_QPA_PLATFORM_PLUGIN_PATH 全部丢失，即使程序被放行也会因加载不到
    ///    随包 Qt 库而启动失败。
    /// 经 root 属主的 /bin/sh 中转并显式补齐这两个变量即可同时规避上述问题；
    /// 敏感参数全部经临时 JSON 文件传递，命令行仅含路径，无新增攻击面。
    inline QStringList buildPkexecHelperArgs(const QString &appPath,
                                             const QString &modeArg,
                                             const QString &jsonFile)
    {
        const QString binDir = QFileInfo(appPath).absolutePath();
        QString script;
        script += QStringLiteral("export LD_LIBRARY_PATH=%1\n")
                      .arg(shellSingleQuote(binDir));
        // 助手模式使用 QCoreApplication，不加载平台插件；插件路径不存在时该变量无害
        script += QStringLiteral("export QT_QPA_PLATFORM_PLUGIN_PATH=%1\n")
                      .arg(shellSingleQuote(binDir + "/plugins"));
        // exec 让 sh 进程被助手替换，退出码即助手的真实结果（成功 0 / 失败 1）
        script += QStringLiteral("exec %1 %2 %3")
                      .arg(shellSingleQuote(appPath),
                           shellSingleQuote(modeArg),
                           shellSingleQuote(jsonFile));
        return {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script};
    }

    /// 截取错误文本尾部用于弹窗展示：保留最关键的最新输出，超长时加省略号前缀
    inline QString tailOfText(const QString &text, int maxChars)
    {
        const QString trimmed = text.trimmed();
        if (maxChars <= 0 || trimmed.size() <= maxChars)
            return trimmed;
        return QStringLiteral("…") + trimmed.right(maxChars);
    }

    inline NetcardInfo getNetcardInfoByName(const QString &netcard) {
        NetcardInfo info;

#ifdef Q_OS_WIN
        const auto adapters = winAdapters();
        for (const auto &a : adapters) {
            if (a.name == netcard && a.valid) {
                info.ip = a.ip;
                info.ipv4Addresses = a.ipv4Addresses;
                info.netmask = a.netmask;
                info.gateway = a.gateway;
                info.valid = true;
                break;
            }
        }
        return info;
#else

        // 使用通用 ip 命令读取网卡信息，兼容所有 Linux 发行版
        QProcess proc;
        proc.start("ip", QStringList() << "addr" << "show" << "dev" << netcard);
        if (!proc.waitForFinished(3000))
            return info;

        QString output = proc.readAllStandardOutput();
        QRegularExpression reIpv4(
            R"(inet\s+(\d+\.\d+\.\d+\.\d+)/(\d+))");
        QRegularExpression reGateway(
            R"(default\s+via\s+(\d+\.\d+\.\d+\.\d+))");

        // 第一项保持主 IP 兼容语义，同时保留全部主/辅助 IPv4 供严格回读。
        auto ipIt = reIpv4.globalMatch(output);
        while (ipIt.hasNext()) {
            const QRegularExpressionMatch matchIp = ipIt.next();
            const QString address = QHostAddress(matchIp.captured(1)).toString();
            if (!address.isEmpty() && !info.ipv4Addresses.contains(address))
                info.ipv4Addresses.append(address);
            if (info.ip.isEmpty()) {
                info.ip = address;
                info.netmask = cidrToNetmask(matchIp.captured(2).toInt());
            }
        }

        // 读取默认网关（从 route 信息中获取）
        QProcess routeProc;
        routeProc.start("ip", QStringList() << "route" << "show" << "dev" << netcard);
        if (routeProc.waitForFinished(3000)) {
            QString routeOutput = routeProc.readAllStandardOutput();
            QRegularExpressionMatch matchGw = reGateway.match(routeOutput);
            if (matchGw.hasMatch())
                info.gateway = matchGw.captured(1);
        }

        info.valid = !info.ip.isEmpty();
        return info;
#endif
    }

    /// 返回期望地址中尚未出现在网卡上的 IPv4；纯值比较部分便于单元测试。
    inline QStringList missingIpv4Addresses(const QStringList &actual,
                                            const QStringList &expected) {
        QSet<QString> normalizedActual;
        for (const QString &text : actual) {
            QHostAddress address;
            const QString pureIp = text.trimmed().section('/', 0, 0);
            if (address.setAddress(pureIp)
                && address.protocol() == QAbstractSocket::IPv4Protocol)
                normalizedActual.insert(address.toString());
        }
        QStringList missing;
        for (const QString &text : expected) {
            QHostAddress address;
            const QString pureIp = text.trimmed().section('/', 0, 0);
            if (!address.setAddress(pureIp)
                || address.protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            const QString normalized = address.toString();
            if (!normalizedActual.contains(normalized) && !missing.contains(normalized))
                missing.append(normalized);
        }
        return missing;
    }

    /// 回读指定网卡的全部 IPv4，并返回未生效的期望地址。
    inline QStringList missingIpv4Addresses(const QString &netcard,
                                            const QStringList &expected) {
        return missingIpv4Addresses(getNetcardInfoByName(netcard).ipv4Addresses, expected);
    }

    // 返回已配置 IPv4 地址的网卡列表（过滤 lo 及未配置 IP 的虚拟网卡）
    inline QStringList getNetworkCardsWithIp() {
        QStringList netcards;
        for (const QString &name : getAllNetworkCards()) {
            NetcardInfo info = getNetcardInfoByName(name);
            if (info.valid)
                netcards << name;
        }
        return netcards;
    }

    /// 是否为虚拟网卡（VMware/VirtualBox/Hyper-V/Docker/VPN TAP/Windows 自动命名等）
    /// 供“选择物理网卡”类界面过滤；名称带“*”的自动命名适配器（如“本地连接* 1”）也视为虚拟网卡
    inline bool isVirtualNic(const QString &name) {
        const QString n = name.toLower();
        // Windows 自动重命名/虚拟化适配器常带 “*”（如“本地连接* 1”），一律视为虚拟网卡
        if (n.contains(QLatin1Char('*')))
            return true;
        static const QStringList markers = {
            QStringLiteral("vmware"), QStringLiteral("virtualbox"),
            QStringLiteral("virtual"), QStringLiteral("hyper-v"),
            QStringLiteral("loopback"), QStringLiteral("wintun"),
            QStringLiteral("tap-"), QStringLiteral("hamachi"),
            QStringLiteral("zerotier"), QStringLiteral("tailscale"),
            QStringLiteral("nordvpn"), QStringLiteral("docker"),
            QStringLiteral("veth"), QStringLiteral("virbr"),
            QStringLiteral("vboxnet"), QStringLiteral("vmnet"),
            QStringLiteral("br-"), QStringLiteral("vethernet"),
            QStringLiteral("vgate")};
        for (const QString &m : markers)
            if (n.contains(m))
                return true;
        return false;
    }

    /// 网络配置用网卡列表：过滤虚拟网卡，允许网口尚无 IPv4 地址。
    inline QStringList getPhysicalNetworkCards() {
        // 网络配置入口需要包含尚未分配 IPv4 的新增网口。
        QStringList result;
        for (const QString &name : getAllNetworkCards())
            if (!isVirtualNic(name))
                result << name;
        return result;
    }

    /// 仅用于需要现有 IPv4 地址的接口选择。
    inline QStringList getPhysicalNetworkCardsWithIp() {
        QStringList result;
        for (const QString &name : getNetworkCardsWithIp())
            if (!isVirtualNic(name))
                result << name;
        return result;
    }

    inline QString getNetcardMacAddress(const QString &netcard) {
#ifdef Q_OS_WIN
        const auto adapters = winAdapters();
        for (const auto &a : adapters)
            if (a.name == netcard && !a.mac.isEmpty())
                return a.mac;
        return QStringLiteral("未知");
#else
        QFile file(QStringLiteral("/sys/class/net/%1/address").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return QStringLiteral("未知");
        QString mac = QString::fromUtf8(file.readAll()).trimmed();
        return mac.isEmpty() ? QStringLiteral("未知") : mac;
#endif
    }

    inline QString getNetcardSpeed(const QString &netcard) {
#ifdef Q_OS_WIN
        Q_UNUSED(netcard);
        // 速率查询依赖 GetIfEntry2，页面暂无展示需求，统一返回“未知”
        return QStringLiteral("未知");
#else
        QFile file(QStringLiteral("/sys/class/net/%1/speed").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return QStringLiteral("未知");
        QString speed = QString::fromUtf8(file.readAll()).trimmed();
        if (speed.isEmpty())
            return QStringLiteral("未知");
        return speed + QStringLiteral(" Mbps");
#endif
    }

    inline qint64 getNetcardTxBytes(const QString &netcard) {
#ifdef Q_OS_WIN
        Q_UNUSED(netcard);
        return 0;
#else
        QFile file(QStringLiteral("/sys/class/net/%1/statistics/tx_bytes").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return 0;
        bool ok = false;
        qint64 value = QString::fromUtf8(file.readAll()).trimmed().toLongLong(&ok);
        return ok ? value : 0;
#endif
    }

    inline qint64 getNetcardRxBytes(const QString &netcard) {
#ifdef Q_OS_WIN
        Q_UNUSED(netcard);
        return 0;
#else
        QFile file(QStringLiteral("/sys/class/net/%1/statistics/rx_bytes").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return 0;
        bool ok = false;
        qint64 value = QString::fromUtf8(file.readAll()).trimmed().toLongLong(&ok);
        return ok ? value : 0;
#endif
    }

    inline bool isNetcardUp(const QString &netcard) {
#ifdef Q_OS_WIN
        const auto adapters = winAdapters();
        for (const auto &a : adapters)
            if (a.name == netcard)
                return a.up;
        return false;
#else
        QFile file(QStringLiteral("/sys/class/net/%1/operstate").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return false;
        QString state = QString::fromUtf8(file.readAll()).trimmed();
        return state == QLatin1String("up");
#endif
    }

    // nmcli中根据网卡名获取实际的连接名称
    inline QString getNmConnectionName(const QString &iface){
        QProcess proc;

        // 优先找活动连接
        proc.start("nmcli", {"-t", "-f", "NAME,DEVICE", "connection", "show", "--active"});
        proc.waitForFinished();
        QString out = proc.readAllStandardOutput();
        for (const QString &line : out.split('\n')) {
            QStringList parts = line.split(':');
            if (parts.size() == 2 && parts[1] == iface)
                return parts[0];
        }

        // 再找所有连接
        proc.start("nmcli", {"-t", "-f", "NAME,DEVICE", "connection", "show"});
        proc.waitForFinished();
        out = proc.readAllStandardOutput();
        for (const QString &line : out.split('\n')) {
            QStringList parts = line.split(':');
            if (parts.size() == 2 && parts[1] == iface)
                return parts[0];
        }

        return QString();
    }


    // Linx 6.0.80网络设置 --------------------------------------------------------------
    inline bool updateInterfacesFile(const QString &iface, const QString &newConfig)
    {
        QString filename = "/etc/network/interfaces";

        QFile file(filename);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return false;
        }

        QString content = file.readAll();
        file.close();

        // 删除旧的 iface 配置块
        QRegularExpression blockRegex(
            QString(R"(auto\s+%1\s+[\s\S]*?(?=(\nauto\s+\w+)|\Z))")
            .arg(iface)
        );

        content.replace(blockRegex, "");
        // 清理可能产生的多余空行
        content.replace(QRegularExpression("\n{3,}"), "\n\n");

        // 写回文件
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            return false;
        }

        QTextStream out(&file);
        out << content.trimmed() << "\n\n";
        out << newConfig;

        file.close();
        return true;
    }

    inline bool setNetConfig_Linx(const QString &netcard,
                               const QStringList &ips,
                               const QString &netmask,
                               const QString &gateway = "")
    {
        if (ips.isEmpty())
            return false;

        QString config;

        config += "# network interface config\n";

        config += QString("auto %1\n").arg(netcard);
        config += QString("iface %1 inet static\n").arg(netcard);
        config += QString("    address %1\n").arg(ips.first());
        config += QString("    netmask %1\n").arg(netmask);

        if (!gateway.isEmpty()) {
            if (isGatewayMatchIp(ips.first(), gateway))
                config += QString("    gateway %1\n").arg(gateway);
        }

        config += "\n";

        for (int i = 1; i < ips.size(); ++i) {
            QString alias = QString("%1:%2").arg(netcard).arg(i);

            config += QString("auto %1\n").arg(alias);
            config += QString("iface %1 inet static\n").arg(alias);
            config += QString("    address %1\n").arg(ips[i]);
            config += QString("    netmask %1\n\n").arg(netmask);
        }

        return updateInterfacesFile(netcard, config) &&
            restartInterface(netcard);
    }

    inline bool setDHCPDebian8(const QString &iface) {
        QString filename = "/etc/network/interfaces";
        QFile file(filename);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            qWarning() << "Cannot open interfaces file for writing";
            return false;
        }

        QTextStream out(&file);
        out << "# loopback interface\n";
        out << "auto lo\n";
        out << "iface lo inet loopback\n\n";

        // 写 DHCP
        out << QString("auto %1\n").arg(iface);
        out << QString("iface %1 inet dhcp\n").arg(iface);
        out << "\n";

        file.close();
        return restartInterface(iface);
    }

    // 银河麒麟 V10 网络设置 --------------------------------------------------------------
    inline bool setNetConfig_Kylin(const QString &netcard, const QStringList &ips, const QString &netmask, const QString &gateway, QString *errorMsg) {
        auto fail = [&](const QString &msg) {
            if (errorMsg) *errorMsg = msg;
            qWarning() << msg;
            return false;
        };

        if (ips.isEmpty()) return fail("IP 列表为空");

        int cidr = netmaskToCidr(netmask);
        if (cidr <= 0) return fail("子网掩码不合法");

        QString conn = getNmConnectionName(netcard);
        if (conn.isEmpty()) {
            // 全新或未纳管的网卡可能没有任何 NM 连接配置：先自动创建一个以太网
            // 连接（对齐 Ubuntu 路径行为），避免“未找到 NM 连接”直接整体失败
            conn = netcard + "-pmg";
            QProcess addProc;
            addProc.start("nmcli", {"connection", "add", "type", "ethernet",
                                    "con-name", conn, "ifname", netcard});
            if (!addProc.waitForFinished(10000) || addProc.exitCode() != 0)
                return fail("未找到 NM 连接且自动创建失败: "
                            + QString::fromUtf8(addProc.readAllStandardError().trimmed()));
        }

        QProcess proc;
        // proc.start("rm", QStringList() << "-rf" << "/var/lib/NetworkManager/*");
        // if(!proc.waitForFinished()) {
        //     qDebug() << "Failed to remove NetworkManager cache";
        //     return false;
        // }

        auto runNmcli = [&](const QStringList &args) -> bool {
            proc.start("nmcli", args);
            if (!proc.waitForFinished(10000)) return fail("nmcli 执行超时");
            if (proc.exitCode() != 0)
                return fail(proc.readAllStandardError().trimmed());
            return true;
        };

        // 设置主 IP
        // 组主 IP
        QString mainAddr = ips.first().trimmed() + "/" + QString::number(cidr);
        QString gw = gateway.trimmed();   // 可以是空字符串
        if(!isGatewayMatchIp(ips.first().trimmed(), gw))
            gw = "";

        // 一次性设置 method + address + gateway（关键）
        if (!runNmcli({
                "connection", "modify", conn,
                "ipv4.method", "manual",
                "ipv4.addresses", mainAddr,
                "ipv4.gateway", gw
            }))
            return false;

        // 设置网关（空字符串也可以）
        if (!runNmcli({"connection", "modify", conn, "ipv4.gateway", gw}))
            return false;

        // 重启连接：down 尽力而为——设备本就未激活/未纳管时 nmcli 返回非零，
        // 不应中断整体流程；up 才是设置生效的必要条件
        runNmcli({"connection", "down", conn});
        if (!runNmcli({"connection", "up", conn})) return false;

        // 添加 secondary IP
        for (int i = 1; i < ips.size(); ++i) {
            QString ipStr = ips[i].trimmed();
            if (ipExists(netcard, ipStr)) continue; // 已存在跳过
            QString addr = ipStr + "/" + QString::number(cidr);
            QProcess ipProc;
            ipProc.start("ip", {"addr", "add", addr, "dev", netcard});
            ipProc.waitForFinished(10000);
            if (ipProc.exitCode() != 0)
                return fail("添加 secondary IP 失败: " + addr + " - " + ipProc.readAllStandardError().trimmed());
        }

        return true;
    }

    inline bool setDHCPKylinV10(const QString &netcard){
        QString conn = getNmConnectionName(netcard);
        if (conn.isEmpty())
            return false;

        QProcess proc;
        auto runNmcli = [&](const QStringList &args) -> bool {
            proc.start("nmcli", args);
            if (!proc.waitForFinished(10000))
                return false;
            if (proc.exitCode() != 0) {
                qWarning() << proc.readAllStandardError().trimmed();
                return false;
            }
            return true;
        };

        // 切换为 DHCP
        if (!runNmcli({"connection", "modify", conn,
                    "ipv4.method", "auto"}))
            return false;

        // 清空静态配置（关键）
        if (!runNmcli({"connection", "modify", conn, "ipv4.addresses", ""}))
            return false;

        if (!runNmcli({"connection", "modify", conn, "ipv4.gateway", ""}))
            return false;

        // 重启连接
        if (!runNmcli({"connection", "down", conn}))
            return false;

        if (!runNmcli({"connection", "up", conn}))
            return false;

        return true;
    }


    // Ubuntu 网络设置（支持 20.04+，优先用 nmcli，回退到 netplan）------------------
    inline QStringList findNetplanFiles() {
        QDir dir("/etc/netplan");
        QStringList filters;
        filters << "*.yaml" << "*.yml";
        QStringList files = dir.entryList(filters, QDir::Files, QDir::Name);
        // 按名称排序，优先用第一个
        QStringList result;
        for (const auto &f : files)
            result << dir.absoluteFilePath(f);
        return result;
    }

    /// 从已有 netplan 文件中读取 renderer（默认 NetworkManager）
    inline QString detectNetplanRenderer(const QString &netplanFile) {
        QFile f(netplanFile);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            return "NetworkManager";
        QString content = QString::fromUtf8(f.readAll());
        // 匹配 "renderer: xxx"（顶层或缩进均可）
        QRegularExpression re("^\\s*renderer:\\s*(\\S+)", QRegularExpression::MultilineOption);
        auto match = re.match(content);
        if (match.hasMatch())
            return match.captured(1).trimmed();
        return "NetworkManager";
    }

    inline bool setNetConfig_Ubuntu(const QString &netcard, const QString &ip, const QString &netmask, const QString &gateway) {
        // 1. 掩码转 CIDR
        int cidr = netmaskToCidr(netmask);
        if (cidr <= 0) {
            qWarning() << "Invalid netmask:" << netmask;
            return false;
        }

        // 2. 优先尝试 nmcli（Ubuntu 20.04+ 默认使用 NetworkManager）
        bool hasNmcli = QProcess::execute("nmcli", {"--version"}) == 0;

        if (hasNmcli) {
            qDebug() << "Using nmcli to configure" << netcard;

            // 查找对应的 NetworkManager 连接名
            QProcess listProc;
            listProc.start("nmcli", {"-t", "-f", "NAME,DEVICE", "connection", "show"});
            listProc.waitForFinished(5000);
            QString connName;
            QString listOut = QString::fromUtf8(listProc.readAllStandardOutput());
            for (const QString &line : listOut.split('\n', Qt::SkipEmptyParts)) {
                QStringList parts = line.split(':');
                if (parts.size() >= 2 && parts.last().trimmed() == netcard) {
                    connName = parts.first().trimmed();
                    break;
                }
            }

            if (connName.isEmpty()) {
                // 没找到已有连接，创建一个新的
                connName = netcard + "-static";
                QProcess addProc;
                addProc.start("nmcli", {"connection", "add", "type", "ethernet",
                                         "con-name", connName, "ifname", netcard});
                addProc.waitForFinished(5000);
                if (addProc.exitCode() != 0) {
                    qWarning() << "nmcli connection add failed:" << addProc.readAllStandardError().trimmed();
                    // 回退到 netplan
                    goto try_netplan;
                }
            }

            // 关闭 DHCP
            QProcess::execute("nmcli", {"connection", "modify", connName, "ipv4.method", "manual"});

            // 设置 IP + CIDR
            QString addr = ip + "/" + QString::number(cidr);
            QProcess::execute("nmcli", {"connection", "modify", connName, "ipv4.addresses", addr});

            // 设置网关
            if (!gateway.trimmed().isEmpty())
                QProcess::execute("nmcli", {"connection", "modify", connName, "ipv4.gateway", gateway.trimmed()});

            // 激活连接
            QProcess upProc;
            upProc.start("nmcli", {"connection", "up", connName});
            upProc.waitForFinished(15000);

            if (upProc.exitCode() == 0) {
                qDebug() << "nmcli: connection" << connName << "activated on" << netcard;
                return true;
            } else {
                qWarning() << "nmcli connection up failed:" << upProc.readAllStandardError().trimmed();
                // 回退到 netplan
            }
        }

try_netplan:
        // 3. 回退：netplan 方式
        {
            QStringList existingFiles = findNetplanFiles();
            QString netplanFile;
            if (!existingFiles.isEmpty()) {
                netplanFile = existingFiles.first();
                qDebug() << "Using existing netplan file:" << netplanFile;
            } else {
                netplanFile = "/etc/netplan/01-netcfg.yaml";
            }

            // 检测已有 renderer（保留原配置的 renderer）
            QString renderer = detectNetplanRenderer(netplanFile);

            // 生成 YAML 内容
            QString content;
            QString indent = "  ";
            content += "network:\n";
            content += indent + "version: 2\n";
            content += indent + "renderer: " + renderer + "\n";
            content += indent + "ethernets:\n";
            content += indent + indent + netcard + ":\n";
            content += indent + indent + indent + "dhcp4: no\n";
            content += indent + indent + indent + "addresses:\n";
            content += indent + indent + indent + indent + "- " + ip + "/" + QString::number(cidr) + "\n";

            if (!gateway.trimmed().isEmpty()) {
                content += indent + indent + indent + "routes:\n";
                content += indent + indent + indent + indent + "- to: default\n";
                content += indent + indent + indent + indent + "  via: " + gateway.trimmed() + "\n";
            }

            // 4. 备份原文件
            if (QFile::exists(netplanFile)) {
                QString bakFile = netplanFile + ".bak." + QDateTime::currentDateTime().toString("yyyyMMddHHmmss");
                QFile::copy(netplanFile, bakFile);
                qDebug() << "Backed up" << netplanFile << "to" << bakFile;
            }

            // 5. 写入文件
            QFile file(netplanFile);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
                qWarning() << "Cannot open netplan file for writing:" << netplanFile;
                return false;
            }

            QTextStream out(&file);
            out << content;
            file.close();

            // 6. 设置文件权限（netplan 要求 600）
            file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);

            // 7. 应用 netplan
            QProcess proc;
            proc.start("netplan", QStringList() << "apply");
            proc.waitForFinished(30000);

            if (proc.exitCode() != 0) {
                QString err = proc.readAllStandardError().trimmed();
                qWarning() << "Failed to apply netplan:" << err;
                return false;
            }
        }

        qDebug() << "Network configured successfully for" << netcard;
        return true;
    }

    // ---- DHCP 设置（按 OS 分发）------------------------------------------------------

    /// Ubuntu DHCP 设置（优先 nmcli，回退 netplan）
    inline bool setDHCPUbuntu(const QString &netcard) {
        // 1. 优先 nmcli（Ubuntu Desktop 默认使用 NetworkManager）
        bool hasNmcli = QProcess::execute("nmcli", {"--version"}) == 0;
        if (hasNmcli) {
            // 查找 netcard 对应的 NetworkManager 连接名
            QProcess listProc;
            listProc.start("nmcli", {"-t", "-f", "NAME,DEVICE", "connection", "show"});
            listProc.waitForFinished(5000);
            QString connName;
            QString listOut = QString::fromUtf8(listProc.readAllStandardOutput());
            for (const QString &line : listOut.split('\n', Qt::SkipEmptyParts)) {
                QStringList parts = line.split(':');
                if (parts.size() >= 2 && parts.last().trimmed() == netcard) {
                    connName = parts.first().trimmed();
                    break;
                }
            }

            if (connName.isEmpty()) {
                qWarning() << "No NM connection found for" << netcard;
                return false;
            }

            // 将连接改为 DHCP（auto）
            QProcess modProc;
            modProc.start("nmcli", {"connection", "modify", connName,
                                     "ipv4.method", "auto",
                                     "ipv4.addresses", "",
                                     "ipv4.gateway", ""});
            modProc.waitForFinished(10000);
            if (modProc.exitCode() != 0) {
                qWarning() << "nmcli modify DHCP failed:" << modProc.readAllStandardError().trimmed();
                return false;
            }

            // 重启连接
            QProcess downProc;
            downProc.start("nmcli", {"connection", "down", connName});
            downProc.waitForFinished(10000);

            QProcess upProc;
            upProc.start("nmcli", {"connection", "up", connName});
            upProc.waitForFinished(15000);
            if (upProc.exitCode() != 0) {
                qWarning() << "nmcli connection up failed:" << upProc.readAllStandardError().trimmed();
                return false;
            }

            qDebug() << "DHCP set via nmcli for" << netcard;
            return true;
        }

        // 2. 回退 netplan（保留其他接口的现有配置）
        QStringList existingFiles = findNetplanFiles();
        QString netplanFile;
        if (!existingFiles.isEmpty()) {
            netplanFile = existingFiles.first();
        } else {
            netplanFile = "/etc/netplan/01-netcfg.yaml";
        }

        // 读取原配置，仅替换目标网卡为 DHCP，保留其他接口
        QString origContent;
        QFile existingFile(netplanFile);
        if (existingFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            origContent = QString::fromUtf8(existingFile.readAll());
            existingFile.close();
        }

        // 备份原文件
        if (QFile::exists(netplanFile)) {
            QString bakFile = netplanFile + ".bak." + QDateTime::currentDateTime().toString("yyyyMMddHHmmss");
            QFile::copy(netplanFile, bakFile);
        }

        // 从原内容中检测 renderer
        QString renderer = "networkd";
        if (!origContent.isEmpty())
            renderer = detectNetplanRenderer(netplanFile);

        QString indent = "  ";
        QString dhcpBlock;
        dhcpBlock += indent + indent + netcard + ":\n";
        dhcpBlock += indent + indent + indent + "dhcp4: true\n";

        QString content;
        if (origContent.isEmpty()) {
            // 无原文件，新建
            content += "network:\n";
            content += indent + "version: 2\n";
            content += indent + "renderer: " + renderer + "\n";
            content += indent + "ethernets:\n";
            content += dhcpBlock;
        } else {
            // 用原内容，但将当前网卡替换为 DHCP 配置
            content = origContent;

            // 按行扫描，找到网卡段起始和结束行
            QStringList lines = content.split('\n');
            int startLine = -1, endLine = lines.size();
            QRegularExpression netcardRe(
                QString("^%1%1%2:").arg(QRegularExpression::escape(indent))
                                   .arg(QRegularExpression::escape(netcard)));

            for (int i = 0; i < lines.size(); ++i) {
                if (netcardRe.match(lines[i]).hasMatch()) {
                    startLine = i;
                    for (int j = i + 1; j < lines.size(); ++j) {
                        QString t = lines[j].trimmed();
                        if (t.isEmpty()) continue;
                        // 顶级键（缩进为0）或新网卡段（缩进==indent长度）
                        if (!lines[j].startsWith(' ')) {
                            endLine = j;
                            break;
                        }
                    }
                    break;
                }
            }

            if (startLine >= 0) {
                // 替换网卡段
                lines.erase(lines.begin() + startLine, lines.begin() + endLine);
                QString is = QString(indent.length() * 2, ' ');
                lines.insert(lines.begin() + startLine,
                             is + netcard + ":");
                lines.insert(lines.begin() + startLine + 1,
                             is + indent + "dhcp4: true");
                content = lines.join('\n');
            } else {
                // 原文件没有该网卡，在 ethernets: 后插入
                QRegularExpression ethernetsRe(
                    QString("^(%1ethernets:)").arg(QRegularExpression::escape(indent)),
                    QRegularExpression::MultilineOption);
                content.replace(ethernetsRe, "\\1\n" + dhcpBlock);
            }
        }

        QFile file(netplanFile);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            qWarning() << "Cannot open netplan file for writing:" << netplanFile;
            return false;
        }
        QTextStream out(&file);
        out << content;
        file.close();
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);

        QProcess proc;
        proc.start("netplan", QStringList() << "apply");
        proc.waitForFinished(30000);
        if (proc.exitCode() != 0) {
            qWarning() << "Failed to apply netplan DHCP:" << proc.readAllStandardError().trimmed();
            return false;
        }
        return true;
    }

    /// 通用 DHCP 设置（按 OS 分发）
    inline bool setDHCPNetcard(const QString &netcard, const QString &osId) {
        if (osId == "kylin" || osId == "kylin-v10") {
            return setDHCPKylinV10(netcard);
        } else if (osId == "ubuntu") {
            return setDHCPUbuntu(netcard);
        } else if (osId == "linx") {
            return setDHCPDebian8(netcard);
        }
        qWarning() << "Unknown OS for DHCP:" << osId;
        return false;
    }

    /// 为指定网卡批量添加 IED IP（61850 间隔层设备模拟）
    /// 需要 root 权限（在 pkexec 上下文中调用）
    inline bool addIedIPs(const QString &netcard, const QStringList &iedIPs,
                          QString *errorMsg = nullptr, const QString &netmask = QString()) {
        if (iedIPs.isEmpty()) return true;

#ifdef Q_OS_WIN
        // Windows：netsh 添加辅助静态 IP（需管理员权限）
        for (const QString &ip : iedIPs) {
            const QString trimmed = ip.trimmed();
            if (trimmed.isEmpty()) continue;
            const QString pureIP = trimmed.contains('/') ? trimmed.section('/', 0, 0) : trimmed;
            if (pureIP.isEmpty()) continue;

            // 查询该接口的全部 IPv4；WinAdapterInfo 只保留一个地址，不能用于副 IP 去重。
            QProcess showProc;
            showProc.start("netsh", {"interface", "ipv4", "show", "addresses",
                                      "name=" + netcard});
            showProc.waitForFinished(5000);
            const QString addressList = QString::fromLocal8Bit(showProc.readAllStandardOutput());
            const bool exists = addressList.contains(
                QRegularExpression(QString("(^|\\D)%1(\\D|$)")
                    .arg(QRegularExpression::escape(pureIP))));

            if (exists) {
                // 修复旧版本已添加但 SkipAsSource=false 的 IED 地址。
                QString escapedCard = netcard;
                escapedCard.replace('\'', "''");
                QProcess fixProc;
                const QString command = QString(
                    "Set-NetIPAddress -InterfaceAlias '%1' -IPAddress '%2' "
                    "-SkipAsSource $true -ErrorAction Stop")
                        .arg(escapedCard, pureIP);
                fixProc.start("powershell.exe",
                              {"-NoProfile", "-NonInteractive", "-Command", command});
                if (!fixProc.waitForFinished(15000) || fixProc.exitCode() != 0) {
                    QString err = QString::fromLocal8Bit(fixProc.readAllStandardError()).trimmed();
                    if (errorMsg)
                        *errorMsg = QString("修正辅助 IP %1 的源地址属性失败：%2")
                                        .arg(pureIP, err);
                    return false;
                }
                continue;
            }

            QProcess proc;
            // IED 地址只是服务端监听用的辅助地址，必须禁止参与系统源地址选择。
            // 否则 Windows 可能把最后添加的 IED IP 提升为首选地址，看起来像覆盖了主 IP。
            proc.start("netsh", {"interface", "ipv4", "add", "address",
                                 "name=" + netcard, "address=" + pureIP,
                                 "mask=255.255.255.0", "skipassource=true"});
            if (!proc.waitForFinished(15000)) {
                if (errorMsg) *errorMsg = QString("netsh 执行超时：%1").arg(pureIP);
                return false;
            }
            if (proc.exitCode() != 0) {
                QString err = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
                if (err.isEmpty())
                    err = QString::fromLocal8Bit(proc.readAllStandardOutput()).trimmed();
                if (errorMsg) *errorMsg = QString("添加辅助 IP %1 失败：%2").arg(pureIP, err);
                return false;
            }
            qDebug() << "Added IED IP" << pureIP << "to" << netcard;
        }
        return true;
#else
        // 将界面掩码换算为连续 CIDR 前缀，IED 副 IP与主 IP使用相同网段。
        int prefixLength = 24;
        if (!netmask.trimmed().isEmpty()) {
            bool maskOk = false;
            const quint32 maskValue = QHostAddress(netmask.trimmed()).toIPv4Address(&maskOk);
            bool zeroSeen = false;
            prefixLength = 0;
            for (int bit = 31; maskOk && bit >= 0; --bit) {
                const bool one = (maskValue & (quint32(1) << bit)) != 0;
                if (one && zeroSeen)
                    maskOk = false;
                else if (one)
                    ++prefixLength;
                else
                    zeroSeen = true;
            }
            if (!maskOk) {
                if (errorMsg) *errorMsg = QString("无效的子网掩码：%1").arg(netmask);
                return false;
            }
        }

        // 仅清理带本程序 label 的旧 IED 地址，取消勾选后不会残留，
        // 也不会误删管理员手工配置的其他副 IP。
    const QString managedLabel = netcard + ":pmg";
    // Linux 地址标签受 IFNAMSIZ（含结尾零字符）限制。显式失败比静默把
    // IED 地址加成普通地址更安全，否则后续无法可靠区分并清理受管副 IP。
    if (managedLabel.toUtf8().size() > 15) {
        if (errorMsg) {
            *errorMsg = QString("网卡名过长，无法创建61850副IP标签: %1")
                            .arg(netcard);
        }
        return false;
    }
        QProcess managedShow;
        managedShow.start("ip", {"-4", "-o", "addr", "show", "dev", netcard});
        managedShow.waitForFinished(5000);
        const QString beforeCleanup = QString::fromUtf8(managedShow.readAllStandardOutput());
        const QRegularExpression managedRx(
            QString("\\binet\\s+([^\\s]+).*\\s%1(?:\\s|$)")
                .arg(QRegularExpression::escape(managedLabel)));
        auto managedIt = managedRx.globalMatch(beforeCleanup);
        while (managedIt.hasNext()) {
            const QString address = managedIt.next().captured(1);
            QProcess delProc;
            delProc.start("ip", {"addr", "del", address, "dev", netcard});
            if (!delProc.waitForFinished(5000) || delProc.exitCode() != 0) {
                if (errorMsg)
                    *errorMsg = QString("清理旧 IED 副 IP %1 失败：%2")
                                    .arg(address, QString::fromUtf8(
                                         delProc.readAllStandardError()).trimmed());
                return false;
            }
        }

        // 获取网卡当前已有 IP，避免与主 IP或手工地址重复添加。
        QProcess ipShow;
        ipShow.start("ip", {"-4", "-o", "addr", "show", "dev", netcard});
        ipShow.waitForFinished(5000);
        QString existing = QString::fromUtf8(ipShow.readAllStandardOutput());

        QStringList added;
        for (const QString &ip : iedIPs) {
            const QString pureIP = ip.trimmed().section('/', 0, 0);
            if (pureIP.isEmpty()) continue;
            bool ipOk = false;
            QHostAddress(pureIP).toIPv4Address(&ipOk);
            if (!ipOk) {
                if (errorMsg) *errorMsg = QString("无效的 IED IP：%1").arg(ip);
                return false;
            }
            const QString trimmed = QString("%1/%2").arg(pureIP).arg(prefixLength);

            // 检查是否已存在（精确匹配：找 "inet <ip>/" 行）
            if (existing.contains(QRegularExpression(QString("\\binet\\s+%1/").arg(QRegularExpression::escape(pureIP))))) {
                qDebug() << "IP already exists on" << netcard << ":" << pureIP;
                continue;
            }

            // 用 ip addr add 添加（需要 root）
            QProcess addProc;
            addProc.start("ip", {"addr", "add", trimmed, "dev", netcard,
                                  "label", managedLabel});
            addProc.waitForFinished(5000);
            if (addProc.exitCode() != 0) {
                QString err = addProc.readAllStandardError().trimmed();
                qWarning() << "Failed to add IP" << trimmed << "to" << netcard << ":" << err;
                if (errorMsg) *errorMsg = err;
                return false;
            }

            added << pureIP;
            qDebug() << "Added IP" << trimmed << "to" << netcard;
        }

        if (!added.isEmpty())
            qDebug() << "Total" << added.size() << "IED IPs added to" << netcard;

        // 回读验证全部勾选地址，失败时禁止启动 61850 服务。
        QProcess verifyProc;
        verifyProc.start("ip", {"-4", "-o", "addr", "show", "dev", netcard});
        verifyProc.waitForFinished(5000);
        const QString verified = QString::fromUtf8(verifyProc.readAllStandardOutput());
        for (const QString &ip : iedIPs) {
            const QString pureIP = ip.trimmed().section('/', 0, 0);
            const QRegularExpression expected(
                QString("\\binet\\s+%1/%2\\b")
                    .arg(QRegularExpression::escape(pureIP))
                    .arg(prefixLength));
            if (!verified.contains(expected)) {
                if (errorMsg)
                    *errorMsg = QString("IED 副 IP %1 配置后回读验证失败").arg(pureIP);
                return false;
            }
        }

        return true;
#endif
    }

    /// Windows：通过 netsh 设置静态 IP（需管理员权限，错误信息经 errorMsg 返回）
    inline bool setNetConfig_Windows(const QString &netcard, const QString &ip,
                                     const QString &netmask, const QString &gateway,
                                     QString *errorMsg = nullptr)
    {
        QStringList args = {"interface", "ip", "set", "address",
                            "name=" + netcard, "source=static",
                            "addr=" + ip.trimmed(), "mask=" + netmask.trimmed()};
        if (gateway.trimmed().isEmpty())
            args << "gateway=none";
        else
            args << ("gateway=" + gateway.trimmed());

        QProcess proc;
        proc.start("netsh", args);
        if (!proc.waitForFinished(20000)) {
            if (errorMsg) *errorMsg = "netsh 执行超时";
            return false;
        }
        if (proc.exitCode() != 0) {
            QString err = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
            if (err.isEmpty())
                err = QString::fromLocal8Bit(proc.readAllStandardOutput()).trimmed();
            if (errorMsg) *errorMsg = err.isEmpty() ? "netsh 设置失败" : err;
            return false;
        }
        return true;
    }

    /// 当前进程是否具备修改网络的权限（root / Windows 管理员）
    inline bool isRoot() {
#ifdef Q_OS_WIN
        // IsUserAnAdmin 依赖 shellapi 且声明随 SDK 版本有差异，改用 TokenElevation 判断
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            return false;
        TOKEN_ELEVATION elev{};
        DWORD size = 0;
        const bool admin = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &size)
                           && elev.TokenIsElevated != 0;
        CloseHandle(token);
        return admin;
#else
        return ::geteuid() == 0;
#endif
    }
}
