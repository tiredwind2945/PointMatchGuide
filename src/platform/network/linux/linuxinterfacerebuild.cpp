#include "linuxinterfacerebuild.h"
#include "platform/network/common/networkdhcpconfiguration.h"
#include "platform/network/common/iec61850networkvalidation.h"
#include "platform/network/common/managednetworkrecovery.h"
#include "platform/network/common/networkstaticconfiguration.h"

#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUuid>
#include <algorithm>

namespace {
using Target = NetworkInterfaceRebuild::Target;
using Runner = LinuxInterfaceRebuild::Runner;
using Result = LinuxInterfaceRebuild::Result;

constexpr int firstDirectTable = 61850;
constexpr int lastDirectTable = firstDirectTable + 1023;
constexpr int directRulePriority = 10618;
constexpr qsizetype maxRuleArgumentBytes = 120 * 1024;

int directTable(const Target &target)
{
    return target.configuration.value("directRouteTable").toInt();
}

bool validDirectTable(int table)
{
    return table >= firstDirectTable && table <= lastDirectTable;
}

uint reportedTable(const QJsonObject &row, bool *ok = nullptr)
{
    return row.value("table").toVariant().toUInt(ok);
}

QString directRoutingRules(const QJsonArray &sources, int table)
{
    QVector<quint32> addresses;
    for (const auto &source : sources) addresses.append(QHostAddress(source.toString()).toIPv4Address());
    std::sort(addresses.begin(), addresses.end());
    QStringList rules;
    // Use exact, aligned CIDR ranges for consecutive IED addresses; never include a gap.
    for (qsizetype index = 0; index < addresses.size();) {
        quint64 first = addresses.at(index++);
        quint64 last = first;
        while (index < addresses.size() && addresses.at(index) == last + 1) last = addresses.at(index++);
        while (first <= last) {
            const auto address = quint32(first);
            const auto remaining = last - first + 1;
            const int bits = qMin(int(qCountTrailingZeroBits(address)), 63 - int(qCountLeadingZeroBits(remaining)));
            auto source = QHostAddress(address).toString();
            if (bits) source += QStringLiteral("/%1").arg(32 - bits);
            rules.append(QStringLiteral("priority %1 from %2 table %3").arg(directRulePriority).arg(source).arg(table));
            first += quint64(1) << bits;
        }
    }
    return rules.join(',');
}

QString call(const Runner &run, const QString &program, const QStringList &args,
             QByteArray *output = nullptr, const QByteArray &input = {})
{
    const auto result = run(program, args, input);
    if (!result.ok) return result.error.isEmpty() ? program + QStringLiteral(" 执行失败。") : result.error;
    if (output) *output = result.output;
    return {};
}
QString readSysctl(const Runner &run, const QString &key, int *number)
{
    QByteArray value;
    const auto error = call(run, "sysctl", {"-n", key}, &value);
    bool ok = false;
    *number = value.trimmed().toInt(&ok);
    const int maximum = key.endsWith("arp_ignore") ? 8 : key.endsWith("arp_announce") ? 2 : 1;
    return !error.isEmpty() ? error : !ok || *number < 0 || *number > maximum
        ? QStringLiteral("无法读取合法的 ARP 设置：") + key : QString();
}
bool validUuid(const QString &uuid)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    return pattern.match(uuid).hasMatch();
}
QString profileUuid(const Runner &run, const QString &name, QString *uuid, bool allowInactive = false)
{
    QByteArray output;
    const auto error = call(run, "nmcli", {"-g", "GENERAL.CON-UUID", "device", "show", name}, &output);
    if (!error.isEmpty()) return error;
    *uuid = QString::fromUtf8(output).trimmed();
    if (*uuid == "--") uuid->clear();
    if (uuid->isEmpty())
        return allowInactive ? QString() : QStringLiteral("网卡没有活动的 NetworkManager 连接。");
    return validUuid(*uuid) ? QString() : QStringLiteral("无法识别网卡的活动连接。");
}
QString readDeviceAutoconnect(const Runner &run, const QString &name, bool *enabled)
{
    QByteArray value;
    const auto error = call(run, "nmcli", {"-g", "GENERAL.AUTOCONNECT", "device", "show", name}, &value);
    if (!error.isEmpty()) return error;
    value = value.trimmed();
    if (value != "yes" && value != "no") return QStringLiteral("无法确认网卡的自动连接状态。");
    *enabled = value == "yes";
    return {};
}
QString checkExclusiveConnection(const Runner &run, const QString &name, const QString &uuid)
{
    QByteArray active;
    const auto error = call(run, "nmcli", {"-g", "UUID,DEVICE", "connection", "show", "--active"}, &active);
    if (!error.isEmpty()) return error;
    for (const auto &row : active.split('\n')) {
        const auto separator = row.indexOf(':');
        if (separator >= 0 && QString::fromUtf8(row.left(separator)).compare(uuid, Qt::CaseInsensitive) == 0
            && QString::fromUtf8(row.mid(separator + 1)).trimmed() != name)
            return QStringLiteral("旧连接同时用于其他网卡，拒绝重建共享连接。");
    }
    return {};
}
QString activeConnectionPath(const Runner &run, const QString &name, const QString &uuid, QString *path)
{
    if (const auto error = checkExclusiveConnection(run, name, uuid); !error.isEmpty()) return error;
    QByteArray active;
    const auto error = call(run, "nmcli", {"-g", "GENERAL.CON-UUID,GENERAL.CON-PATH", "device", "show", name}, &active);
    if (!error.isEmpty()) return error;
    const auto lines = active.split('\n');
    const auto currentUuid = QString::fromUtf8(lines.value(0)).trimmed();
    const auto currentPath = QString::fromUtf8(lines.value(1)).trimmed();
    if (lines.size() >= 2 && (currentUuid.isEmpty() || currentUuid == "--")
        && (currentPath.isEmpty() || currentPath == "--")) {
        path->clear();
        return {};
    }
    if (currentUuid.compare(uuid, Qt::CaseInsensitive) != 0)
        return QStringLiteral("网卡活动连接已变化，拒绝停用。");
    static const QRegularExpression pattern(QStringLiteral("^/org/freedesktop/NetworkManager/ActiveConnection/[0-9]+$"));
    if (!pattern.match(currentPath).hasMatch())
        return QStringLiteral("无法定位所选网卡的活动连接，拒绝停用。");
    *path = currentPath;
    return {};
}
QString setDeviceAutoconnect(const Runner &run, const QString &name, bool enabled)
{
    const auto error = call(run, "nmcli", {"device", "set", name, "autoconnect", enabled ? "yes" : "no"});
    return error.isEmpty() ? QString() : QStringLiteral("无法设置网卡 %1 的自动连接状态：%2").arg(name, error);
}
QString requireNoActiveConnection(const Runner &run, const QString &name)
{
    QString uuid;
    const auto error = profileUuid(run, name, &uuid, true);
    if (!error.isEmpty()) return error;
    return uuid.isEmpty() ? QString() : QStringLiteral("清理期间检测到活动连接，未激活新配置。");
}
QString requireInactiveDevice(const Runner &run, const QString &name)
{
    auto error = requireNoActiveConnection(run, name);
    if (!error.isEmpty()) return error;
    bool enabled = false;
    error = readDeviceAutoconnect(run, name, &enabled);
    if (error.isEmpty() && enabled) return QStringLiteral("清理期间网卡的自动连接被重新启用，未激活新配置。");
    return error;
}
QString pauseDeviceAutoconnect(const Runner &run, const QString &name)
{
    bool enabled = false;
    auto error = readDeviceAutoconnect(run, name, &enabled);
    if (!error.isEmpty() || !enabled) return error;
    if (setDeviceAutoconnect(run, name, false).isEmpty()) {
        error = readDeviceAutoconnect(run, name, &enabled);
        if (!error.isEmpty() || !enabled) return error;
    }
    // Older nmcli versions can report success even when the D-Bus property write failed.
    QByteArray output;
    error = call(run, "nmcli", {"-g", "GENERAL.DBUS-PATH", "device", "show", name}, &output);
    if (!error.isEmpty()) return error;
    const auto path = QString::fromUtf8(output).trimmed();
    static const QRegularExpression devicePath(QStringLiteral("^/org/freedesktop/NetworkManager/Devices/[0-9]+$"));
    if (!devicePath.match(path).hasMatch()) return QStringLiteral("无法定位网卡的 NetworkManager 设备。");
    error = call(run, "busctl", {"--system", "--timeout=5s", "--allow-interactive-authorization=no", "set-property",
        "org.freedesktop.NetworkManager", path, "org.freedesktop.NetworkManager.Device", "Autoconnect", "b", "false"});
    if (!error.isEmpty()) return QStringLiteral("NetworkManager 未能暂停网卡自动连接：%1").arg(error);
    error = readDeviceAutoconnect(run, name, &enabled);
    if (error.isEmpty() && enabled) return QStringLiteral("无法确认 NetworkManager 已暂停网卡自动连接。");
    return error;
}
QString keepReplacementInactive(const Runner &run, const QString &name)
{
    auto error = requireNoActiveConnection(run, name);
    if (error.isEmpty()) error = pauseDeviceAutoconnect(run, name);
    return error.isEmpty() ? requireNoActiveConnection(run, name) : error;
}
QString idleEthernet(const Runner &run, const QString &name)
{
    QByteArray type, state;
    auto error = call(run, "nmcli", {"-g", "GENERAL.TYPE", "device", "show", name}, &type);
    if (error.isEmpty()) error = call(run, "nmcli", {"-g", "GENERAL.STATE", "device", "show", name}, &state);
    if (!error.isEmpty()) return error;
    const auto deviceType = QString::fromUtf8(type).trimmed();
    if (deviceType != "ethernet")
        return QStringLiteral("NetworkManager 识别的设备类型是“%1”，只能自动启用空闲以太网卡。").arg(deviceType);
    const auto deviceState = QString::fromUtf8(state).simplified();
    const auto stateCode = deviceState.section(QLatin1Char(' '), 0, 0);
    if (stateCode == "30") return {};
    if (stateCode == "10")
        return QStringLiteral("未由 NetworkManager 管理（%1）。请使用由它管理的专用下行网卡，无需预设本机 IP。").arg(deviceState);
    if (stateCode == "20")
        return QStringLiteral("暂不可用（%1）。请在系统网络设置中检查网卡是否已启用，再重新建立通道。无需预设本机 IP。").arg(deviceState);
    if (deviceState.isEmpty())
        return QStringLiteral("NetworkManager 未返回网卡状态，未修改该网卡。");
    return QStringLiteral("NetworkManager 当前状态为“%1”，无法启用无活动连接的网卡。请确认网卡已处于可用的空闲状态后重试。")
        .arg(deviceState);
}
bool iedOnly(const Target &target)
{
    return target.configuration.value("directIedOnly").toBool();
}
QString restoreDeviceAutoconnect(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    if (!snapshot.contains("deviceAutoconnect")) return {}; // Legacy recovery record.
    const auto enabled = snapshot.value("deviceAutoconnect");
    if (!iedOnly(target) || !enabled.isBool()) return QStringLiteral("网卡自动连接恢复记录损坏。");
    bool actual = false;
    auto error = readDeviceAutoconnect(run, target.interfaceName, &actual);
    if (!error.isEmpty() || actual == enabled.toBool()) return error;
    error = setDeviceAutoconnect(run, target.interfaceName, enabled.toBool());
    if (error.isEmpty()) error = readDeviceAutoconnect(run, target.interfaceName, &actual);
    if (error.isEmpty() && actual != enabled.toBool()) return QStringLiteral("网卡自动连接状态恢复后回读不一致。");
    return error;
}
QString identity(const Runner &run, const Target &target, QJsonObject *identity, QJsonArray *linkFlags = nullptr,
                 QString *permanentMac = nullptr, bool requireIndependentLink = false)
{
    const auto &name = target.interfaceName;
    QByteArray output;
    const auto error = call(run, "ip", {"-j", "link", "show", "dev", name}, &output);
    if (!error.isEmpty()) return error;
    const auto rows = QJsonDocument::fromJson(output).array();
    if (rows.size() != 1) return QStringLiteral("无法唯一识别网卡。 ");
    const auto row = rows.first().toObject();
    if (row.value("ifname") != name || row.value("ifindex").toInt() < 1
        || row.value("address").toString().isEmpty())
        return QStringLiteral("网卡身份不完整。");
    const auto flags = row.value("flags").toArray();
    if ((iedOnly(target) || requireIndependentLink) && (row.value("link_type") != "ether" || row.contains("master")
        || flags.contains(QStringLiteral("NOARP"))))
        return iedOnly(target) ? QStringLiteral("61850 直连要求使用独立、支持 ARP 的以太网卡。")
                               : QStringLiteral("104 网络重建要求使用独立、支持 ARP 的以太网卡。");
    *identity = {{"index", row.value("ifindex")}, {"mac", row.value("address")}};
    if (linkFlags) *linkFlags = flags;
    if (permanentMac) *permanentMac = row.value("permaddr").toString(row.value("address").toString());
    return {};
}
QString checkDirectCarrier(const Target &target, const QJsonArray &flags)
{
    if (!iedOnly(target)) return {};
    if (!flags.isEmpty() && !flags.contains(QStringLiteral("UP")))
        return QStringLiteral("网卡未启用，无法确认物理链路。请启用网卡后重试，无需预设本机 IP。");
    // LOWER_UP is the driver's carrier signal; it takes precedence over operstate.
    if (flags.contains(QStringLiteral("LOWER_UP"))) return {};
    if (flags.contains(QStringLiteral("NO-CARRIER")))
        return QStringLiteral("未检测到物理链路。请检查网线是否接好、对端设备是否上电及端口是否启用，链路连通后再试。无需预设本机 IP。");
    return QStringLiteral("无法确认物理链路状态。请检查网卡、网线及对端端口后重试。无需预设本机 IP。");
}
bool unnumbered(const Target &target)
{
    return iedOnly(target) && target.configuration.value("addresses").toArray().isEmpty();
}
QString targetError(const Target &target)
{
    static const QRegularExpression interfacePattern(QStringLiteral("^[a-zA-Z0-9_-]{1,15}$"));
    if (!interfacePattern.match(target.interfaceName).hasMatch() || target.interfaceName == "lo"
        || target.interfaceName == "all" || target.interfaceName == "default")
        return QStringLiteral("网卡名称不合法。");
    auto error = NetworkDhcpConfiguration::validateInterface(target.interfaceName);
    if (!error.isEmpty()) return error;
    const auto config = target.configuration;
    const bool static104 = config.value("kind") == "static104";
    const bool directIedOnly = iedOnly(target);
    const bool noAddress = unnumbered(target);
    if (config.contains("kind") && !static104) return QStringLiteral("网卡目标类型不合法。");
    if (config.contains("directIedOnly") && !config.value("directIedOnly").isBool())
        return QStringLiteral("网卡 IED 地址直连标记不合法。");
    if (config.contains("directRouteTable") && (!directIedOnly || !validDirectTable(directTable(target))))
        return QStringLiteral("IED 直连回程路由表不合法。");
    if (!config.value("ip").isString() || !config.value("mask").isString()
        || !config.value("addresses").isArray() || !config.value("peers").isArray()
        || !config.value("sources").isArray()
        || !config.value("direct").isBool()) return QStringLiteral("网卡目标配置损坏。");
    const auto ip = config.value("ip").toString(), mask = config.value("mask").toString();
    if (directIedOnly && (static104 || !config.value("direct").toBool()
        || config.contains("gateway") || config.contains("peerGateways")
        || config.contains("secondaryLocalIp") || config.contains("secondaryLocalMask")
        || (noAddress ? (!ip.isEmpty() || !mask.isEmpty()) : mask != "255.255.255.255")))
        return QStringLiteral("网卡 IED 地址直连配置不合法。");
    if (static104) {
        if (!config.value("gateway").isString()) return QStringLiteral("104 网关配置无效。");
        error = NetworkStaticConfiguration::validate({target.interfaceName, ip, mask, config.value("gateway").toString()});
        if (!error.isEmpty()) return error;
    }
    if (!noAddress) {
        error = Iec61850NetworkValidation::validate({target.interfaceName, ip, mask, {}});
        if (!error.isEmpty()) return error;
    }
    const auto addresses = config.value("addresses").toArray(), peers = config.value("peers").toArray();
    const bool sharedDualNetwork = config.contains("secondaryLocalIp") || config.contains("secondaryLocalMask");
    if (sharedDualNetwork) {
        const auto secondaryIp = config.value("secondaryLocalIp").toString();
        const auto secondaryMask = config.value("secondaryLocalMask").toString();
        if (static104 || config.value("direct").toBool() || !addresses.contains(secondaryIp) || secondaryIp == ip
            || !Iec61850NetworkValidation::validate({target.interfaceName, secondaryIp, secondaryMask, {}}).isEmpty())
            return QStringLiteral("共享网卡的第二个本机地址或掩码无效。");
    }
    const int legCount = sharedDualNetwork ? 2 : 1;
    if (config.contains("peerGateways") && !config.value("peerGateways").isObject())
        return QStringLiteral("接收方路由配置损坏。");
    const auto peerGateways = config.value("peerGateways").toObject();
    for (auto it = peerGateways.begin(); it != peerGateways.end(); ++it) {
        if (!peers.contains(it.key()) || !it.value().isString() || it.value().toString().isEmpty()
            || it.value().toString() == it.key() || it.value().toString() != config.value("gateway").toString()
            || config.value("direct").toBool())
            return QStringLiteral("接收方网关路由无效。");
    }
    if ((!noAddress && addresses.isEmpty()) || addresses.size() > 4096 * legCount || (!static104 && peers.isEmpty()) || peers.size() > 32 * legCount
        || (static104 && (addresses.size() != 1 || !peers.isEmpty() || config.value("direct").toBool()))
        || (!noAddress && addresses.first() != ip)) return QStringLiteral("网卡目标地址数量无效。");
    if (!static104 && config.contains("gateway")) {
        if (!config.value("gateway").isString() || !config.value("gatewayIp").isString()
            || !config.value("gatewayMask").isString()) return QStringLiteral("网关配置损坏。");
        const auto gateway = config.value("gateway").toString();
        if (!gateway.isEmpty()) {
            if (!addresses.contains(config.value("gatewayIp")))
                return QStringLiteral("默认网关不属于网卡网络方案。");
            error = NetworkStaticConfiguration::validate({target.interfaceName, config.value("gatewayIp").toString(),
                config.value("gatewayMask").toString(), gateway});
            if (!error.isEmpty() || addresses.contains(gateway)) return QStringLiteral("默认网关配置无效。");
        }
    }
    QSet<QString> ips;
    for (const auto &value : addresses) {
        const auto text = value.toString();
        if (!value.isString() || text != text.trimmed() || ips.contains(text)
            || !Iec61850NetworkValidation::validateClientAddress(text, "IP", true).isEmpty())
            return QStringLiteral("目标服务 IP 无效或重复。");
        ips.insert(text);
    }
    for (const auto &value : peers) {
        const auto text = value.toString();
        if (!value.isString() || text != text.trimmed() || ips.contains(text)
            || !Iec61850NetworkValidation::validateClientAddress(text, "IP", true).isEmpty())
            return QStringLiteral("接收方 IP 无效或重复。");
        ips.insert(text);
    }
    const auto sources = config.value("sources").toArray();
    if (sources.isEmpty() || sources.size() > 4096 * legCount) return QStringLiteral("服务源 IP 数量不合法。");
    if (directIedOnly && !noAddress && sources != addresses) return QStringLiteral("直连 IED 来源地址与承载地址不一致。");
    QSet<QString> seenSources;
    for (const auto &value : sources) {
        const auto text = value.toString();
        if (!value.isString() || text != text.trimmed() || seenSources.contains(text) || (directIedOnly && peers.contains(value))
            || !Iec61850NetworkValidation::validateClientAddress(text, "IP", true).isEmpty())
            return QStringLiteral("服务源 IP 无效或重复。");
        seenSources.insert(text);
    }
    if (!noAddress && directTable(target)
        && directRoutingRules(sources, directTable(target)).size() > maxRuleArgumentBytes)
        return QStringLiteral("IED 源地址过于分散，无法一次写入回程路由规则；请缩小本轮模拟范围。");
    return {};
}
QString normalizedProfileValue(const QString &property, QString value)
{
    if (property == "ipv4.addresses" || property == "ipv4.routes" || property == "ipv4.routing-rules"
        || property == "ipv4.dns" || property == "ipv4.dns-search" || property == "ipv4.dns-options"
        || property == "ipv6.addresses" || property == "ipv6.dns" || property == "ipv6.dns-search") {
        value.replace('\n', ',');
        value.replace(QRegularExpression(QStringLiteral("[ \\t]*,[ \\t]*")), QStringLiteral(","));
    }
    return value;
}
bool profilesEqual(const QJsonObject &left, QJsonObject right)
{
    // 恢复日志可能由旧版本写入，其中保留了 nmcli 列表分隔符后的空格。
    for (const auto &key : {QStringLiteral("ipv4.addresses"), QStringLiteral("ipv4.routes"),
                            QStringLiteral("ipv4.routing-rules")}) {
        if (right.value(key).isString()) right.insert(key, normalizedProfileValue(key, right.value(key).toString()));
    }
    return left == right;
}
const QStringList &replacedIpv4Properties()
{
    static const QStringList properties{"ipv4.method", "ipv4.addresses", "ipv4.gateway", "ipv4.routes",
        "ipv4.routing-rules", "ipv4.route-table", "ipv4.route-metric", "ipv4.never-default"};
    return properties;
}
const QStringList &directIpv4Properties()
{
    // NetworkManager disallows IPv4 DNS on an unnumbered (disabled) profile.
    static const QStringList properties{"ipv4.dns", "ipv4.dns-search", "ipv4.dns-options", "ipv4.may-fail"};
    return properties;
}
const QStringList &routeOnlyIpv6Properties()
{
    // NetworkManager forbids static addresses/DNS in ignore mode, and a gateway needs an address.
    static const QStringList properties{"ipv6.method", "ipv6.may-fail", "ipv6.addresses",
        "ipv6.gateway", "ipv6.dns", "ipv6.dns-search"};
    return properties;
}
QString readProfile(const Runner &run, const QString &uuid, QJsonObject *profile,
                    bool direct = false, bool includeIpv6 = false)
{
    QJsonObject result;
    auto properties = replacedIpv4Properties();
    if (direct) properties.append(directIpv4Properties());
    if (includeIpv6) properties.append(routeOnlyIpv6Properties());
    for (const auto &property : properties) {
        QByteArray output;
        QStringList args{"-g", property};
        if (property.startsWith("ipv6.")) args << "-e" << "no"; // Keep IPv6 colons usable for restoration.
        args << "connection" << "show" << "uuid" << uuid;
        const auto error = call(run, "nmcli", args, &output);
        if (!error.isEmpty()) return error;
        auto value = QString::fromUtf8(output).trimmed();
        if (value == "--") value.clear();
        value = normalizedProfileValue(property, value);
        if (value.contains('\n') || value.contains('\r') || value.size() > 1024 * 1024)
            return QStringLiteral("无法可靠读取旧连接配置。");
        if (property == "ipv6.method" && value.isEmpty())
            return QStringLiteral("无法读取原连接的 IPv6 配置方式。");
        result.insert(property, value);
    }
    *profile = result;
    return {};
}
bool snapshotTracksIpv6(const Target &target, const QJsonObject &snapshot)
{
    // Older pending journals did not modify or capture IPv6.
    return unnumbered(target) && snapshot.value("profile").toObject().contains("ipv6.method");
}
QString readExistingProfile(const Runner &run, const Target &target, const QJsonObject &snapshot, QJsonObject *profile)
{
    return readProfile(run, snapshot.value("uuid").toString(), profile, iedOnly(target), snapshotTracksIpv6(target, snapshot));
}
QStringList canonicalRoutes(const QJsonArray &rows)
{
    QStringList result;
    for (const auto &value : rows) {
        auto row = value.toObject();
        row.remove("expires"); row.remove("cache"); row.remove("used");
        result.append(QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact)));
    }
    result.sort();
    return result;
}
QString checkRoutesBeforeRestore(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    if (!snapshot.value("routeView").isArray()) return QStringLiteral("网络恢复记录不完整。");
    QSet<QByteArray> previous;
    for (const auto &value : snapshot.value("routeView").toArray()) {
        const auto document = QJsonDocument::fromJson(value.toString().toUtf8());
        if (!value.isString() || !document.isObject()) return QStringLiteral("网络恢复路由记录损坏。");
        auto route = document.object();
        route.remove("metric");
        previous.insert(QJsonDocument(route).toJson(QJsonDocument::Compact));
    }
    QByteArray output;
    const auto error = call(run, "ip", {"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName}, &output);
    if (!error.isEmpty()) return error;
    const auto document = QJsonDocument::fromJson(output);
    if (!document.isArray()) return QStringLiteral("无法检查恢复后的路由。");
    for (const auto &encoded : canonicalRoutes(document.array())) {
        auto route = QJsonDocument::fromJson(encoded.toUtf8()).object();
        route.remove("metric");
        if (!previous.contains(QJsonDocument(route).toJson(QJsonDocument::Compact)))
            return QStringLiteral("网卡出现外部路由，停止恢复。");
    }
    return {};
}
QStringList canonicalAddresses(const QJsonArray &rows)
{
    QStringList result;
    for (const auto &value : rows) {
        const auto link = value.toObject();
        for (const auto &address : link.value("addr_info").toArray()) {
            auto row = address.toObject();
            if (row.value("family") != "inet") continue;
            row.remove("valid_life_time"); row.remove("preferred_life_time");
            result.append(QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact)));
        }
    }
    result.sort();
    return result;
}
enum class IdentityCheck { Device, ActiveConnection, ActiveLink };
QString checkIdentity(const Runner &run, const Target &target, const QJsonObject &snapshot, IdentityCheck check)
{
    QJsonObject current;
    QJsonArray flags;
    const bool replacing = snapshot.value("replaceIpv4").toBool();
    QString permanentMac;
    auto error = identity(run, target, &current, &flags, replacing ? &permanentMac : nullptr, replacing);
    if (error.isEmpty() && replacing) current.insert("mac", permanentMac);
    if (error.isEmpty() && current != snapshot.value("identity").toObject())
        error = QStringLiteral("网卡身份已变化，拒绝修改或恢复。");
    if (error.isEmpty() && check == IdentityCheck::ActiveLink) {
        error = checkDirectCarrier(target, flags);
        if (!error.isEmpty()) return QStringLiteral("网卡 %1：%2").arg(target.interfaceName, error);
    }
    if (!error.isEmpty() || check == IdentityCheck::Device) return error;
    QString uuid;
    error = profileUuid(run, target.interfaceName, &uuid);
    if (error.isEmpty() && uuid.compare(snapshot.value("uuid").toString(), Qt::CaseInsensitive) != 0)
        error = QStringLiteral("网卡活动连接已变化，拒绝修改或恢复。");
    return error;
}
QString quiesceConnection(const Runner &run, const Target &target, const QJsonObject &snapshot, bool preparing)
{
    const auto enabled = snapshot.value("deviceAutoconnect");
    if (!iedOnly(target) || (preparing && !enabled.isBool())) return QStringLiteral("网卡自动连接恢复记录损坏。");
    const auto uuid = snapshot.value("uuid").toString();
    if (!validUuid(uuid)) return QStringLiteral("连接恢复记录损坏。");
    QString path;
    auto error = activeConnectionPath(run, target.interfaceName, uuid, &path);
    if (preparing && error.isEmpty()) {
        if (path.isEmpty() != snapshot.value("newProfile").toBool())
            return QStringLiteral("网卡活动连接已变化，拒绝停用。");
        bool actual = false;
        error = readDeviceAutoconnect(run, target.interfaceName, &actual);
        if (error.isEmpty() && actual != enabled.toBool())
            return QStringLiteral("网卡原自动连接状态已变化，未覆盖。");
    }
    if (error.isEmpty()) error = setDeviceAutoconnect(run, target.interfaceName, false);
    if (error.isEmpty() && !path.isEmpty())
        error = call(run, "nmcli", {"--wait", "15", "connection", "down", "apath", path});
    if (error.isEmpty()) error = checkIdentity(run, target, snapshot, IdentityCheck::Device);
    if (error.isEmpty()) error = requireInactiveDevice(run, target.interfaceName);
    return error;
}
QString snapshot(const Runner &run, const Target &target, QJsonObject *out)
{
    auto error = targetError(target);
    if (!error.isEmpty()) return error;
    QJsonObject id, profile;
    QString uuid;
    QJsonArray flags;
    const bool allowInactive = iedOnly(target);
    error = identity(run, target, &id, &flags);
    if (error.isEmpty()) error = checkDirectCarrier(target, flags);
    if (error.isEmpty()) error = profileUuid(run, target.interfaceName, &uuid, allowInactive);
    const bool newProfile = error.isEmpty() && uuid.isEmpty();
    if (newProfile) {
        error = idleEthernet(run, target.interfaceName);
        uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    } else if (error.isEmpty()) {
        if (allowInactive) error = checkExclusiveConnection(run, target.interfaceName, uuid);
        if (error.isEmpty()) error = readProfile(run, uuid, &profile, allowInactive, unnumbered(target));
    }
    bool deviceAutoconnect = false;
    if (error.isEmpty() && allowInactive)
        error = readDeviceAutoconnect(run, target.interfaceName, &deviceAutoconnect);
    QByteArray routesJson, addressesJson, routes, addresses;
    if (error.isEmpty()) error = call(run, "ip", {"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName}, &routesJson);
    const auto document = QJsonDocument::fromJson(routesJson);
    if (error.isEmpty() && !document.isArray()) error = QStringLiteral("无法读取网卡全部路由。");
    if (error.isEmpty()) for (const auto &value : document.array()) {
        if (value.toObject().contains("nexthops")) { error = QStringLiteral("网卡存在多路径路由，无法安全重建。"); break; }
    }
    if (error.isEmpty()) error = call(run, "ip", {"-j", "-4", "address", "show", "dev", target.interfaceName}, &addressesJson);
    const auto addressDocument = QJsonDocument::fromJson(addressesJson);
    // ip -4 address show returns no row for an interface without IPv4.
    if (error.isEmpty() && (!addressDocument.isArray() || addressDocument.array().size() > 1))
        error = QStringLiteral("无法读取网卡全部 IPv4 地址。");
    if (error.isEmpty()) error = call(run, "ip", {"-4", "route", "save", "table", "all", "dev", target.interfaceName}, &routes);
    if (error.isEmpty()) error = call(run, "ip", {"-4", "address", "save", "dev", target.interfaceName}, &addresses);
    if (error.isEmpty() && (routes.isEmpty() || addresses.isEmpty() || routes.size() > 4 * 1024 * 1024 || addresses.size() > 4 * 1024 * 1024))
        error = QStringLiteral("网卡地址或路由快照不完整。");
    if (!error.isEmpty()) return error;
    QJsonObject sysctls;
    if (target.configuration.value("direct").toBool()) {
        const auto base = QStringLiteral("net.ipv4.conf.") + target.interfaceName;
        for (const auto &key : {QStringLiteral("net.ipv4.conf.all.arp_ignore"), base + ".arp_ignore",
                                 base + ".arp_announce", base + ".arp_filter"}) {
            int number = 0;
            error = readSysctl(run, key, &number);
            if (!error.isEmpty()) return error;
            sysctls.insert(key, number);
        }
        if (sysctls.value(QStringLiteral("net.ipv4.conf.all.arp_ignore")).toInt() != 0)
            return QStringLiteral("系统全局 ARP 设置不允许直连；为避免影响其他网卡，未修改该设置。");
    }
    *out = {{"identity", id}, {"uuid", uuid}, {"profile", profile},
            {"routes", QString::fromLatin1(routes.toBase64())}, {"addresses", QString::fromLatin1(addresses.toBase64())},
            {"routeView", QJsonArray::fromStringList(canonicalRoutes(document.array()))},
             {"addressView", QJsonArray::fromStringList(canonicalAddresses(addressDocument.array()))},
              {"sysctls", sysctls}};
    if (allowInactive) out->insert("deviceAutoconnect", deviceAutoconnect);
    if (newProfile) {
        out->insert("newProfile", true);
        out->insert("linkUp", flags.contains(QStringLiteral("UP")));
    }
    return {};
}
QString profileArguments(const QJsonObject &profile, QStringList *args)
{
    auto properties = replacedIpv4Properties();
    if (profile.contains("ipv4.may-fail")) properties.append(directIpv4Properties());
    if (profile.contains("ipv6.method")) properties.append(routeOnlyIpv6Properties());
    for (const auto &key : properties) {
        if (!profile.value(key).isString()) return QStringLiteral("旧连接配置记录损坏。");
        *args << key << profile.value(key).toString();
    }
    return {};
}
QString setProfile(const Runner &run, const QString &uuid, const QJsonObject &profile)
{
    QStringList args{"connection", "modify", "uuid", uuid};
    const auto error = profileArguments(profile, &args);
    return error.isEmpty() ? call(run, "nmcli", args) : error;
}
QJsonObject clearedIpv4Profile()
{
    return {{"ipv4.method", "disabled"}, {"ipv4.addresses", ""}, {"ipv4.gateway", ""},
        {"ipv4.routes", ""}, {"ipv4.routing-rules", ""}, {"ipv4.route-table", "254"}, {"ipv4.route-metric", "-1"},
        {"ipv4.never-default", "yes"}, {"ipv4.dns", ""}, {"ipv4.dns-search", ""}, {"ipv4.dns-options", ""},
        {"ipv4.may-fail", "yes"}};
}
QString activate(const Runner &run, const Target &target, const QString &uuid)
{
    return call(run, "nmcli", {"--wait", "15", "connection", "up", "uuid", uuid, "ifname", target.interfaceName});
}
QString activationAddressConflict(const Runner &run, const Target &target, qint64 startedAtMs)
{
    const auto addresses = target.configuration.value("addresses").toArray();
    if (!iedOnly(target) || addresses.isEmpty()) return {};
    QByteArray output;
    // The nmcli failure reason alone does not distinguish DAD from other IP failures.
    if (!call(run, "journalctl", {"--boot", "--unit", "NetworkManager.service", "--no-pager", "--quiet",
            "--since", QStringLiteral("@%1").arg(startedAtMs / 1000), "--lines", "192", "--output", "json"}, &output).isEmpty()
        || output.size() > 1024 * 1024) return {};
    const auto names = target.configuration.value("iedNamesByAddress").toObject();
    static const QRegularExpression duplicate(QStringLiteral(R"(device \(([a-zA-Z0-9_-]+)\): IPv4 DAD result: address ([0-9.]+) is duplicate\b)"));
    QSet<QString> seen;
    QStringList details;
    for (const auto &line : output.split('\n')) {
        const auto entry = QJsonDocument::fromJson(line).object();
        bool timestampOk = false;
        const qint64 timestamp = entry.value("__REALTIME_TIMESTAMP").toString().toLongLong(&timestampOk);
        if (!timestampOk || timestamp < startedAtMs * 1000
            || entry.value("_SYSTEMD_UNIT").toString() != "NetworkManager.service")
            continue;
        const auto match = duplicate.match(entry.value("MESSAGE").toString());
        if (!match.hasMatch() || match.captured(1) != target.interfaceName) continue;
        const auto ip = match.captured(2);
        if (!addresses.contains(ip) || seen.contains(ip)) continue;
        seen.insert(ip);
        const auto name = names.value(ip).toString();
        details << (name.isEmpty() ? ip : QStringLiteral("IED %1（%2）").arg(name, ip));
    }
    if (details.isEmpty()) return {};
    if (details.size() > 8) {
        const auto additional = details.size() - 8;
        details = details.mid(0, 8);
        details << QStringLiteral("另有 %1 个地址").arg(additional);
    }
    return QStringLiteral("检测到 IPv4 地址冲突：%1。请检查占用方，或取消模拟冲突的 IED。").arg(details.join(QStringLiteral("、")));
}
QString unchangedSnapshot(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    if (!snapshot.value("addressView").isArray() || !snapshot.value("routeView").isArray())
        return QStringLiteral("旧地址或路由记录损坏。");
    QByteArray value;
    auto error = call(run, "ip", {"-j", "-4", "address", "show", "dev", target.interfaceName}, &value);
    if (!error.isEmpty()) return error;
    auto doc = QJsonDocument::fromJson(value);
    if (!doc.isArray() || QJsonArray::fromStringList(canonicalAddresses(doc.array())) != snapshot.value("addressView").toArray())
        return QStringLiteral("网卡原地址已变化，未覆盖。");
    error = call(run, "ip", {"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName}, &value);
    if (!error.isEmpty()) return error;
    doc = QJsonDocument::fromJson(value);
    if (!doc.isArray() || QJsonArray::fromStringList(canonicalRoutes(doc.array())) != snapshot.value("routeView").toArray())
        return QStringLiteral("网卡原路由已变化，未覆盖。");
    return {};
}
QStringList targetAddressCidrs(const QJsonObject &config)
{
    const auto prefix = [](const QJsonValue &mask) {
        return qCountLeadingZeroBits(~QHostAddress(mask.toString()).toIPv4Address());
    };
    QHash<QString, int> localPrefixes{{config.value("ip").toString(), int(prefix(config.value("mask")))}};
    // 旧恢复记录只为首地址配置掩码，其余地址均为 /32。
    if (config.contains("secondaryLocalIp"))
        localPrefixes.insert(config.value("secondaryLocalIp").toString(), prefix(config.value("secondaryLocalMask")));
    QStringList addresses;
    for (const auto &value : config.value("addresses").toArray()) {
        const auto ip = value.toString();
        addresses.append(ip + '/' + QString::number(localPrefixes.value(ip, 32)));
    }
    return addresses;
}
QString verifyAddresses(const Runner &run, const Target &target)
{
    QByteArray output;
    const auto error = call(run, "ip", {"-j", "-4", "address", "show", "dev", target.interfaceName}, &output);
    if (!error.isEmpty()) return error;
    const auto document = QJsonDocument::fromJson(output);
    const auto rows = document.array();
    if (!document.isArray() || rows.size() > 1) return QStringLiteral("无法回读网卡 IPv4 地址。");
    QStringList actual;
    for (const auto &value : rows.at(0).toObject().value("addr_info").toArray()) {
        const auto row = value.toObject();
        if (row.value("family") != "inet") continue;
        const auto ip = row.value("local").toString();
        actual.append(ip + '/' + QString::number(row.value("prefixlen").toInt(-1)));
    }
    auto desired = targetAddressCidrs(target.configuration);
    actual.sort();
    desired.sort();
    return actual == desired ? QString() : QStringLiteral("网卡 IPv4 地址或掩码回读与目标不一致。");
}
QJsonObject targetProfile(const Target &target, const QJsonObject &snapshot)
{
    const auto config = target.configuration;
    const auto addresses = targetAddressCidrs(config);
    const int table = directTable(target);
    const auto tableAttribute = table ? QStringLiteral(" table=%1").arg(table) : QString();
    QStringList routes;
    const auto peerGateways = config.value("peerGateways").toObject();
    for (const auto &peer : config.value("peers").toArray()) {
        const auto gateway = peerGateways.value(peer.toString()).toString();
        routes << peer.toString() + "/32" + (gateway.isEmpty() ? QString() : " " + gateway) + tableAttribute;
    }
    if (config.value("kind") == "static104") {
        auto profile = snapshot.value("replaceIpv4").toBool() ? clearedIpv4Profile() : snapshot.value("profile").toObject();
        profile.insert("ipv4.method", "manual");
        profile.insert("ipv4.addresses", addresses.join(','));
        profile.insert("ipv4.gateway", config.value("gateway"));
        if (!config.value("gateway").toString().isEmpty()) profile.insert("ipv4.never-default", "no");
        return profile;
    }
    const auto gateway = config.value("gateway").toString();
    if (!gateway.isEmpty() && !routes.contains(gateway + "/32")) routes.append(gateway + "/32");
    // Keep rules with the profile that owns the source addresses. The unnumbered
    // peers use the same routing table, but never install a rule of their own.
    const auto rules = table && !unnumbered(target) ? directRoutingRules(config.value("sources").toArray(), table) : QString();
    QJsonObject profile{{"ipv4.method", unnumbered(target) ? "disabled" : "manual"}, {"ipv4.addresses", addresses.join(',')},
        {"ipv4.gateway", gateway}, {"ipv4.routes", unnumbered(target) ? QString() : routes.join(',')}, {"ipv4.routing-rules", rules},
        {"ipv4.route-table", "254"}, {"ipv4.route-metric", "-1"}, {"ipv4.never-default", gateway.isEmpty() ? "yes" : "no"}};
    if (iedOnly(target)) {
        for (const auto &property : directIpv4Properties())
            profile.insert(property, property == "ipv4.may-fail" ? QStringLiteral("yes") : QString());
    }
    if (snapshotTracksIpv6(target, snapshot)) {
        // With no IPv4 address to finish activation, IPv6 "auto" can wait for a router
        // advertisement on a peer-to-peer link. This port only needs an IPv4 host route.
        for (const auto &property : routeOnlyIpv6Properties()) profile.insert(property, QString());
        profile.insert("ipv6.method", "ignore");
        profile.insert("ipv6.may-fail", "yes");
    }
    return profile;
}
QString managedProfileName(const QString &uuid)
{
    return QStringLiteral("PointMatchGuide-") + uuid;
}
QString checkRestoreConnection(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    if (!iedOnly(target)) return {};
    QString active;
    const auto error = profileUuid(run, target.interfaceName, &active, true);
    if (error.isEmpty() && !active.isEmpty() && active.compare(snapshot.value("uuid").toString(), Qt::CaseInsensitive) != 0)
        return QStringLiteral("网卡已启用其他连接，拒绝覆盖。");
    return error;
}
QString createdProfileState(const Runner &run, const Target &target, const QJsonObject &snapshot, bool *exists)
{
    const auto uuid = snapshot.value("uuid").toString();
    if (!iedOnly(target) || !validUuid(uuid) || !snapshot.value("linkUp").isBool())
        return QStringLiteral("新连接恢复记录损坏。");
    auto error = checkRestoreConnection(run, target, snapshot);
    if (!error.isEmpty()) return error;
    QByteArray uuids;
    error = call(run, "nmcli", {"-g", "UUID", "connection", "show"}, &uuids);
    if (!error.isEmpty()) return error;
    *exists = false;
    for (const auto &line : uuids.split('\n'))
        *exists |= QString::fromUtf8(line.trimmed()).compare(uuid, Qt::CaseInsensitive) == 0;
    if (!*exists) return {};
    for (const auto &property : {QStringLiteral("connection.id"), QStringLiteral("connection.interface-name")}) {
        QByteArray value;
        error = call(run, "nmcli", {"-g", property, "connection", "show", "uuid", uuid}, &value);
        if (!error.isEmpty()) return error;
        if (QString::fromUtf8(value).trimmed() != (property == "connection.id" ? managedProfileName(uuid) : target.interfaceName))
            return QStringLiteral("新建连接已被外部修改。");
    }
    QJsonObject profile;
    error = readProfile(run, uuid, &profile, true);
    return error.isEmpty() && profile != targetProfile(target, snapshot)
        ? QStringLiteral("新建连接的 IPv4 配置已被外部修改。") : error;
}
QString prepare(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    auto error = targetError(target);
    const bool newProfile = snapshot.value("newProfile").toBool();
    if (error.isEmpty())
        error = checkIdentity(run, target, snapshot, newProfile ? IdentityCheck::Device : IdentityCheck::ActiveConnection);
    QJsonObject profile;
    const auto uuid = snapshot.value("uuid").toString();
    if (error.isEmpty() && newProfile) {
        bool exists = false;
        error = createdProfileState(run, target, snapshot, &exists);
        if (error.isEmpty() && exists) error = QStringLiteral("待创建的网卡连接已存在，未覆盖。");
        if (error.isEmpty()) error = idleEthernet(run, target.interfaceName);
    } else if (error.isEmpty()) {
        error = readExistingProfile(run, target, snapshot, &profile);
        if (error.isEmpty() && !profilesEqual(profile, snapshot.value("profile").toObject()))
            error = QStringLiteral("原连接配置已变化，未覆盖。");
    }
    if (error.isEmpty()) error = unchangedSnapshot(run, target, snapshot);
    if (!error.isEmpty()) return error;
    if (snapshot.contains("deviceAutoconnect")) {
        error = quiesceConnection(run, target, snapshot, true);
        if (!error.isEmpty()) return error;
    }
    if (newProfile) {
        QStringList args{"connection", "add", "save", "no", "type", "ethernet", "ifname", target.interfaceName,
                         "con-name", managedProfileName(uuid), "connection.uuid", uuid,
                         "connection.autoconnect", "no", "ipv6.method", "ignore"};
        error = profileArguments(targetProfile(target, snapshot), &args);
        if (error.isEmpty()) error = call(run, "nmcli", args);
    } else {
        if (snapshot.contains("deviceAutoconnect")) error = checkExclusiveConnection(run, target.interfaceName, uuid);
        if (error.isEmpty()) error = setProfile(run, uuid, targetProfile(target, snapshot));
    }
    if (error.isEmpty()) error = call(run, "ip", {"-4", "address", "flush", "dev", target.interfaceName});
    if (error.isEmpty()) error = call(run, "ip", {"-4", "route", "flush", "table", "all", "dev", target.interfaceName});
    return error;
}
QString verifyCleared(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    auto error = checkIdentity(run, target, snapshot, IdentityCheck::Device);
    if (error.isEmpty()) {
        error = snapshot.value("replaceIpv4").toBool() ? keepReplacementInactive(run, target.interfaceName)
                                                       : requireInactiveDevice(run, target.interfaceName);
    }
    QByteArray output;
    if (error.isEmpty()) error = call(run, "ip", {"-j", "-4", "address", "show", "dev", target.interfaceName}, &output);
    if (!error.isEmpty()) return error;
    const auto addresses = QJsonDocument::fromJson(output);
    if (!addresses.isArray() || addresses.array().size() > 1)
        return QStringLiteral("无法确认 IPv4 地址已清空，未激活新配置。");
    for (const auto &device : addresses.array()) {
        const auto entries = device.toObject().value("addr_info");
        if (!entries.isArray())
            return QStringLiteral("无法确认 IPv4 地址已清空，未激活新配置。");
        if (!entries.toArray().isEmpty())
            return QStringLiteral("清理后仍有 IPv4 地址，未激活新配置。");
    }
    error = call(run, "ip", {"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName}, &output);
    if (!error.isEmpty()) return error;
    const auto routes = QJsonDocument::fromJson(output);
    if (!routes.isArray()) return QStringLiteral("无法确认 IPv4 路由已清空，未激活新配置。");
    if (!routes.array().isEmpty()) return QStringLiteral("清理后仍有 IPv4 路由，未激活新配置。");
    return {};
}
QString activateTarget(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    const auto uuid = snapshot.value("uuid").toString();
    const auto startedAtMs = QDateTime::currentMSecsSinceEpoch();
    auto error = activate(run, target, uuid);
    // An activation can succeed through IPv6 even if IPv4 DAD failed.
    if (error.isEmpty() && iedOnly(target) && !unnumbered(target)) {
        error = checkIdentity(run, target, snapshot, IdentityCheck::ActiveLink);
        if (!error.isEmpty()) return error;
        error = verifyAddresses(run, target);
    }
    if (!error.isEmpty()) {
        const auto conflict = activationAddressConflict(run, target, startedAtMs);
        return QStringLiteral("网卡 %1 激活失败：%2").arg(target.interfaceName, conflict.isEmpty() ? error : conflict);
    }
    if (error.isEmpty() && unnumbered(target)) {
        // NetworkManager's baseline version requires an address for manual IPv4.
        for (const auto &peer : target.configuration.value("peers").toArray()) {
            QStringList args{"-4", "route", "add", peer.toString() + "/32",
                             "dev", target.interfaceName, "scope", "link", "proto", "static"};
            if (directTable(target)) args << "table" << QString::number(directTable(target));
            error = call(run, "ip", args);
            if (!error.isEmpty()) break;
        }
    }
    if (error.isEmpty() && target.configuration.value("direct").toBool()) {
        const auto base = QStringLiteral("net.ipv4.conf.") + target.interfaceName;
        for (const auto &entry : {base + ".arp_ignore=0",
                                   base + ".arp_announce=2", base + ".arp_filter=1"}) {
            error = call(run, "sysctl", {"-w", entry});
            if (!error.isEmpty()) break;
        }
    }
    return error;
}
QString apply(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    const bool newProfile = snapshot.value("newProfile").toBool();
    const bool tracksAutoconnect = snapshot.contains("deviceAutoconnect");
    auto error = checkIdentity(run, target, snapshot, newProfile || tracksAutoconnect ? IdentityCheck::Device : IdentityCheck::ActiveConnection);
    QJsonObject profile;
    const auto uuid = snapshot.value("uuid").toString();
    if (error.isEmpty() && newProfile) {
        bool exists = false;
        error = createdProfileState(run, target, snapshot, &exists);
        if (error.isEmpty() && !exists) error = QStringLiteral("新建的网卡连接已消失。");
    } else if (error.isEmpty()) {
        error = readExistingProfile(run, target, snapshot, &profile);
        if (error.isEmpty() && profile != targetProfile(target, snapshot))
            error = QStringLiteral("网卡目标连接配置已变化，未应用。");
    }
    if (error.isEmpty() && tracksAutoconnect) error = checkExclusiveConnection(run, target.interfaceName, uuid);
    if (error.isEmpty() && tracksAutoconnect) error = requireInactiveDevice(run, target.interfaceName);
    if (error.isEmpty()) error = activateTarget(run, target, snapshot);
    return error.isEmpty() ? restoreDeviceAutoconnect(run, target, snapshot) : error;
}
QString clearForRestore(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    auto error = targetError(target);
    if (error.isEmpty() && snapshot.contains("deviceAutoconnect")
        && (!iedOnly(target) || !snapshot.value("deviceAutoconnect").isBool()))
        return QStringLiteral("网卡自动连接恢复记录损坏。");
    if (error.isEmpty()) error = checkIdentity(run, target, snapshot, IdentityCheck::Device);
    if (error.isEmpty() && snapshot.value("newProfile").toBool()) {
        bool exists = false;
        error = createdProfileState(run, target, snapshot, &exists);
    } else if (error.isEmpty()) {
        QJsonObject profile;
        error = checkRestoreConnection(run, target, snapshot);
        if (error.isEmpty() && snapshot.contains("deviceAutoconnect"))
            error = checkExclusiveConnection(run, target.interfaceName, snapshot.value("uuid").toString());
        if (error.isEmpty()) error = readExistingProfile(run, target, snapshot, &profile);
        if (error.isEmpty() && !profilesEqual(profile, snapshot.value("profile").toObject()) && profile != targetProfile(target, snapshot))
            error = QStringLiteral("连接配置已被外部修改，停止恢复。");
    }
    if (!error.isEmpty()) return error;
    if (!snapshot.value("addressView").isArray() || !snapshot.value("routeView").isArray())
        return QStringLiteral("网络恢复记录不完整。");
    QSet<QString> oldAddresses, oldRoutes, targetAddresses, peers;
    for (const auto &v : snapshot.value("addressView").toArray()) oldAddresses.insert(v.toString());
    for (const auto &v : snapshot.value("routeView").toArray()) oldRoutes.insert(v.toString());
    for (const auto &v : target.configuration.value("addresses").toArray()) targetAddresses.insert(v.toString());
    for (const auto &v : target.configuration.value("peers").toArray()) peers.insert(v.toString());
    if (!target.configuration.value("gateway").toString().isEmpty())
        peers.insert(target.configuration.value("gateway").toString());
    QByteArray output;
    error = call(run, "ip", {"-j", "-4", "address", "show", "dev", target.interfaceName}, &output);
    auto doc = QJsonDocument::fromJson(output);
    if (!error.isEmpty()) return error;
    if (!doc.isArray() || doc.array().size() > 1) return QStringLiteral("无法检查恢复前的地址。");
    for (const auto &encoded : canonicalAddresses(doc.array())) {
        const auto row = QJsonDocument::fromJson(encoded.toUtf8()).object();
        if (!oldAddresses.contains(encoded) && !targetAddresses.contains(row.value("local").toString()))
            return QStringLiteral("网卡出现外部 IPv4 地址，停止恢复。");
    }
    error = call(run, "ip", {"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName}, &output);
    doc = QJsonDocument::fromJson(output);
    if (!error.isEmpty()) return error;
    if (!doc.isArray()) return QStringLiteral("无法检查恢复前的路由。");
    for (const auto &encoded : canonicalRoutes(doc.array())) {
        if (oldRoutes.contains(encoded)) continue;
        const auto row = QJsonDocument::fromJson(encoded.toUtf8()).object();
        auto destination = row.value("dst").toString();
        if (destination.endsWith("/32")) destination.chop(3);
        const bool staticDefault = destination == "default" && row.value("gateway") == target.configuration.value("gateway")
            && !target.configuration.value("gateway").toString().isEmpty();
        const auto plannedGateway = target.configuration.value("peerGateways").toObject().value(destination).toString();
        const bool plannedGatewayRoute = peers.contains(destination) && !plannedGateway.isEmpty()
            && row.value("gateway").toString() == plannedGateway && !row.contains("nexthops");
        if (!staticDefault && !plannedGatewayRoute && (row.contains("gateway") || row.contains("nexthops")
            || (row.value("protocol") != "kernel" && !peers.contains(destination)))
           )
            return QStringLiteral("网卡出现外部路由，停止恢复。");
    }
    if (snapshot.contains("deviceAutoconnect")) error = quiesceConnection(run, target, snapshot, false);
    if (error.isEmpty()) error = call(run, "ip", {"-4", "address", "flush", "dev", target.interfaceName});
    if (error.isEmpty()) error = call(run, "ip", {"-4", "route", "flush", "table", "all", "dev", target.interfaceName});
    return error;
}
QString restore(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    auto error = targetError(target);
    if (error.isEmpty()) error = checkIdentity(run, target, snapshot, IdentityCheck::Device);
    const auto uuid = snapshot.value("uuid").toString();
    if (!validUuid(uuid)) return QStringLiteral("连接恢复记录损坏。");
    const auto routes = QByteArray::fromBase64(snapshot.value("routes").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    const auto addresses = QByteArray::fromBase64(snapshot.value("addresses").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (routes.isEmpty() || addresses.isEmpty()) return QStringLiteral("地址或路由恢复记录损坏。");
    const bool newProfile = snapshot.value("newProfile").toBool();
    QJsonObject currentProfile;
    bool created = false;
    if (error.isEmpty() && newProfile) {
        error = createdProfileState(run, target, snapshot, &created);
    } else if (error.isEmpty()) {
        error = checkRestoreConnection(run, target, snapshot);
        if (error.isEmpty() && snapshot.contains("deviceAutoconnect"))
            error = checkExclusiveConnection(run, target.interfaceName, uuid);
        if (error.isEmpty()) error = readExistingProfile(run, target, snapshot, &currentProfile);
    }
    if (error.isEmpty() && !newProfile && !profilesEqual(currentProfile, snapshot.value("profile").toObject())
        && currentProfile != targetProfile(target, snapshot))
        error = QStringLiteral("连接配置已被外部修改，停止恢复。");
    // 若配置未修改且现况与快照不同，无法区分外部变更与中断的恢复；
    // 不得通过清空网卡覆盖它，保留恢复记录供人工检查。
    if (error.isEmpty() && !newProfile && profilesEqual(currentProfile, snapshot.value("profile").toObject()) && !snapshot.value("staged").toBool())
        return unchangedSnapshot(run, target, snapshot);
    if (error.isEmpty() && !newProfile) error = setProfile(run, uuid, snapshot.value("profile").toObject());
    if (error.isEmpty() && newProfile && created) error = call(run, "nmcli", {"connection", "delete", "uuid", uuid});
    if (error.isEmpty()) error = call(run, "ip", {"-4", "address", "flush", "dev", target.interfaceName});
    if (error.isEmpty()) error = call(run, "ip", {"-4", "route", "flush", "table", "all", "dev", target.interfaceName});
    if (error.isEmpty() && !newProfile) error = activate(run, target, uuid);
    if (error.isEmpty() && newProfile) {
        QString active;
        error = profileUuid(run, target.interfaceName, &active, true);
        if (error.isEmpty() && !active.isEmpty()) error = QStringLiteral("网卡启用了其他连接，停止恢复。");
        if (error.isEmpty())
            error = call(run, "ip", {"link", "set", "dev", target.interfaceName, snapshot.value("linkUp").toBool() ? "up" : "down"});
    }
    if (error.isEmpty()) error = call(run, "ip", {"-4", "address", "restore"}, nullptr, addresses);
    // 重连后 NetworkManager 的自动路由 metric 可能改变，先清除新路由再恢复快照。
    if (error.isEmpty()) error = checkRoutesBeforeRestore(run, target, snapshot);
    if (error.isEmpty()) error = call(run, "ip", {"-4", "route", "flush", "table", "all", "dev", target.interfaceName});
    if (error.isEmpty()) error = call(run, "ip", {"-4", "route", "restore"}, nullptr, routes);
    if (error.isEmpty() && target.configuration.value("direct").toBool()) {
        const auto sysctls = snapshot.value("sysctls").toObject();
        const auto base = QStringLiteral("net.ipv4.conf.") + target.interfaceName;
        for (const auto &key : {base + ".arp_filter", base + ".arp_announce", base + ".arp_ignore"}) {
            const int number = sysctls.value(key).toInt(-1);
            const int maximum = key.endsWith("arp_ignore") ? 8 : key.endsWith("arp_announce") ? 2 : 1;
            if (number < 0 || number > maximum) { error = QStringLiteral("ARP 恢复记录损坏。"); break; }
            error = call(run, "sysctl", {"-w", key + '=' + QString::number(number)});
            int actual = -1;
            if (error.isEmpty()) error = readSysctl(run, key, &actual);
            if (error.isEmpty() && actual != number) error = QStringLiteral("恢复后的 ARP 设置回读不一致。");
            if (!error.isEmpty()) break;
        }
    }
    QJsonObject profile;
    if (error.isEmpty() && !newProfile) error = readExistingProfile(run, target, snapshot, &profile);
    if (error.isEmpty() && !newProfile && !profilesEqual(profile, snapshot.value("profile").toObject()))
        error = QStringLiteral("恢复后的 NetworkManager 配置与快照不一致。");
    QByteArray view;
    if (error.isEmpty() && (!snapshot.value("addressView").isArray() || !snapshot.value("routeView").isArray()))
        error = QStringLiteral("地址或路由校验记录损坏。");
    if (error.isEmpty()) error = call(run, "ip", {"-j", "-4", "address", "show", "dev", target.interfaceName}, &view);
    if (error.isEmpty()) {
        const auto doc = QJsonDocument::fromJson(view);
        if (!doc.isArray() || QJsonArray::fromStringList(canonicalAddresses(doc.array())) != snapshot.value("addressView").toArray())
            error = QStringLiteral("恢复后的网卡地址与快照不一致。");
    }
    if (error.isEmpty()) error = call(run, "ip", {"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName}, &view);
    if (error.isEmpty()) {
        const auto doc = QJsonDocument::fromJson(view);
        if (!doc.isArray() || QJsonArray::fromStringList(canonicalRoutes(doc.array())) != snapshot.value("routeView").toArray())
            error = QStringLiteral("恢复后的网卡路由与快照不一致。");
    }
    return error.isEmpty() ? restoreDeviceAutoconnect(run, target, snapshot) : error;
}
QString verify(const Runner &run, const Target &target, const QJsonObject &snapshot)
{
    auto error = checkIdentity(run, target, snapshot, IdentityCheck::ActiveLink);
    if (error.isEmpty()) error = verifyAddresses(run, target);
    if (!error.isEmpty()) return error;
    const int table = directTable(target);
    QByteArray output;
    const auto config = target.configuration;
    QStringList routeList{"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName};
    if (table) routeList.prepend("-N");
    error = call(run, "ip", routeList, &output);
    if (!error.isEmpty()) return error;
    const auto routeView = QJsonDocument::fromJson(output);
    if (!routeView.isArray()) return QStringLiteral("无法回读网卡全部 IPv4 路由。");
    if (config.value("kind") == "static104") {
        QJsonObject actualProfile;
        error = readProfile(run, snapshot.value("uuid").toString(), &actualProfile, snapshot.value("replaceIpv4").toBool());
        if (!error.isEmpty()) return error;
        if (!profilesEqual(actualProfile, targetProfile(target, snapshot)))
            return QStringLiteral("104 网卡连接配置回读与目标不一致。");
        const auto gateway = config.value("gateway").toString();
        bool foundGateway = gateway.isEmpty();
        for (const auto &value : routeView.array()) {
            const auto row = value.toObject();
            if (!value.isObject() || row.contains("nexthops")) return QStringLiteral("无法确认 104 网关路由。");
            if (row.value("dst").toString() != "default") continue;
            if (row.value("gateway").toString() != gateway)
                return QStringLiteral("104 网关路由回读不一致。");
            foundGateway = true;
        }
        return foundGateway ? QString() : QStringLiteral("104 网关路由尚未应用。");
    }
    QSet<QString> wantedRoutes;
    const auto peerGateways = config.value("peerGateways").toObject();
    for (const auto &peer : config.value("peers").toArray()) wantedRoutes.insert(peer.toString());
    const auto gateway = config.value("gateway").toString();
    if (!gateway.isEmpty()) wantedRoutes.insert(gateway);
    QSet<QString> foundRoutes;
    bool foundDefault = gateway.isEmpty();
    for (const auto &value : routeView.array()) {
        const auto route = value.toObject();
        if (!value.isObject() || route.contains("nexthops"))
            return QStringLiteral("网卡仍有不属于目标配置的路由。");
        if (route.value("dst") == "default" && !gateway.isEmpty() && route.value("gateway") == gateway) {
            foundDefault = true; continue;
        }
        if (route.value("protocol") == "kernel" || (table && route.value("protocol").toVariant().toUInt() == 2)) {
            if (route.contains("gateway")) return QStringLiteral("网卡仍有不属于目标配置的路由。");
            continue;
        }
        auto destination = route.value("dst").toString();
        if (destination.endsWith("/32")) destination.chop(3);
        if (!wantedRoutes.contains(destination)
            || route.value("gateway").toString() != peerGateways.value(destination).toString()
            || (table && reportedTable(route) != uint(table)))
            return QStringLiteral("网卡仍有不属于目标配置的路由。");
        foundRoutes.insert(destination);
    }
    if (foundRoutes != wantedRoutes || !foundDefault) return QStringLiteral("接收方或默认网关路由尚未完整应用。");
    if (config.value("direct").toBool()) {
        const auto base = QStringLiteral("net.ipv4.conf.") + target.interfaceName;
        const QMap<QString, int> expected{{"net.ipv4.conf.all.arp_ignore", 0}, {base + ".arp_ignore", 0},
                                          {base + ".arp_announce", 2}, {base + ".arp_filter", 1}};
        for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
            int actualValue = -1;
            error = readSysctl(run, it.key(), &actualValue);
            if (!error.isEmpty()) return error;
            if (actualValue != it.value()) return QStringLiteral("直连 ARP 设置回读不一致：") + it.key();
        }
    }
    for (const auto &peer : config.value("peers").toArray()) for (const auto &source : config.value("sources").toArray()) {
        QStringList lookup{"-j", "-4", "route", "get", peer.toString(), "from", source.toString()};
        if (table) lookup.prepend("-N");
        error = call(run, "ip", lookup, &output);
        if (!error.isEmpty()) return error;
        const auto route = QJsonDocument::fromJson(output).array();
        const auto selected = route.at(0).toObject();
        if (route.size() != 1 || selected.value("dev") != target.interfaceName
            || selected.value("gateway").toString() != peerGateways.value(peer.toString()).toString()
            || (table && reportedTable(selected) != uint(table)))
            return QStringLiteral("接收方 %1 的回程路由不符合目标网卡。").arg(peer.toString());
    }
    return {};
}

struct EthernetProfile {
    QString uuid, interfaceName, mac, name;
    bool belongsTo(const QString &card, const QString &permanentMac) const
    {
        if (!interfaceName.isEmpty() && interfaceName != card) return false;
        if (!mac.isEmpty() && mac.compare(permanentMac, Qt::CaseInsensitive) != 0) return false;
        return !interfaceName.isEmpty() || !mac.isEmpty();
    }
    bool temporary() const { return name == managedProfileName(uuid); }
};
QString readEthernetProfile(const Runner &run, EthernetProfile *profile)
{
    QByteArray output;
    const auto error = call(run, "nmcli", {"-e", "no", "-g", "connection.interface-name,802-3-ethernet.mac-address,connection.id",
        "connection", "show", "uuid", profile->uuid}, &output);
    if (!error.isEmpty()) return error;
    const auto rows = output.split('\n');
    if (rows.size() != 4 || !rows.last().isEmpty()) return QStringLiteral("无法确认已保存连接的网卡绑定。");
    const auto field = [&](qsizetype index) {
        const auto text = QString::fromUtf8(rows.at(index)).trimmed();
        return text == "--" ? QString() : text;
    };
    profile->interfaceName = field(0);
    profile->mac = field(1);
    profile->name = QString::fromUtf8(rows.at(2));
    return profile->name.isEmpty() ? QStringLiteral("无法读取已保存连接名称。") : QString();
}
QString ethernetProfiles(const Runner &run, QVector<EthernetProfile> *profiles)
{
    QByteArray output;
    const auto error = call(run, "nmcli", {"-g", "UUID,TYPE", "connection", "show"}, &output);
    if (!error.isEmpty()) return error;
    for (const auto &row : output.split('\n')) {
        if (row.trimmed().isEmpty()) continue;
        const auto columns = row.trimmed().split(':');
        if (columns.size() != 2 || !validUuid(QString::fromUtf8(columns.at(0))))
            return QStringLiteral("无法确认 NetworkManager 保存的连接列表。");
        if (columns.at(1) != "802-3-ethernet" && columns.at(1) != "ethernet") continue;
        EthernetProfile profile{QString::fromUtf8(columns.at(0))};
        const auto detailError = readEthernetProfile(run, &profile);
        if (!detailError.isEmpty()) return detailError;
        profiles->append(profile);
    }
    return {};
}

struct Ipv4Replacement {
    QJsonObject context;
    QString activeUuid, permanentMac;
    QVector<EthernetProfile> profiles;
};
QString inspectReplacement(const Runner &run, const Target &target, const QVector<EthernetProfile> &profiles,
                           Ipv4Replacement *replacement)
{
    QJsonObject id;
    QJsonArray flags;
    QByteArray type;
    auto error = identity(run, target, &id, &flags, &replacement->permanentMac, true);
    if (error.isEmpty()) id.insert("mac", replacement->permanentMac);
    if (error.isEmpty()) error = checkDirectCarrier(target, flags);
    if (error.isEmpty()) error = call(run, "nmcli", {"-g", "GENERAL.TYPE", "device", "show", target.interfaceName}, &type);
    if (error.isEmpty() && type.trimmed() != "ethernet")
        error = QStringLiteral("只清理 NetworkManager 管理的以太网卡。");
    if (error.isEmpty()) error = profileUuid(run, target.interfaceName, &replacement->activeUuid, true);
    if (error.isEmpty() && replacement->activeUuid.isEmpty()) error = idleEthernet(run, target.interfaceName);
    if (error.isEmpty() && !replacement->activeUuid.isEmpty()) {
        QString path;
        error = activeConnectionPath(run, target.interfaceName, replacement->activeUuid, &path);
        if (error.isEmpty() && path.isEmpty()) error = QStringLiteral("网卡活动连接已变化，未清理。");
    }
    QByteArray routes;
    if (error.isEmpty()) error = call(run, "ip", {"-j", "-4", "route", "show", "table", "all", "dev", target.interfaceName}, &routes);
    if (!error.isEmpty()) return error;
    const auto document = QJsonDocument::fromJson(routes);
    if (!document.isArray()) return QStringLiteral("无法检查网卡 IPv4 路由。");
    for (const auto &route : document.array()) {
        if (!route.isObject() || route.toObject().contains("nexthops"))
            return QStringLiteral("网卡存在无法独立清理的多路径路由。");
    }
    QString chosen;
    for (const auto &profile : profiles) {
        if (!profile.belongsTo(target.interfaceName, replacement->permanentMac)) continue;
        error = checkExclusiveConnection(run, target.interfaceName, profile.uuid);
        if (!error.isEmpty()) return error;
        replacement->profiles.append(profile);
        if (!profile.temporary() && (chosen.isEmpty() || profile.uuid.compare(replacement->activeUuid, Qt::CaseInsensitive) == 0))
            chosen = profile.uuid;
    }
    if (iedOnly(target)) {
        int globalArp = 0;
        error = readSysctl(run, QStringLiteral("net.ipv4.conf.all.arp_ignore"), &globalArp);
        if (!error.isEmpty()) return error;
        if (globalArp != 0) return QStringLiteral("系统全局 ARP 设置不允许直连，未修改系统设置。");
    }
    replacement->context = {{"identity", id}, {"replaceIpv4", true}, {"newProfile", chosen.isEmpty()},
        {"uuid", chosen.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : chosen}};
    if (!chosen.isEmpty() && unnumbered(target))
        replacement->context.insert("profile", QJsonObject{{"ipv6.method", ""}});
    return {};
}
QString clearReplacement(const Runner &run, const Target &target, const Ipv4Replacement &replacement)
{
    auto error = checkIdentity(run, target, replacement.context, IdentityCheck::Device);
    QString path;
    if (error.isEmpty() && !replacement.activeUuid.isEmpty())
        error = activeConnectionPath(run, target.interfaceName, replacement.activeUuid, &path);
    // Keep the explicit device pause when the new activation clears the manual-disconnect block.
    if (error.isEmpty() && !path.isEmpty()) error = pauseDeviceAutoconnect(run, target.interfaceName);
    // Device disconnect blocks automatic reactivation as part of deactivation.
    if (error.isEmpty() && !path.isEmpty())
        error = call(run, "nmcli", {"--wait", "15", "device", "disconnect", target.interfaceName});
    if (error.isEmpty()) error = checkIdentity(run, target, replacement.context, IdentityCheck::Device);
    if (error.isEmpty()) error = keepReplacementInactive(run, target.interfaceName);
    if (!error.isEmpty()) return error;

    const auto cleared = clearedIpv4Profile();
    for (const auto &profile : replacement.profiles) {
        EthernetProfile current{profile.uuid};
        error = readEthernetProfile(run, &current);
        if (error.isEmpty() && (!current.belongsTo(target.interfaceName, replacement.permanentMac)
            || current.temporary() != profile.temporary()))
            error = QStringLiteral("保存的连接已改变，未清除。");
        if (error.isEmpty()) error = checkExclusiveConnection(run, target.interfaceName, profile.uuid);
        if (error.isEmpty() && profile.temporary()) {
            error = call(run, "nmcli", {"connection", "delete", "uuid", profile.uuid});
        } else if (error.isEmpty()) {
            error = setProfile(run, profile.uuid, cleared);
            QJsonObject actual;
            if (error.isEmpty()) error = readProfile(run, profile.uuid, &actual, true);
            if (error.isEmpty() && actual != cleared) error = QStringLiteral("旧连接仍有保存的 IPv4 配置。");
        }
        if (!error.isEmpty()) return error;
    }
    error = call(run, "ip", {"-4", "address", "flush", "dev", target.interfaceName});
    if (error.isEmpty()) error = call(run, "ip", {"-4", "route", "flush", "table", "all", "dev", target.interfaceName});
    return error;
}
QString applyReplacement(const Runner &run, const Target &target, const Ipv4Replacement &replacement)
{
    const auto &context = replacement.context;
    auto error = checkIdentity(run, target, context, IdentityCheck::Device);
    if (error.isEmpty()) error = keepReplacementInactive(run, target.interfaceName);
    if (!error.isEmpty()) return error;
    const auto uuid = context.value("uuid").toString();
    const auto profile = targetProfile(target, context);
    if (context.value("newProfile").toBool()) {
        QStringList args{"connection", "add", "save", "no", "type", "ethernet", "ifname", target.interfaceName,
                         "con-name", managedProfileName(uuid), "connection.uuid", uuid,
                         "connection.autoconnect", "no", "ipv6.method", "ignore"};
        error = profileArguments(profile, &args);
        if (error.isEmpty()) error = call(run, "nmcli", args);
    } else {
        EthernetProfile existing{uuid};
        error = readEthernetProfile(run, &existing);
        if (error.isEmpty() && !existing.belongsTo(target.interfaceName, replacement.permanentMac))
            error = QStringLiteral("保存的连接已改变，未写入新配置。");
        if (error.isEmpty()) error = checkExclusiveConnection(run, target.interfaceName, uuid);
        if (error.isEmpty()) error = setProfile(run, uuid, profile);
    }
    if (error.isEmpty()) error = keepReplacementInactive(run, target.interfaceName);
    if (error.isEmpty()) error = activateTarget(run, target, context);
    if (error.isEmpty()) error = pauseDeviceAutoconnect(run, target.interfaceName);
    return error;
}
}

QString LinuxInterfaceRebuild::replaceIpv4(const QVector<Target> &targets, const Runner &run,
                                           const std::function<QString()> &beforeClear)
{
    if (!run || targets.isEmpty() || targets.size() > 32) return QStringLiteral("目标网卡列表无效。");
    const bool static104 = targets.first().configuration.value("kind") == "static104";
    QSet<QString> selected;
    for (const auto &target : targets) {
        const auto error = targetError(target);
        if (!error.isEmpty()) return error;
        if (selected.contains(target.interfaceName) || (static104 ? target.configuration.value("kind") != "static104" : !iedOnly(target)))
            return QStringLiteral("所选网卡重复或混用了不同网络方案。");
        selected.insert(target.interfaceName);
    }
    QVector<EthernetProfile> profiles;
    auto error = ethernetProfiles(run, &profiles);
    if (!error.isEmpty()) return error;
    QVector<Ipv4Replacement> replacements(targets.size());
    QSet<QString> assignedProfiles;
    for (qsizetype i = 0; i < targets.size(); ++i) {
        error = inspectReplacement(run, targets.at(i), profiles, &replacements[i]);
        if (!error.isEmpty()) return QStringLiteral("网卡 %1：%2").arg(targets.at(i).interfaceName, error);
        for (const auto &profile : replacements.at(i).profiles) {
            if (assignedProfiles.contains(profile.uuid)) return QStringLiteral("多个网卡关联同一连接，未清理。");
            assignedProfiles.insert(profile.uuid);
        }
    }
    if (beforeClear) {
        error = beforeClear();
        if (!error.isEmpty()) return error;
    }
    const auto runStage = [&](const auto &operation) {
        for (qsizetype i = 0; i < targets.size(); ++i) {
            const auto &target = targets.at(i);
            const auto stageError = operation(target, replacements.at(i));
            if (!stageError.isEmpty()) return QStringLiteral("网卡 %1：%2").arg(target.interfaceName, stageError);
        }
        return QString();
    };
    error = runStage([&](const auto &target, const auto &state) { return clearReplacement(run, target, state); });
    if (error.isEmpty())
        error = runStage([&](const auto &target, const auto &state) { return verifyCleared(run, target, state.context); });
    if (error.isEmpty())
        error = runStage([&](const auto &target, const auto &state) { return applyReplacement(run, target, state); });
    if (error.isEmpty())
        error = runStage([&](const auto &target, const auto &state) { return verify(run, target, state.context); });
    return error;
}

NetworkInterfaceRebuild::Backend LinuxInterfaceRebuild::backend(const Runner &run)
{
    NetworkInterfaceRebuild::Backend result;
    result.snapshot = [run](const auto &target, auto *out) { return snapshot(run, target, out); };
    result.prepare = [run](const auto &target, const auto &old) { return prepare(run, target, old); };
    result.verifyCleared = [run](const auto &target, const auto &old) { return iedOnly(target) ? verifyCleared(run, target, old) : QString(); };
    result.clearForRestore = [run](const auto &target, const auto &old) { return clearForRestore(run, target, old); };
    result.apply = [run](const auto &target, const auto &old) { return apply(run, target, old); };
    result.restore = [run](const auto &target, const auto &old) { return restore(run, target, old); };
    result.verify = [run](const auto &target, const auto &old) { return verify(run, target, old); };
    return result;
}

QString LinuxInterfaceRebuild::validateAddressOwnership(const QVector<Target> &targets, const Runner &run)
{
    if (!run || targets.isEmpty() || targets.size() > 32) return QStringLiteral("目标网卡列表无效。");
    QMap<QString, QString> owners;
    QSet<QString> peers;
    QSet<QString> selectedCards;
    for (const auto &target : targets) {
        const auto error = targetError(target);
        if (!error.isEmpty()) return error;
        selectedCards.insert(target.interfaceName);
        for (const auto &value : target.configuration.value("addresses").toArray()) {
            const auto ip = value.toString();
            if (owners.contains(ip)) return QStringLiteral("多个网卡目标使用同一 IP：") + ip;
            owners.insert(ip, target.interfaceName);
        }
        for (const auto &value : target.configuration.value("peers").toArray()) peers.insert(value.toString());
    }
    QByteArray output;
    const auto error = call(run, "ip", {"-j", "-4", "address", "show"}, &output);
    if (!error.isEmpty()) return error;
    const auto document = QJsonDocument::fromJson(output);
    if (!document.isArray()) return QStringLiteral("无法读取本机全部 IPv4 地址。");
    for (const auto &value : document.array()) {
        const auto link = value.toObject();
        const auto card = link.value("ifname").toString();
        if (!value.isObject() || card.isEmpty() || !link.value("addr_info").isArray())
            return QStringLiteral("本机 IPv4 地址列表不完整。");
        for (const auto &address : link.value("addr_info").toArray()) {
            const auto ip = address.toObject().value("local").toString();
            if (peers.contains(ip) && !selectedCards.contains(card))
                return QStringLiteral("接收方 IP %1 已用于本机网卡 %2。").arg(ip, card);
            if (owners.contains(ip) && owners.value(ip) != card && !selectedCards.contains(card))
                return QStringLiteral("目标 IP %1 已属于其他网卡 %2，请先检查地址冲突。").arg(ip, card);
        }
    }
    return {};
}

QString LinuxInterfaceRebuild::assignDirectRoutingTable(QVector<Target> *targets, const Runner &run)
{
    if (!targets || !run) return QStringLiteral("回程路由方案无效。");
    if (std::none_of(targets->cbegin(), targets->cend(), iedOnly)) return {};
    if (!std::all_of(targets->cbegin(), targets->cend(), iedOnly))
        return QStringLiteral("不能混用 IED 直连与其他网络方案。");

    QSet<uint> occupied;
    for (const QStringList &query : {QStringList{"rule", "show"}, QStringList{"route", "show", "table", "all"}}) {
        QByteArray output;
        const auto error = call(run, "ip", QStringList{"-N", "-j", "-4"} + query, &output);
        if (!error.isEmpty()) return error;
        const auto rows = QJsonDocument::fromJson(output);
        if (!rows.isArray()) return QStringLiteral("无法检查已使用的 IPv4 路由表。");
        for (const auto &row : rows.array()) {
            if (!row.isObject()) return QStringLiteral("无法检查已使用的 IPv4 路由表。");
            const auto object = row.toObject();
            if (object.contains("table")) {
                bool ok = false;
                const auto table = reportedTable(object, &ok);
                if (!ok) return QStringLiteral("无法识别已使用的 IPv4 路由表编号。");
                occupied.insert(table);
            }
        }
    }
    for (int table = firstDirectTable; table <= lastDirectTable; ++table) {
        if (occupied.contains(uint(table))) continue;
        for (auto &target : *targets) target.configuration.insert("directRouteTable", table);
        return {};
    }
    return QStringLiteral("没有未占用的 IED 直连回程路由表。");
}

QString LinuxInterfaceRebuild::partitionLegacyState(const QJsonObject &input, const QStringList &selectedCards,
                                                     QJsonObject *remaining, bool keepGlobalParameters)
{
    if (!remaining || selectedCards.isEmpty()) return QStringLiteral("旧网络记录转换参数不完整。");
    QSet<QString> cards;
    for (const auto &card : selectedCards) {
        static const QRegularExpression pattern(QStringLiteral("^[a-zA-Z0-9_-]{1,15}$"));
        if (!pattern.match(card).hasMatch() || cards.contains(card)) return QStringLiteral("网卡列表无效。");
        cards.insert(card);
    }
    const auto state = input.isEmpty() ? QJsonObject{{"version", 1}, {"phase", "committed"}, {"resources", QJsonArray{}}} : input;
    if (state.value("phase") != "committed" || !ManagedNetworkRecovery::fromState(state).known)
        return QStringLiteral("旧网络记录未完成或损坏，请先恢复。");
    QJsonArray kept;
    for (const auto &value : state.value("resources").toArray()) {
        const auto resource = value.toObject();
        const auto kind = resource.value("kind").toString(), key = resource.value("key").toString();
        QString card;
        if (kind == "address" || kind == "route") {
            if (!resource.value("applied").isObject()) return QStringLiteral("旧地址或路由记录损坏。");
            card = resource.value("applied").toObject().value("dev").toString();
            if (card.isEmpty()) return QStringLiteral("旧地址或路由缺少网卡。");
        } else if (kind == "link") {
            card = key;
        } else if (kind == "sysctl") {
            static const QRegularExpression pattern(QStringLiteral("^net\\.ipv4\\.conf\\.([a-zA-Z0-9_-]{1,15})\\.(arp_ignore|arp_announce|arp_filter)$"));
            const auto match = pattern.match(key);
            if (!match.hasMatch()) return QStringLiteral("旧 ARP 设置记录无效。");
            card = match.captured(1);
            if (card == "all" && !keepGlobalParameters) continue;
        } else {
            return QStringLiteral("旧网络记录包含不支持的资源类型。");
        }
        if (!cards.contains(card)) kept.append(value);
    }
    *remaining = {{"version", 1}, {"phase", "committed"}, {"resources", kept}};
    return {};
}

LinuxInterfaceRebuild::Runner LinuxInterfaceRebuild::systemRunner()
{
    return [](const QString &program, const QStringList &args, const QByteArray &input) -> Result {
        if (program != "nmcli" && program != "ip" && program != "sysctl" && program != "journalctl" && program != "busctl")
            return {false, {}, QStringLiteral("不支持的网络程序。")};
        const auto path = QStandardPaths::findExecutable(program, {"/usr/sbin", "/sbin", "/usr/bin", "/bin"});
        if (path.isEmpty()) return {false, {}, QStringLiteral("找不到系统网络工具：") + program};
        // ip address/route restore 需要可寻址的标准输入，管道会因 ftell 失败。
        QTemporaryFile restoreData(QStringLiteral("/tmp/pointmatchguide-network-XXXXXX"));
        if (!input.isEmpty()) {
            if (!restoreData.open() || !restoreData.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                || restoreData.write(input) != input.size() || !restoreData.flush())
                return {false, {}, QStringLiteral("无法安全准备网络恢复数据。")};
        }
        QProcess process;
        if (program == "nmcli" && args.contains("GENERAL.AUTOCONNECT")) {
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("LC_ALL", "C");
            process.setProcessEnvironment(environment);
        }
        if (!input.isEmpty()) process.setStandardInputFile(restoreData.fileName());
        process.start(path, args);
        if (!process.waitForStarted(5000)) return {false, {}, process.errorString()};
        if (input.isEmpty()) process.closeWriteChannel();
        if (!process.waitForFinished(program == "journalctl" ? 2000 : 30000)) {
            process.kill(); process.waitForFinished(); return {false, {}, QStringLiteral("网络命令超时。")};
        }
        const auto output = process.readAllStandardOutput();
        const auto error = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        return {process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0, output, error};
    };
}
