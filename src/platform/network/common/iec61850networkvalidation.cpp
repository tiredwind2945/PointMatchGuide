#include "iec61850networkvalidation.h"

#include <QHostAddress>
#include <QRegularExpression>

namespace {

bool ipv4Value(const QString &text, quint32 *value)
{
    QHostAddress address;
    if (!address.setAddress(text.trimmed())
        || address.protocol() != QAbstractSocket::IPv4Protocol) {
        return false;
    }
    if (value)
        *value = address.toIPv4Address();
    return true;
}

bool validContiguousMask(const QString &maskText, quint32 *maskValue = nullptr)
{
    quint32 mask = 0;
    if (!ipv4Value(maskText, &mask) || mask == 0)
        return false;
    // 合法掩码的反码必须是连续低位 1；全 1 掩码允许作为单主机监听边界。
    const quint32 inverse = ~mask;
    if ((inverse & (inverse + 1U)) != 0)
        return false;
    if (maskValue)
        *maskValue = mask;
    return true;
}

} // namespace

QString Iec61850NetworkValidation::validateIpv4Address(
    const QString &ip, const QString &label, bool required)
{
    const QString text = ip.trimmed();
    if (text.isEmpty())
        return required ? label + QStringLiteral("不能为空。") : QString();
    // QHostAddress 会接受缩写、整数等形式，因此先限制为四段十进制格式。
    static const QRegularExpression pattern(QStringLiteral(
        "\\A(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9])"
        "(?:\\.(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9])){3}\\z"));
    if (!pattern.match(text).hasMatch())
        return label + QStringLiteral("格式不合法，请填写四段 IPv4 地址，每段为 0～255。");
    return {};
}

QString Iec61850NetworkValidation::validateSubnetMask(
    const QString &mask, const QString &label)
{
    const QString error = validateIpv4Address(mask, label);
    if (!error.isEmpty())
        return error;
    if (!validContiguousMask(mask))
        return label + QStringLiteral("必须是连续且非零的子网掩码。");
    return {};
}

QString Iec61850NetworkValidation::validateClientAddress(
    const QString &ip, const QString &label, bool required, bool allowLoopback)
{
    const QString text = ip.trimmed();
    if (text.isEmpty())
        return required ? label + QStringLiteral("不能为空。") : QString();
    const QString error = validateIpv4Address(text, label);
    if (!error.isEmpty())
        return error;
    const quint32 value = QHostAddress(text).toIPv4Address();
    const quint32 firstOctet = value >> 24;
    if (!allowLoopback && firstOctet == 127)
        return label + QStringLiteral("不能使用回环地址。");
    if (firstOctet == 0 || firstOctet >= 224)
        return label + QStringLiteral("不能使用未指定、组播、广播或保留地址。");
    return {};
}

bool Iec61850NetworkValidation::isSubnetBroadcast(const QString &ip, const QString &localIp,
                                                   const QString &maskText)
{
    quint32 address, local, mask;
    return ipv4Value(ip, &address) && ipv4Value(localIp, &local) && validContiguousMask(maskText, &mask)
        && ~mask > 1U && address == (local | ~mask);
}

QString Iec61850NetworkValidation::validateClientReceivers(
    const QString &remoteIp, const QString &backendIp, bool required)
{
    const QString remoteError = validateClientAddress(
        remoteIp, QStringLiteral("远动机 Client 源 IP"), required);
    if (!remoteError.isEmpty())
        return remoteError;
    const QString backendError = validateClientAddress(
        backendIp, QStringLiteral("监控后台 Client 源 IP"), required);
    if (!backendError.isEmpty())
        return backendError;
    if (!remoteIp.trimmed().isEmpty() && remoteIp.trimmed() == backendIp.trimmed())
        return QStringLiteral("远动机与监控后台 Client 源 IP 不能相同。");
    return {};
}

QString Iec61850NetworkValidation::validate(const Iec61850NetworkSettings &settings)
{
    if (settings.netcard.trimmed().isEmpty())
        return QStringLiteral("请选择网卡。");

    quint32 ip = 0;
    quint32 mask = 0;
    const QString addressError = validateClientAddress(
        settings.ip, QStringLiteral("本机 IPv4 地址"), true);
    if (!addressError.isEmpty() || !ipv4Value(settings.ip, &ip))
        return addressError.isEmpty()
            ? QStringLiteral("请输入合法的本机 IPv4 地址。") : addressError;
    if (!validateSubnetMask(settings.mask, QStringLiteral("子网掩码")).isEmpty()
        || !ipv4Value(settings.mask, &mask))
        return QStringLiteral("请输入合法且连续的子网掩码。");
    if (!settings.gateway.trimmed().isEmpty()) {
        quint32 gateway = 0;
        const QString gatewayError = validateClientAddress(
            settings.gateway, QStringLiteral("网关 IPv4 地址"), true);
        if (!gatewayError.isEmpty() || !ipv4Value(settings.gateway, &gateway))
            return gatewayError.isEmpty()
                ? QStringLiteral("请输入合法的网关 IPv4 地址，或将网关留空。")
                : gatewayError;
        if ((gateway & mask) != (ip & mask))
            return QStringLiteral("网关与本机 IP 不在同一网段。");
    }

    const quint32 hostMask = ~mask;
    if (hostMask != 0 && ((ip & hostMask) == 0 || (ip & hostMask) == hostMask))
        return QStringLiteral("本机 IP 不能是当前网段的网络地址或广播地址。");
    return {};
}

QString Iec61850NetworkValidation::validateDualNetwork(
    const Iec61850NetworkSettings &networkA,
    const Iec61850NetworkSettings &networkB)
{
    const QString errorA = validate(networkA);
    if (!errorA.isEmpty())
        return QStringLiteral("A网：") + errorA;
    const QString errorB = validate(networkB);
    if (!errorB.isEmpty())
        return QStringLiteral("B网：") + errorB;
    if (networkA.ip.trimmed() == networkB.ip.trimmed())
        return QStringLiteral("A网与B网不能使用同一个本机 IP。");
    return {};
}

QString Iec61850NetworkValidation::validateBoundServiceAddresses(const QString &localIp,
    const QStringList &iedIps, const QStringList &actualIps)
{
    if (localIp.trimmed().isEmpty())
        return QStringLiteral("本机服务 IP 未配置。");
    QStringList expected = iedIps;
    expected.prepend(localIp);
    expected.removeDuplicates();
    QStringList missing;
    for (const auto &ip : expected)
        if (!actualIps.contains(ip)) missing.append(ip);
    return missing.isEmpty() ? QString()
        : QStringLiteral("网卡缺少本机或所选 IED 服务 IP：\n") + missing.join('\n');
}

bool Iec61850NetworkValidation::isSameSubnet(const QString &leftIp,
                                             const QString &rightIp,
                                             const QString &maskText)
{
    quint32 left = 0;
    quint32 right = 0;
    quint32 mask = 0;
    return ipv4Value(leftIp, &left) && ipv4Value(rightIp, &right)
        && validContiguousMask(maskText, &mask)
        && (left & mask) == (right & mask);
}
