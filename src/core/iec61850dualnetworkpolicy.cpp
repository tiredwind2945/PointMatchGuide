#include "iec61850dualnetworkpolicy.h"

#include <QHostAddress>
#include <QMap>
#include <QSet>

namespace {

bool isValidIpv4(const QString &text)
{
    QHostAddress address;
    return address.setAddress(text.trimmed())
        && address.protocol() == QAbstractSocket::IPv4Protocol;
}

QString normalizedIpv4(const QString &text)
{
    QHostAddress address;
    return address.setAddress(text.trimmed())
        && address.protocol() == QAbstractSocket::IPv4Protocol
        ? address.toString() : QString{};
}

bool isValidIpv4Mask(const QString &text)
{
    QHostAddress address;
    if (!address.setAddress(text.trimmed())
        || address.protocol() != QAbstractSocket::IPv4Protocol) {
        return false;
    }
    // 合法掩码取反后必须是连续低位 1（2^n-1）。
    const quint32 inverse = ~address.toIPv4Address();
    return (inverse & (inverse + 1U)) == 0;
}

} // namespace

QString Iec61850DualNetworkPolicy::validateConfig(const Protocol61850Config &config)
{
    if (!config.dualNetworkEnabled)
        return {};
    if (config.netcard.trimmed().isEmpty() || config.netcardB.trimmed().isEmpty()
        || config.localIp.trimmed().isEmpty() || config.localIpB.trimmed().isEmpty()
        || config.localMask.trimmed().isEmpty() || config.localMaskB.trimmed().isEmpty()) {
        return QStringLiteral("启用双网时必须完整配置 A/B 两张网卡、IP 和掩码");
    }
    if (config.netcard.trimmed() == config.netcardB.trimmed())
        return QStringLiteral("启用双网时 A/B 网卡不能相同");
    if (!isValidIpv4(config.localIp) || !isValidIpv4(config.localIpB))
        return QStringLiteral("A/B 网本机 IP 格式不合法");
    if (!isValidIpv4Mask(config.localMask) || !isValidIpv4Mask(config.localMaskB))
        return QStringLiteral("A/B 网子网掩码格式不合法");
    if (normalizedIpv4(config.localIp) == normalizedIpv4(config.localIpB))
        return QStringLiteral("当前版本不支持 A/B 网使用相同的本机 IP");
    return {};
}

QString Iec61850DualNetworkPolicy::validateBindings(
    const QVector<Iec61850ServiceEndpoint> &endpoints, bool dualNetworkEnabled)
{
    QMap<QString, Iec61850ServiceEndpoint> ownerByIp;
    QMap<QString, QSet<QString>> legsByIed;
    for (const Iec61850ServiceEndpoint &endpoint : endpoints) {
        const QString iedName = endpoint.iedName.trimmed();
        const QString rawIp = endpoint.serviceIp.trimmed();
        const QString leg = endpoint.networkLeg.trimmed().toUpper();
        if (iedName.isEmpty() || rawIp.isEmpty())
            continue;
        const QString ip = normalizedIpv4(rawIp);
        if (ip.isEmpty())
            return QStringLiteral("IED %1 的%2网服务IP %3 格式不合法")
                .arg(iedName, leg, rawIp);
        if (dualNetworkEnabled && leg != QStringLiteral("A") && leg != QStringLiteral("B"))
            return QStringLiteral("IED %1 的服务IP %2 未标明 A/B 网络")
                .arg(iedName, ip);
        const auto existing = ownerByIp.constFind(ip);
        if (existing != ownerByIp.cend()) {
            if (existing->iedName.trimmed() != iedName)
                return QStringLiteral("服务IP %1 同时属于 IED %2 和 %3")
                    .arg(ip, existing->iedName, iedName);
            if (existing->networkLeg.trimmed().toUpper() != leg)
                return QStringLiteral("IED %1 的 A/B 网服务IP %2 重复，当前版本无法区分网络")
                    .arg(iedName, ip);
        } else {
            ownerByIp.insert(ip, {iedName, ip, leg});
        }
        legsByIed[iedName].insert(leg);
    }
    if (dualNetworkEnabled) {
        if (legsByIed.isEmpty())
            return QStringLiteral("启用双网时没有可用的 IED A/B 服务地址");
        for (auto it = legsByIed.cbegin(); it != legsByIed.cend(); ++it) {
            if (!it.value().contains(QStringLiteral("A"))
                || !it.value().contains(QStringLiteral("B"))) {
                return QStringLiteral("IED %1 未同时配置 A/B 网服务IP").arg(it.key());
            }
        }
    }
    return {};
}

QString Iec61850DualNetworkPolicy::noIedSelectedSentinel()
{
    return QStringLiteral("__NO_IED_SELECTED__");
}

QStringList Iec61850DualNetworkPolicy::resolveSelectedIeds(
    const QStringList &allIeds, const QStringList &configuredSelection)
{
    if (configuredSelection.size() == 1
        && configuredSelection.first() == noIedSelectedSentinel()) {
        return {};
    }
    QSet<QString> selected;
    const QStringList source = configuredSelection.isEmpty()
        ? allIeds : configuredSelection;
    for (const QString &ied : source)
        selected.insert(ied);
    QStringList result;
    for (const QString &ied : allIeds) {
        if (selected.contains(ied) && !result.contains(ied))
            result.append(ied);
    }
    return result;
}
