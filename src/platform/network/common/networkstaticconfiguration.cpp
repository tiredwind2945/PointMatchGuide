#include "networkstaticconfiguration.h"
#include <QFileInfo>
#include <QHostAddress>
#include <QProcess>
#include <QRegularExpression>

namespace NetworkStaticConfiguration {
QString validate(const Settings &settings)
{
    const auto interfaceError = NetworkDhcpConfiguration::validateInterface(settings.netcard);
    if (!interfaceError.isEmpty()) return interfaceError;
    const auto addressError = Iec61850NetworkValidation::validate(settings);
    if (!addressError.isEmpty()) return addressError;
    if (!settings.gateway.trimmed().isEmpty()) {
        const auto ip = QHostAddress(settings.ip.trimmed()).toIPv4Address();
        const auto gateway = QHostAddress(settings.gateway.trimmed()).toIPv4Address();
        const auto hostMask = ~QHostAddress(settings.mask.trimmed()).toIPv4Address();
        if (gateway == ip || (hostMask != 0 && ((gateway & hostMask) == 0 || (gateway & hostMask) == hostMask)))
            return QStringLiteral("默认网关不能是本机地址、网络地址或广播地址。");
    }
    return {};
}
QString verify(const Settings &s, const NetworkInterfaceInfo &actual)
{
    if (actual.name != s.netcard || !actual.valid)
        return QStringLiteral("无法回读所选网卡的 IPv4 配置。");
    bool found = actual.ip == s.ip && actual.netmask == s.mask;
    for (const auto &entry : actual.ipv4Entries)
        if (entry.ip == s.ip && entry.netmask == s.mask) found = true;
    if (!found || actual.gateway != s.gateway)
        return QStringLiteral("网卡回读的 IP、掩码或网关与所填配置不一致。");
    for (const auto &address : actual.ipv4Addresses)
        if (address != s.ip) return QStringLiteral("网卡仍有其他 IPv4 地址，请检查系统网络配置。");
    return {};
}
QJsonObject encode(const Settings &s)
{
    return {{"interface", s.netcard}, {"ip", s.ip}, {"mask", s.mask}, {"gateway", s.gateway}};
}
bool decode(const QJsonObject &object, Settings *s)
{
    if (!s || !object.value("interface").isString() || !object.value("ip").isString()
        || !object.value("mask").isString() || !object.value("gateway").isString()) return false;
    *s = {object.value("interface").toString(), object.value("ip").toString(),
          object.value("mask").toString(), object.value("gateway").toString()};
    return validate(*s).isEmpty();
}
Result apply(const Settings &settings, const Runner &runner)
{
    const auto error = validate(settings);
    if (!error.isEmpty()) return {false, error, {}};
    if (!runner) return {false, QStringLiteral("静态网络配置执行器不可用。"), {}};
    const auto name = settings.netcard.trimmed();
    const auto ip = settings.ip.trimmed(), mask = settings.mask.trimmed(), gateway = settings.gateway.trimmed();
    const auto query = runner("nmcli", {"-g", "GENERAL.CON-UUID", "device", "show", name});
    if (!query.success) return query;
    const auto uuid = query.output.trimmed();
    static const QRegularExpression uuidPattern(QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    if (!uuidPattern.match(uuid).hasMatch())
        return {false, QStringLiteral("所选网卡没有活动的 NetworkManager 连接。"), {}};
    QStringList old;
    for (const auto &property : {QStringLiteral("ipv4.method"), QStringLiteral("ipv4.addresses"), QStringLiteral("ipv4.gateway"), QStringLiteral("ipv4.never-default")}) {
        const auto previous = runner("nmcli", {"-g", property, "connection", "show", "uuid", uuid});
        if (!previous.success) return {false, QStringLiteral("无法读取原有网络配置：") + previous.error, {}};
        auto value = previous.output.trimmed();
        if (value == "--") value.clear();
        if (property == QLatin1String("ipv4.addresses")) value.replace(QLatin1Char('\n'), QLatin1Char(','));
        if (value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r')))
            return {false, QStringLiteral("原有网络配置无法安全读取，未作更改。"), {}};
        old << value;
    }
    const quint32 maskValue = QHostAddress(mask).toIPv4Address();
    int prefix = 0;
    for (quint32 bit = 0x80000000u; bit && (maskValue & bit); bit >>= 1) ++prefix;
    const auto modify = runner("nmcli", {"connection", "modify", "uuid", uuid, "ipv4.method", "manual",
        "ipv4.addresses", ip + "/" + QString::number(prefix), "ipv4.gateway", gateway,
        "ipv4.never-default", gateway.isEmpty() ? old[3] : QStringLiteral("no")});
    if (!modify.success) return modify;
    const auto activate = runner("nmcli", {"--wait", "15", "connection", "up", "uuid", uuid, "ifname", name});
    if (activate.success) return {true, {}, {}};
    const auto rollback = runner("nmcli", {"connection", "modify", "uuid", uuid, "ipv4.method", old[0],
        "ipv4.addresses", old[1], "ipv4.gateway", old[2], "ipv4.never-default", old[3]});
    if (!rollback.success)
        return {false, QStringLiteral("静态配置激活失败，恢复原配置也失败，请检查网卡：%1；%2").arg(activate.error, rollback.error), {}};
    const auto reactivate = runner("nmcli", {"--wait", "15", "connection", "up", "uuid", uuid, "ifname", name});
    if (!reactivate.success)
        return {false, QStringLiteral("静态配置激活失败，已恢复原配置但重新连接失败，请检查网卡：%1；%2").arg(activate.error, reactivate.error), {}};
    return {false, QStringLiteral("静态配置激活失败，已恢复原配置：") + activate.error, {}};
}
Result apply(const Settings &settings)
{
    return apply(settings, [](const QString &program, const QStringList &arguments) -> Result {
        QString executable;
        for (const QString &path : {QStringLiteral("/usr/bin/nmcli"), QStringLiteral("/bin/nmcli")})
            if (QFileInfo(path).isExecutable()) { executable = path; break; }
        if (executable.isEmpty()) return {false, QStringLiteral("找不到系统网络配置工具 %1。").arg(program), {}};
        QProcess process;
        process.start(executable, arguments);
        if (!process.waitForStarted(5000)) return {false, process.errorString(), {}};
        if (!process.waitForFinished(25000)) {
            process.kill(); process.waitForFinished();
            return {false, QStringLiteral("网络配置命令超时，系统配置可能已部分更改，请检查网卡。"), {}};
        }
        const auto output = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        auto message = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) return {true, {}, output};
        if (message.isEmpty()) message = output;
        return {false, message.isEmpty() ? QStringLiteral("网络配置失败（退出码 %1）。").arg(process.exitCode()) : message, {}};
    });
}
}
