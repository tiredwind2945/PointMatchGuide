#pragma once

#include <QStringList>
#include <QDir>
#include <QFileInfoList>
#include <QFile>
#include <QTextStream>
#include <QProcess>
#include <QHostAddress>
#include <QDebug>
#include <qglobal.h>
#include <thread>
#include <chrono>
#include <QRegularExpression>
#include <QDateTime>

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
        QString netmask;
        QString gateway;
        bool valid = false;
    };
    // endl 结构体定义 -------------------------------------------------------------

    inline OsInfo getOSInfo() {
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

            if (key == "ID")
                info.id = value;
            else if (key == "VERSION_ID")
                info.versionId = value;
            else if (key == "NAME")
                info.name = value;
        }
        return info;
    }

    inline QStringList getAllNetworkCards() {
        QStringList netcards;
#ifdef Q_OS_LINUX
        QDir dir("/sys/class/net");
        if (!dir.exists())
            return netcards;

        QFileInfoList list = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &info : list) {
            QString name = info.fileName();
            if (name != "lo")
                netcards << name;
        }
#endif
        return netcards;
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
        proc.start("ip", {"addr", "show", "dev", iface});
        proc.waitForFinished();
        QString out = proc.readAllStandardOutput();
        return out.contains(ip);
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

        return __builtin_popcount(mask); // GCC / Clang
    }
   
    inline NetcardInfo getNetcardInfoByName(const QString &netcard) {
        NetcardInfo info;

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

        // 读取第一个 IPv4 地址
        QRegularExpressionMatch matchIp = reIpv4.match(output);
        if (matchIp.hasMatch()) {
            info.ip = matchIp.captured(1);
            info.netmask = cidrToNetmask(matchIp.captured(2).toInt());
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
    }

    inline QString getNetcardMacAddress(const QString &netcard) {
        QFile file(QStringLiteral("/sys/class/net/%1/address").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return QStringLiteral("未知");
        QString mac = QString::fromUtf8(file.readAll()).trimmed();
        return mac.isEmpty() ? QStringLiteral("未知") : mac;
    }

    inline QString getNetcardSpeed(const QString &netcard) {
        QFile file(QStringLiteral("/sys/class/net/%1/speed").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return QStringLiteral("未知");
        QString speed = QString::fromUtf8(file.readAll()).trimmed();
        if (speed.isEmpty())
            return QStringLiteral("未知");
        return speed + QStringLiteral(" Mbps");
    }

    inline qint64 getNetcardTxBytes(const QString &netcard) {
        QFile file(QStringLiteral("/sys/class/net/%1/statistics/tx_bytes").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return 0;
        bool ok = false;
        qint64 value = QString::fromUtf8(file.readAll()).trimmed().toLongLong(&ok);
        return ok ? value : 0;
    }

    inline qint64 getNetcardRxBytes(const QString &netcard) {
        QFile file(QStringLiteral("/sys/class/net/%1/statistics/rx_bytes").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return 0;
        bool ok = false;
        qint64 value = QString::fromUtf8(file.readAll()).trimmed().toLongLong(&ok);
        return ok ? value : 0;
    }

    inline bool isNetcardUp(const QString &netcard) {
        QFile file(QStringLiteral("/sys/class/net/%1/operstate").arg(netcard));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return false;
        QString state = QString::fromUtf8(file.readAll()).trimmed();
        return state == QLatin1String("up");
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
        if (conn.isEmpty()) return fail("未找到 NM 连接对应网卡");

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

        // 重启连接
        if (!runNmcli({"connection", "down", conn})) return false;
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

    /// 为指定网卡批量添加 IED IP（61850 间隔层设备模拟）
    inline bool addIedIPs(const QString &netcard, const QStringList &iedIPs, QString *errorMsg = nullptr) {
        if (iedIPs.isEmpty()) return true;

        // 查找网卡对应的 NetworkManager 连接名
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
            // 创建新连接
            connName = netcard + "-61850";
            QProcess addProc;
            addProc.start("nmcli", {"connection", "add", "type", "ethernet",
                                     "con-name", connName, "ifname", netcard});
            addProc.waitForFinished(5000);
            if (addProc.exitCode() != 0) {
                if (errorMsg) *errorMsg = addProc.readAllStandardError().trimmed();
                return false;
            }
        }

        // 先获取当前已有的 addresses
        QProcess getProc;
        getProc.start("nmcli", {"-t", "-f", "ipv4.addresses", "connection", "show", connName});
        getProc.waitForFinished(5000);
        QString existingAddrs = QString::fromUtf8(getProc.readAllStandardOutput()).trimmed();

        // 合并：保留已有 addresses + 新增 IED IP
        QStringList allAddrs;
        if (!existingAddrs.isEmpty())
            allAddrs << existingAddrs;

        for (const QString &ip : iedIPs) {
            QString trimmed = ip.trimmed();
            if (trimmed.isEmpty()) continue;
            // 如果 IP 已存在则跳过
            if (allAddrs.contains(trimmed)) continue;
            // 自动补 /24（如果没带掩码）
            if (!trimmed.contains('/'))
                trimmed += "/24";
            allAddrs << trimmed;
        }

        if (allAddrs.isEmpty()) return true;

        // 设置地址列表
        QString addrStr = allAddrs.join(", ");
        QProcess::execute("nmcli", {"connection", "modify", connName, "ipv4.addresses", addrStr});
        QProcess::execute("nmcli", {"connection", "modify", connName, "ipv4.method", "manual"});

        // 激活连接
        QProcess upProc;
        upProc.start("nmcli", {"connection", "up", connName});
        upProc.waitForFinished(15000);

        if (upProc.exitCode() != 0) {
            if (errorMsg) *errorMsg = upProc.readAllStandardError().trimmed();
            return false;
        }

        qDebug() << "Added IED IPs to" << netcard << ":" << allAddrs;
        return true;
    }
}