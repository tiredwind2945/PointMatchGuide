#include "iec61850dualnetworkpolicy.h"
#include "iec61850networkvalidation.h"

#include <QHostAddress>
#include <QMap>
#include <QSet>

namespace {

QString normalizedIpv4(const QString &text)
{
    QHostAddress address;
    return address.setAddress(text.trimmed())
        && address.protocol() == QAbstractSocket::IPv4Protocol
        ? address.toString() : QString{};
}

} // namespace

QString Iec61850DualNetworkPolicy::validateConfig(const Protocol61850Config &config)
{
    if (!config.dualNetworkEnabled)
        return {};
    return Iec61850NetworkValidation::validateDualNetwork(
        {config.netcard, config.localIp, config.localMask, config.localGateway},
        {config.netcardB, config.localIpB, config.localMaskB,
         config.localGatewayB});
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

QString Iec61850DualNetworkPolicy::firstUnusedNetworkCard(
    const QStringList &cards, const QString &usedCard)
{
    const QString used = usedCard.trimmed();
    for (const QString &card : cards) {
        const QString candidate = card.trimmed();
        if (!candidate.isEmpty()
            && candidate.compare(used, Qt::CaseInsensitive) != 0) {
            return candidate;
        }
    }
    return {};
}
