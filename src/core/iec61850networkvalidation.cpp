#include "iec61850networkvalidation.h"

#include <QHostAddress>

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

QString Iec61850NetworkValidation::validate(const Iec61850NetworkSettings &settings)
{
    if (settings.netcard.trimmed().isEmpty())
        return QStringLiteral("请选择网卡。");

    quint32 ip = 0;
    quint32 mask = 0;
    if (!ipv4Value(settings.ip, &ip))
        return QStringLiteral("请输入合法的本机 IPv4 地址。");
    if (!validContiguousMask(settings.mask, &mask))
        return QStringLiteral("请输入合法且连续的子网掩码。");
    if (!settings.gateway.trimmed().isEmpty()) {
        quint32 gateway = 0;
        if (!ipv4Value(settings.gateway, &gateway))
            return QStringLiteral("请输入合法的网关 IPv4 地址，或将网关留空。");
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
    if (networkA.netcard.trimmed() == networkB.netcard.trimmed())
        return QStringLiteral("A网与B网不能使用同一张网卡。");
    if (networkA.ip.trimmed() == networkB.ip.trimmed())
        return QStringLiteral("A网与B网不能使用同一个本机 IP。");
    return {};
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
