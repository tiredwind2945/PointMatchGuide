#include "platform/network/common/networkconfigurationexecutor.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QProcess>
#include <QRegularExpression>
#include <QTextStream>
#include <thread>
#include <chrono>

namespace {

struct CommandResult
{
    bool success = false;
    QString error;
    QString output;
};

CommandResult runCommand(const QString &program, const QStringList &arguments,
                         int timeoutMs)
{
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished();
        return {false, QStringLiteral("%1 执行超时").arg(program), {}};
    }

    const QString output = QString::fromUtf8(
        process.readAllStandardOutput()).trimmed();
    QString error = QString::fromUtf8(
        process.readAllStandardError()).trimmed();
    if (process.exitCode() == 0)
        return {true, {}, output};
    if (error.isEmpty())
        error = output;
    return {false,
            error.isEmpty()
                ? QStringLiteral("%1 执行失败，退出码 %2")
                      .arg(program).arg(process.exitCode())
                : error,
            output};
}

int netmaskToCidr(const QString &netmask)
{
    bool ok = false;
    const quint32 mask = QHostAddress(netmask.trimmed()).toIPv4Address(&ok);
    if (!ok)
        return -1;
    const quint32 inverted = ~mask;
    if ((inverted & (inverted + 1u)) != 0)
        return -1;

    int count = 0;
    for (quint32 value = mask; value != 0; value >>= 1)
        count += static_cast<int>(value & 1u);
    return count;
}

bool gatewayMatchesLegacySubnet(const QString &ip, const QString &gateway)
{
    const QStringList ipParts = ip.split(QLatin1Char('.'));
    const QStringList gatewayParts = gateway.split(QLatin1Char('.'));
    if (ipParts.size() != 4 || gatewayParts.size() != 4)
        return false;
    for (int index = 0; index < 3; ++index) {
        if (ipParts.at(index) != gatewayParts.at(index))
            return false;
    }
    return true;
}

QString networkManagerConnection(const QString &interfaceName)
{
    const QStringList baseArguments = {
        QStringLiteral("-t"), QStringLiteral("-f"),
        QStringLiteral("NAME,DEVICE"), QStringLiteral("connection"),
        QStringLiteral("show")};
    for (const QStringList &suffix :
         {QStringList{QStringLiteral("--active")}, QStringList{}}) {
        const CommandResult result = runCommand(
            QStringLiteral("nmcli"), baseArguments + suffix, 10000);
        if (!result.success)
            continue;
        for (const QString &line :
             result.output.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const QStringList parts = line.split(QLatin1Char(':'));
            if (parts.size() >= 2 && parts.last().trimmed() == interfaceName)
                return parts.first().trimmed();
        }
    }
    return {};
}

NetworkConfigurationResult applyLinx(
    const NetworkConfigurationRequest &request)
{
    const QString path = QStringLiteral("/etc/network/interfaces");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {false, QStringLiteral("无法读取 %1").arg(path)};

    QString content = QString::fromUtf8(file.readAll());
    file.close();
    const QRegularExpression blockExpression(
        QStringLiteral(R"(auto\s+%1\s+[\s\S]*?(?=(\nauto\s+\w+)|\z))")
            .arg(QRegularExpression::escape(request.interfaceName.trimmed())));
    content.replace(blockExpression, QString());
    content.replace(QRegularExpression(QStringLiteral("\n{3,}")),
                    QStringLiteral("\n\n"));

    QString configuration;
    QTextStream stream(&configuration);
    const QString interfaceName = request.interfaceName.trimmed();
    stream << "# network interface config\n"
           << "auto " << interfaceName << "\n"
           << "iface " << interfaceName << " inet static\n"
           << "    address " << request.ip.trimmed() << "\n"
           << "    netmask " << request.netmask.trimmed() << "\n";
    if (!request.gateway.trimmed().isEmpty()
        && gatewayMatchesLegacySubnet(request.ip.trimmed(),
                                      request.gateway.trimmed())) {
        stream << "    gateway " << request.gateway.trimmed() << "\n";
    }

    if (!file.open(QIODevice::WriteOnly | QIODevice::Text
                   | QIODevice::Truncate)) {
        return {false, QStringLiteral("无法写入 %1").arg(path)};
    }
    QTextStream output(&file);
    output << content.trimmed() << "\n\n" << configuration;
    file.close();

    // 保持旧 Linx 行为：ifdown 失败不阻断，ifup 成功才表示配置生效。
    runCommand(QStringLiteral("ifdown"), {interfaceName}, 10000);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    const CommandResult up = runCommand(
        QStringLiteral("ifup"), {interfaceName}, 10000);
    return up.success ? NetworkConfigurationResult{true, {}}
                      : NetworkConfigurationResult{false, up.error};
}

NetworkConfigurationResult applyKylin(
    const NetworkConfigurationRequest &request)
{
    const int cidr = netmaskToCidr(request.netmask);
    if (cidr <= 0)
        return {false, QStringLiteral("子网掩码不合法")};

    const QString interfaceName = request.interfaceName.trimmed();
    QString connection = networkManagerConnection(interfaceName);
    if (connection.isEmpty()) {
        connection = interfaceName + QStringLiteral("-pmg");
        const CommandResult add = runCommand(
            QStringLiteral("nmcli"),
            {QStringLiteral("connection"), QStringLiteral("add"),
             QStringLiteral("type"), QStringLiteral("ethernet"),
             QStringLiteral("con-name"), connection,
             QStringLiteral("ifname"), interfaceName},
            10000);
        if (!add.success) {
            return {false,
                    QStringLiteral("未找到 NM 连接且自动创建失败：%1")
                        .arg(add.error)};
        }
    }

    QString gateway = request.gateway.trimmed();
    if (!gatewayMatchesLegacySubnet(request.ip.trimmed(), gateway))
        gateway.clear();
    const QString address = QStringLiteral("%1/%2")
        .arg(request.ip.trimmed()).arg(cidr);
    const CommandResult modify = runCommand(
        QStringLiteral("nmcli"),
        {QStringLiteral("connection"), QStringLiteral("modify"), connection,
         QStringLiteral("ipv4.method"), QStringLiteral("manual"),
         QStringLiteral("ipv4.addresses"), address,
         QStringLiteral("ipv4.gateway"), gateway},
        10000);
    if (!modify.success)
        return {false, modify.error};

    // 原实现允许未激活连接的 down 失败，最终以 up 结果为准。
    runCommand(QStringLiteral("nmcli"),
               {QStringLiteral("connection"), QStringLiteral("down"), connection},
               10000);
    const CommandResult up = runCommand(
        QStringLiteral("nmcli"),
        {QStringLiteral("connection"), QStringLiteral("up"), connection},
        10000);
    return up.success ? NetworkConfigurationResult{true, {}}
                      : NetworkConfigurationResult{false, up.error};
}

QStringList netplanFiles()
{
    QDir directory(QStringLiteral("/etc/netplan"));
    const QStringList names = directory.entryList(
        {QStringLiteral("*.yaml"), QStringLiteral("*.yml")},
        QDir::Files, QDir::Name);
    QStringList result;
    for (const QString &name : names)
        result.append(directory.absoluteFilePath(name));
    return result;
}

QString netplanRenderer(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QStringLiteral("NetworkManager");
    const QRegularExpression expression(
        QStringLiteral("^\\s*renderer:\\s*(\\S+)"),
        QRegularExpression::MultilineOption);
    const auto match = expression.match(
        QString::fromUtf8(file.readAll()));
    return match.hasMatch() ? match.captured(1).trimmed()
                            : QStringLiteral("NetworkManager");
}

NetworkConfigurationResult applyNetplan(
    const NetworkConfigurationRequest &request, int cidr)
{
    const QStringList existingFiles = netplanFiles();
    const QString path = existingFiles.isEmpty()
        ? QStringLiteral("/etc/netplan/01-netcfg.yaml")
        : existingFiles.first();
    const QString renderer = netplanRenderer(path);

    QString content;
    QTextStream output(&content);
    output << "network:\n"
           << "  version: 2\n"
           << "  renderer: " << renderer << "\n"
           << "  ethernets:\n"
           << "    " << request.interfaceName.trimmed() << ":\n"
           << "      dhcp4: no\n"
           << "      addresses:\n"
           << "        - " << request.ip.trimmed() << "/" << cidr << "\n";
    if (!request.gateway.trimmed().isEmpty()) {
        output << "      routes:\n"
               << "        - to: default\n"
               << "          via: " << request.gateway.trimmed() << "\n";
    }

    if (QFile::exists(path)) {
        const QString backup = path + QStringLiteral(".bak.")
            + QDateTime::currentDateTime().toString(
                QStringLiteral("yyyyMMddHHmmss"));
        QFile::copy(path, backup);
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return {false, QStringLiteral("无法写入 netplan 文件：%1").arg(path)};
    QTextStream fileOutput(&file);
    fileOutput << content;
    file.close();
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);

    const CommandResult apply = runCommand(
        QStringLiteral("netplan"), {QStringLiteral("apply")}, 30000);
    return apply.success ? NetworkConfigurationResult{true, {}}
                         : NetworkConfigurationResult{false, apply.error};
}

NetworkConfigurationResult applyUbuntu(
    const NetworkConfigurationRequest &request)
{
    const int cidr = netmaskToCidr(request.netmask);
    if (cidr <= 0)
        return {false, QStringLiteral("子网掩码不合法")};

    const CommandResult version = runCommand(
        QStringLiteral("nmcli"), {QStringLiteral("--version")}, 5000);
    if (version.success) {
        const QString interfaceName = request.interfaceName.trimmed();
        QString connection = networkManagerConnection(interfaceName);
        if (connection.isEmpty()) {
            connection = interfaceName + QStringLiteral("-static");
            const CommandResult add = runCommand(
                QStringLiteral("nmcli"),
                {QStringLiteral("connection"), QStringLiteral("add"),
                 QStringLiteral("type"), QStringLiteral("ethernet"),
                 QStringLiteral("con-name"), connection,
                 QStringLiteral("ifname"), interfaceName},
                5000);
            if (!add.success)
                connection.clear();
        }

        if (!connection.isEmpty()) {
            const QString address = QStringLiteral("%1/%2")
                .arg(request.ip.trimmed()).arg(cidr);
            const CommandResult modify = runCommand(
                QStringLiteral("nmcli"),
                {QStringLiteral("connection"), QStringLiteral("modify"),
                 connection, QStringLiteral("ipv4.method"),
                 QStringLiteral("manual"), QStringLiteral("ipv4.addresses"),
                 address, QStringLiteral("ipv4.gateway"),
                 request.gateway.trimmed()},
                10000);
            if (modify.success) {
                const CommandResult up = runCommand(
                    QStringLiteral("nmcli"),
                    {QStringLiteral("connection"), QStringLiteral("up"),
                     connection},
                    15000);
                if (up.success)
                    return {true, {}};
            }
        }
    }

    // 保持旧 Ubuntu 策略：NetworkManager 不可用或应用失败时回退 netplan。
    return applyNetplan(request, cidr);
}

NetworkPlatformInfo readPlatformInfo()
{
    NetworkPlatformInfo info;
    QFile file(QStringLiteral("/etc/os-release"));
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream input(&file);
        while (!input.atEnd()) {
            const QString line = input.readLine().trimmed();
            const int separator = line.indexOf(QLatin1Char('='));
            if (line.startsWith(QLatin1Char('#')) || separator <= 0)
                continue;
            const QString key = line.left(separator);
            QString value = line.mid(separator + 1).trimmed();
            if (value.size() >= 2 && value.startsWith(QLatin1Char('"'))
                && value.endsWith(QLatin1Char('"'))) {
                value = value.mid(1, value.size() - 2);
            }
            if (key == QLatin1String("ID"))
                info.id = value.toLower();
            else if (key == QLatin1String("VERSION_ID"))
                info.versionId = value;
            else if (key == QLatin1String("NAME"))
                info.name = value;
        }
    }
    info.staticConfigurationSupported =
        info.id == QLatin1String("kylin")
        || info.id == QLatin1String("kylin-v10")
        || info.id == QLatin1String("ubuntu")
        || info.id == QLatin1String("linx");
    return info;
}

} // namespace

namespace NetworkConfigurationExecutor {

NetworkPlatformInfo currentPlatform()
{
    return readPlatformInfo();
}

NetworkConfigurationResult applyStatic(
    const NetworkConfigurationRequest &request)
{
    const QString validationError = validate(request);
    if (!validationError.isEmpty())
        return {false, validationError};

    const NetworkPlatformInfo platform = readPlatformInfo();
    if (platform.id == QLatin1String("kylin")
        || platform.id == QLatin1String("kylin-v10")) {
        return applyKylin(request);
    }
    if (platform.id == QLatin1String("ubuntu"))
        return applyUbuntu(request);
    if (platform.id == QLatin1String("linx"))
        return applyLinx(request);
    return {false, QStringLiteral("当前操作系统不支持自动设置网络：%1")
                       .arg(platform.name.isEmpty() ? platform.id : platform.name)};
}

} // namespace NetworkConfigurationExecutor
