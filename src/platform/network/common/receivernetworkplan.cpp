#include "receivernetworkplan.h"
#include "iec61850networkrequestbuilder.h"
#include "networkstaticconfiguration.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace {
bool safeInterface(const QString &name)
{
    // Linux IFNAMSIZ=16；拒绝路径/控制字符和 sysctl 分隔符，避免参数含义改变。
    static const QRegularExpression pattern(QStringLiteral("^[a-zA-Z0-9_-]{1,15}$"));
    return pattern.match(name).hasMatch() && name != "lo" && name != "all" && name != "default";
}
QString cardKey(const QString &name)
{
    return name;
}
QString diagnosticIedName(QString name)
{
    static const QRegularExpression controls(QStringLiteral(R"([\p{Cc}\p{Cf}])"));
    // Diagnostic metadata must fit in the helper request even with 4096 addresses.
    name = name.simplified().remove(controls).simplified().left(64).trimmed();
    if (!name.isEmpty() && name.back().isHighSurrogate()) name.chop(1);
    return name.trimmed();
}
}

QString ReceiverNetworkPlanPolicy::validate(const ReceiverNetworkPlan &plan)
{
    if (plan.legs.isEmpty() || plan.legs.size() > 2)
        return QStringLiteral("网络方案必须包含一条或两条网络腿。");
    if (plan.legs.size() == 2 && plan.directLink)
        return QStringLiteral("IEC 61850 A/B 双网仅支持交换机接入。");
    if (plan.directIedOnly && (!plan.directLink || !plan.rebuildInterfaces || plan.legs.first().mask != "255.255.255.255"))
        return QStringLiteral("IED 地址直连必须使用单网整卡重建及 /32 地址。");
    if (plan.serviceOnly && plan.directLink)
        return QStringLiteral("独立模拟服务地址方案不支持直连接收方模式。");
    if (plan.serviceOnly && plan.rebuildInterfaces)
        return QStringLiteral("独立模拟服务不能重建网卡。");
    if (!plan.reserved104Interface.isEmpty() && !safeInterface(plan.reserved104Interface))
        return QStringLiteral("104 保留网卡名称不合法。");
    if (plan.reserved104Interfaces.size() > 4)
        return QStringLiteral("104 保留网卡数量不合法。");
    for (const auto &card : plan.reserved104Interfaces)
        if (!safeInterface(card)) return QStringLiteral("104 保留网卡名称不合法。");

    QSet<QString> legNames, addresses, peers;
    QHash<QString, QString> gatewayByCard;
    QHash<QString, QString> peerCard;
    for (const auto &networkLeg : plan.legs) {
        if ((networkLeg.name != QStringLiteral("A") && networkLeg.name != QStringLiteral("B"))
            || legNames.contains(networkLeg.name))
            return QStringLiteral("网络腿名称无效或重复。");
        if (!safeInterface(networkLeg.carrier) || networkLeg.addresses.isEmpty()
            || networkLeg.addresses.size() > 4096
            || (!plan.serviceOnly && networkLeg.peers.isEmpty())
            || (plan.serviceOnly && !networkLeg.peers.isEmpty())
            || networkLeg.peers.size() > 32)
            return QStringLiteral("%1 网承载网卡、服务地址或接收方数量不合法（最多 32 个接收方）。")
                .arg(networkLeg.name);
        const auto isReserved = [&](const QString &card) {
            return (!plan.reserved104Interface.isEmpty() && card == plan.reserved104Interface)
                || plan.reserved104Interfaces.contains(card);
        };
        if (isReserved(networkLeg.carrier))
            return QStringLiteral("104 与 61850 不能共用网卡 %1。").arg(networkLeg.carrier);
        if (!networkLeg.gateway.isEmpty()) {
            if (!plan.rebuildInterfaces || plan.directLink || plan.serviceOnly)
                return QStringLiteral("只有交换机整卡重建允许设置默认网关。");
            const auto error = NetworkStaticConfiguration::validate(
                {networkLeg.carrier, networkLeg.addresses.first(), networkLeg.mask, networkLeg.gateway});
            if (!error.isEmpty()) return networkLeg.name + QStringLiteral(" 网网关：") + error;
            const auto prior = gatewayByCard.value(networkLeg.carrier);
            if (!prior.isEmpty() && prior != networkLeg.gateway)
                return QStringLiteral("同一网卡的 A/B 默认网关不能不同。");
            gatewayByCard.insert(networkLeg.carrier, networkLeg.gateway);
        }
        if (networkLeg.routeViaGateway && (plan.directLink || !plan.rebuildInterfaces || networkLeg.gateway.isEmpty()))
            return QStringLiteral("%1 网选择经网关回程时必须填写有效网关。").arg(networkLeg.name);
        if (plan.directLink && plan.rebuildInterfaces
            && cardKey(networkLeg.peers.first().interfaceName) != cardKey(networkLeg.carrier))
            return QStringLiteral("直连模式必须由第一个启用接收方的网卡承载 IED 服务地址。");
        legNames.insert(networkLeg.name);
        QSet<QString> legCards;
        QHash<QString, QPair<QString, QString>> directCards;
        QHash<QString, QString> directGateways;
        for (const auto &ip : networkLeg.addresses) {
            if (ip != ip.trimmed()
                || !Iec61850NetworkValidation::validateClientAddress(
                        ip, networkLeg.name + QStringLiteral(" 网服务 IP"), true).isEmpty())
                return QStringLiteral("%1 网服务地址必须是完整、有效的单播 IPv4：%2")
                    .arg(networkLeg.name, ip);
            const QString error = (ip == networkLeg.addresses.first() || plan.directLink)
                ? Iec61850NetworkValidation::validate({networkLeg.carrier, ip, networkLeg.mask, {}}) : QString();
            if (!error.isEmpty() || addresses.contains(ip) || peers.contains(ip))
                return QStringLiteral("%1 网服务地址 %2：%3")
                    .arg(networkLeg.name, ip, error.isEmpty() ? QStringLiteral("地址重复") : error);
            if (plan.directLink && !plan.directIedOnly && !Iec61850NetworkValidation::isSameSubnet(
                    ip, networkLeg.addresses.first(), networkLeg.mask))
                return QStringLiteral("%1 网直连 IED 服务 IP 与承载网卡本机 IP 必须同网段。")
                    .arg(networkLeg.name);
            addresses.insert(ip);
        }
        for (auto ied = networkLeg.iedNamesByAddress.constBegin(); ied != networkLeg.iedNamesByAddress.constEnd(); ++ied) {
            const auto label = ied.value().toString();
            if (!plan.directIedOnly || !addresses.contains(ied.key()) || label.isEmpty()
                || label != diagnosticIedName(label))
                return QStringLiteral("IED 地址诊断标签无效。");
        }
        for (const auto &peer : networkLeg.peers) {
            if (isReserved(peer.interfaceName))
                return QStringLiteral("104 与 61850 不能共用网卡 %1。").arg(peer.interfaceName);
            if (peer.ip != peer.ip.trimmed()
                || !Iec61850NetworkValidation::validateClientAddress(
                        peer.ip, networkLeg.name + QStringLiteral(" 网接收方 IP"), true).isEmpty())
                return QStringLiteral("%1 网接收方地址必须是完整、有效的单播 IPv4：%2")
                    .arg(networkLeg.name, peer.ip);
            if (!safeInterface(peer.interfaceName) || peers.contains(peer.ip)
                || addresses.contains(peer.ip))
                return QStringLiteral("%1 网接收方 IP 重复、与服务地址冲突，或网卡名称不合法。")
                    .arg(networkLeg.name);
            if (networkLeg.routeViaGateway && peer.ip == networkLeg.gateway)
                return QStringLiteral("%1 网接收方 IP 不能与回程网关相同，请选择直达。").arg(networkLeg.name);
            // 交换机接收方按选定方式使用直达或经网关的精确回程路由。
            if (plan.directIedOnly) {
                if (!peer.localIp.isEmpty() || !peer.localMask.isEmpty() || !peer.localGateway.isEmpty())
                    return QStringLiteral("IED 地址直连不配置接收方网卡的本机 IP、掩码或默认网关。");
            } else if (plan.directLink && plan.rebuildInterfaces) {
                if (peer.localIp != peer.localIp.trimmed() || peer.localMask != peer.localMask.trimmed())
                    return QStringLiteral("直连网卡本机地址或掩码包含多余空格。");
                const QString error = Iec61850NetworkValidation::validate(
                    {peer.interfaceName, peer.localIp, peer.localMask, {}});
                if (!error.isEmpty()) return peer.interfaceName + QStringLiteral(" 本机网络：") + error;
                if (directGateways.contains(peer.interfaceName)
                    && directGateways.value(peer.interfaceName) != peer.localGateway)
                    return QStringLiteral("同一直连网卡的默认网关不一致。");
                directGateways.insert(peer.interfaceName, peer.localGateway);
                if (!peer.localGateway.isEmpty()) {
                    const auto gatewayError = NetworkStaticConfiguration::validate(
                        {peer.interfaceName, peer.localIp, peer.localMask, peer.localGateway});
                    if (!gatewayError.isEmpty()) return peer.interfaceName + QStringLiteral(" 网关：") + gatewayError;
                    const auto priorGateway = gatewayByCard.value(peer.interfaceName);
                    if (!priorGateway.isEmpty() && priorGateway != peer.localGateway)
                        return QStringLiteral("同一直连网卡的默认网关不一致。");
                    gatewayByCard.insert(peer.interfaceName, peer.localGateway);
                }
                if (cardKey(peer.interfaceName) == cardKey(networkLeg.carrier)) {
                    if (peer.localIp != networkLeg.addresses.first() || peer.localMask != networkLeg.mask)
                        return QStringLiteral("首个直连网卡的本机地址与服务网卡配置不一致。");
                } else if (directCards.contains(peer.interfaceName)) {
                    if (directCards.value(peer.interfaceName) != qMakePair(peer.localIp, peer.localMask))
                        return QStringLiteral("同一直连网卡的本机地址配置不一致。 ");
                } else if (addresses.contains(peer.localIp) || peers.contains(peer.localIp)) {
                    return QStringLiteral("直连网卡本机 IP 与其他地址重复：") + peer.localIp;
                } else {
                    addresses.insert(peer.localIp);
                }
                if (peer.ip == peer.localIp || !Iec61850NetworkValidation::isSameSubnet(
                        peer.ip, peer.localIp, peer.localMask))
                    return QStringLiteral("直连接收方 %1 与其网卡本机 IP 不在同一网段或地址重复。").arg(peer.ip);
            } else if (!peer.localGateway.isEmpty()) {
                return QStringLiteral("仅直连网卡整卡重建允许设备默认网关。");
            } else if (plan.directLink) {
                const QString error = Iec61850NetworkValidation::validate(
                    {peer.interfaceName, peer.ip, networkLeg.mask, {}});
                if (!error.isEmpty()) return error;
                if (!Iec61850NetworkValidation::isSameSubnet(
                        peer.ip, networkLeg.addresses.first(), networkLeg.mask))
                    return QStringLiteral("%1 网直连接收方 %2 不在服务地址所在网段。")
                        .arg(networkLeg.name, peer.ip);
            }
            if (!plan.directLink && cardKey(peer.interfaceName) != cardKey(networkLeg.carrier))
                return QStringLiteral("交换机接收方必须使用本网络腿的共享网卡。");
            if (plan.directLink && legCards.contains(cardKey(peer.interfaceName)) && !plan.rebuildInterfaces)
                return QStringLiteral("直连接收方必须各用一张网卡。");
            peers.insert(peer.ip);
            peerCard.insert(peer.ip, peer.interfaceName);
            legCards.insert(cardKey(peer.interfaceName));
            if (plan.directLink && plan.rebuildInterfaces)
                directCards.insert(peer.interfaceName, qMakePair(peer.localIp, peer.localMask));
        }
        if (!plan.serviceOnly && !legCards.contains(cardKey(networkLeg.carrier)))
            return QStringLiteral("%1 网 IED 承载网卡必须参与接收方网络。")
                .arg(networkLeg.name);
    }
    if (plan.legs.size() == 2
        && (!legNames.contains(QStringLiteral("A")) || !legNames.contains(QStringLiteral("B"))))
        return QStringLiteral("双网方案必须同时包含 A 网和 B 网。");
    for (const auto &gateway : gatewayByCard)
        if (addresses.contains(gateway)) return QStringLiteral("默认网关不能与本机或 IED 服务 IP 重复。");
    for (auto it = gatewayByCard.cbegin(); it != gatewayByCard.cend(); ++it)
        if (peerCard.contains(it.value()) && peerCard.value(it.value()) != it.key())
            return QStringLiteral("默认网关 IP 已用于其他网卡的接收方。");
    if (plan.directLink) {
        QSet<QString> gateways;
        for (const auto &gateway : gatewayByCard) {
            if (gateways.contains(gateway)) return QStringLiteral("不同直连网卡不能使用相同网关。");
            gateways.insert(gateway);
        }
    }
    return {};
}

const ReceiverNetworkLeg *ReceiverNetworkPlanPolicy::leg(
    const ReceiverNetworkPlan &plan, const QString &name)
{
    for (const auto &networkLeg : plan.legs)
        if (networkLeg.name == name)
            return &networkLeg;
    return nullptr;
}

namespace {
QString appendLeg(const Iec61850ReceiverConfig &receivers,
                  const Iec61850NetworkSettings &network, const QString &name,
                  const QVector<Iec61850IedAddressRow> &ieds, bool requireEveryIed,
                  ReceiverNetworkPlan *plan)
{
    ReceiverNetworkLeg result;
    result.name = name;
    result.carrier = network.netcard.trimmed();
    result.mask = network.mask.trimmed();
    result.routeViaGateway = name == QStringLiteral("B") ? receivers.routeViaGatewayB : receivers.routeViaGatewayA;
    if (plan->directLink) result.routeViaGateway = false;
    if (plan->rebuildInterfaces && !plan->directLink) result.gateway = network.gateway.trimmed();
    if (!plan->directIedOnly) {
        const QString networkError = Iec61850NetworkValidation::validate(
            {result.carrier, network.ip.trimmed(), result.mask, {}});
        if (!networkError.isEmpty())
            return name + QStringLiteral(" 网：") + networkError;
        result.addresses.append(network.ip.trimmed());
    }

    QSet<QString> iedAddresses;
    for (const auto &ied : ieds) {
        if (!ied.selected)
            continue;
        // 同一 SCD 还可能包含仅用于 GOOSE/SV 的过程层 IED。这类 IED 在 A/B
        // 两侧都没有 MMS 服务地址，不属于本服务的监听目标，也不应阻断启动。
        // 只有至少进入一侧 MMS 子网、但双网地址不完整的 IED 才属于配置错误。
        if (ied.ipA.trimmed().isEmpty() && ied.ipB.trimmed().isEmpty())
            continue;
        const QString ip = (name == QStringLiteral("B") ? ied.ipB : ied.ipA).trimmed();
        if (ip.isEmpty()) {
            if (requireEveryIed)
                return QStringLiteral("所选 IED %1 缺少 %2 网服务 IP。").arg(ied.name, name);
            continue;
        }
        if (iedAddresses.contains(ip))
            return QStringLiteral("%1 网多个所选 IED 使用相同服务 IP：%2").arg(name, ip);
        iedAddresses.insert(ip);
        if (plan->directIedOnly || ip != result.addresses.first())
            result.addresses.append(ip);
        if (plan->directIedOnly) {
            const auto label = diagnosticIedName(ied.name);
            if (!label.isEmpty()) result.iedNamesByAddress.insert(ip, label);
        }
    }
    if (iedAddresses.isEmpty())
        return QStringLiteral("请至少选择一个具有 %1 网服务 IP 的 IED。").arg(name);

    for (const auto &receiver : receivers.receivers) {
        if (!receiver.enabled)
            continue;
        const QString ip = name == QStringLiteral("B") ? receiver.ipB : receiver.ip;
        ReceiverNetworkPeer peer{ip.trimmed(), result.carrier};
        if (receivers.directLink) {
            peer.interfaceName = receiver.directInterface.trimmed();
            if (!plan->directIedOnly) {
                peer.localIp = receiver.localIp.trimmed();
                peer.localMask = receiver.localMask.trimmed();
                peer.localGateway = receiver.localGateway.trimmed();
            }
        }
        result.peers.append(peer);
    }
    plan->legs.append(result);
    return {};
}
}

QString ReceiverNetworkPlanPolicy::buildDirectIedOnly(const Iec61850ReceiverConfig &receivers, bool useB,
    const QVector<Iec61850IedAddressRow> &ieds, ReceiverNetworkPlan *plan)
{
    if (!plan) return QStringLiteral("网络方案输出为空。");
    *plan = {};
    if (!receivers.directLink) return QStringLiteral("IED 地址直连要求多网卡直连接入。");
    const auto validation = Iec61850ReceiverConfigPolicy::validate(receivers, useB);
    if (!validation.isEmpty()) return validation;
    ReceiverNetworkPlan result;
    result.directLink = result.rebuildInterfaces = result.directIedOnly = true;
    for (const auto &receiver : receivers.receivers) {
        if (!receiver.enabled) continue;
        const auto error = appendLeg(receivers, {receiver.directInterface, {}, QStringLiteral("255.255.255.255"), {}},
            useB ? QStringLiteral("B") : QStringLiteral("A"), ieds, false, &result);
        if (!error.isEmpty()) return error;
        break;
    }
    const auto error = validate(result);
    if (error.isEmpty()) *plan = result;
    return error;
}

QString ReceiverNetworkPlanPolicy::build(const Iec61850ReceiverConfig &receivers,
    const Iec61850NetworkSettings &networkA, const Iec61850NetworkSettings &networkB,
    bool useB, bool dualNetwork, const QVector<Iec61850IedAddressRow> &ieds,
    ReceiverNetworkPlan *plan, bool rebuildInterfaces)
{
    if (!plan)
        return QStringLiteral("网络方案输出为空。");
    *plan = {};
    auto effectiveReceivers = receivers;
    effectiveReceivers.switchInterface = networkA.netcard.trimmed();
    effectiveReceivers.switchInterfaceB = networkB.netcard.trimmed();
    const QString receiverError = Iec61850ReceiverConfigPolicy::validate(
        effectiveReceivers, useB, dualNetwork);
    if (!receiverError.isEmpty())
        return receiverError;

    ReceiverNetworkPlan result;
    result.directLink = receivers.directLink;
    result.rebuildInterfaces = rebuildInterfaces;
    if (dualNetwork) {
        QString error = appendLeg(effectiveReceivers, networkA, QStringLiteral("A"),
                                  ieds, true, &result);
        if (error.isEmpty())
            error = appendLeg(effectiveReceivers, networkB, QStringLiteral("B"),
                              ieds, true, &result);
        if (!error.isEmpty())
            return error;
    } else {
        const QString name = useB ? QStringLiteral("B") : QStringLiteral("A");
        const QString error = appendLeg(effectiveReceivers,
            useB ? networkB : networkA, name, ieds, false, &result);
        if (!error.isEmpty())
            return error;
    }
    const QString validation = validate(result);
    if (validation.isEmpty())
        *plan = result;
    return validation;
}

QString ReceiverNetworkPlanPolicy::buildServiceOnly(
    const Iec61850NetworkApplyRequest &request, ReceiverNetworkPlan *plan)
{
    if (!plan)
        return QStringLiteral("网络方案输出为空。");
    *plan = {};
    if (request.legs.isEmpty() || request.legs.size() > 2)
        return QStringLiteral("独立模拟器网络方案必须包含一条或两条网络腿。");

    ReceiverNetworkPlan result;
    result.serviceOnly = true;
    for (const Iec61850NetworkApplyLeg &source : request.legs) {
        ReceiverNetworkLeg leg;
        QString sourceName = source.name.trimmed().toUpper();
        if (sourceName.endsWith(QStringLiteral("网")))
            sourceName.chop(1);
        if (sourceName != QStringLiteral("A")
            && sourceName != QStringLiteral("B")) {
            return QStringLiteral("独立模拟器网络腿名称无效：") + source.name;
        }
        leg.name = sourceName;
        leg.carrier = source.network.netcard.trimmed();
        leg.mask = source.network.mask.trimmed();
        leg.addresses.append(source.network.ip.trimmed());
        for (const QString &ip : source.iedIps) {
            const QString address = ip.trimmed();
            if (!address.isEmpty() && !leg.addresses.contains(address))
                leg.addresses.append(address);
        }
        result.legs.append(leg);
    }
    const QString error = validate(result);
    if (error.isEmpty())
        *plan = result;
    return error;
}

QString ReceiverNetworkPlanPolicy::build(const Iec61850ReceiverConfig &receivers,
    const Iec61850NetworkSettings &network, bool useB, bool dualNetwork,
    const QVector<Iec61850IedAddressRow> &ieds, ReceiverNetworkPlan *plan)
{
    if (dualNetwork) {
        if (plan)
            *plan = {};
        return QStringLiteral("A/B 双网方案必须同时提供两套本机网络配置。");
    }
    return build(receivers, useB ? Iec61850NetworkSettings{} : network,
                 useB ? network : Iec61850NetworkSettings{}, useB, false, ieds, plan);
}

QJsonObject ReceiverNetworkPlanPolicy::encode(const ReceiverNetworkPlan &plan)
{
    QJsonArray legs;
    for (const auto &networkLeg : plan.legs) {
        QJsonArray peers;
        for (const auto &peer : networkLeg.peers)
            peers.append(QJsonObject{{"ip", peer.ip}, {"interface", peer.interfaceName},
                {"localIp", peer.localIp}, {"localMask", peer.localMask}, {"localGateway", peer.localGateway}});
        QJsonObject object{{"name", networkLeg.name}, {"carrier", networkLeg.carrier},
            {"mask", networkLeg.mask}, {"gateway", networkLeg.gateway}, {"routeViaGateway", networkLeg.routeViaGateway},
            {"addresses", QJsonArray::fromStringList(networkLeg.addresses)}, {"peers", peers}};
        if (!networkLeg.iedNamesByAddress.isEmpty()) object.insert("iedNamesByAddress", networkLeg.iedNamesByAddress);
        legs.append(object);
    }
    QJsonObject object{{"version", plan.rebuildInterfaces ? 4 : plan.serviceOnly ? 3 : 2}, {"direct", plan.directLink},
            {"serviceOnly", plan.serviceOnly}, {"reserved104Interface", plan.reserved104Interface},
            {"reserved104Interfaces", QJsonArray::fromStringList(plan.reserved104Interfaces)}, {"legs", legs},
            {"approvedMoves", plan.approvedMoves}};
    if (plan.directIedOnly) object.insert("directIedOnly", true);
    return object;
}

bool ReceiverNetworkPlanPolicy::decode(const QJsonObject &json, ReceiverNetworkPlan *plan)
{
    if (!plan || !json.value("direct").isBool())
        return false;
    ReceiverNetworkPlan result;
    result.directLink = json.value("direct").toBool();
    if (json.contains("approvedMoves") && !json.value("approvedMoves").isArray()) return false;
    result.approvedMoves = json.value("approvedMoves").toArray();
    if (result.approvedMoves.size() > 4096) return false;
    const int version = json.value("version").toInt();
    if (json.contains("directIedOnly") && (version != 4 || !json.value("directIedOnly").isBool())) return false;
    result.directIedOnly = json.value("directIedOnly").toBool();
    if (json.contains("reserved104Interface") && !json.value("reserved104Interface").isString()) return false;
    result.reserved104Interface = json.value("reserved104Interface").toString();
    if (json.contains("reserved104Interfaces")) {
        if (!json.value("reserved104Interfaces").isArray()) return false;
        for (const auto &value : json.value("reserved104Interfaces").toArray()) {
            if (!value.isString()) return false;
            result.reserved104Interfaces.append(value.toString());
        }
    }
    QJsonArray legs;
    if (version == 1) {
        if (!json.value("addresses").isArray() || !json.value("peers").isArray())
            return false;
        legs.append(QJsonObject{{"name", "A"}, {"carrier", json.value("carrier")},
            {"mask", json.value("mask")}, {"addresses", json.value("addresses")},
            {"peers", json.value("peers")}});
    } else if ((version == 2 || version == 3 || version == 4) && json.value("legs").isArray()) {
        if (version == 3 && !json.value("serviceOnly").isBool())
            return false;
        result.serviceOnly = version == 3 && json.value("serviceOnly").toBool();
        result.rebuildInterfaces = version == 4;
        legs = json.value("legs").toArray();
    } else {
        return false;
    }
    for (const auto &value : legs) {
        if (!value.isObject())
            return false;
        const QJsonObject object = value.toObject();
        if (!object.value("name").isString() || !object.value("carrier").isString()
            || !object.value("mask").isString() || !object.value("addresses").isArray()
            || !object.value("peers").isArray())
            return false;
        if (object.contains("gateway") && !object.value("gateway").isString()) return false;
        if (object.contains("routeViaGateway") && !object.value("routeViaGateway").isBool()) return false;
        if (object.contains("iedNamesByAddress") && !object.value("iedNamesByAddress").isObject()) return false;
        ReceiverNetworkLeg networkLeg{object.value("name").toString(),
            object.value("carrier").toString(), object.value("mask").toString()};
        networkLeg.gateway = object.value("gateway").toString();
        networkLeg.routeViaGateway = object.value("routeViaGateway").toBool();
        networkLeg.iedNamesByAddress = object.value("iedNamesByAddress").toObject();
        for (const auto &ip : object.value("addresses").toArray()) {
            if (!ip.isString())
                return false;
            networkLeg.addresses.append(ip.toString());
        }
        for (const auto &peerValue : object.value("peers").toArray()) {
            if (!peerValue.isObject())
                return false;
            const auto peer = peerValue.toObject();
            if (!peer.value("ip").isString() || !peer.value("interface").isString())
                return false;
            if ((peer.contains("localIp") && !peer.value("localIp").isString())
                || (peer.contains("localMask") && !peer.value("localMask").isString())
                || (peer.contains("localGateway") && !peer.value("localGateway").isString())) return false;
            networkLeg.peers.append({peer.value("ip").toString(),
                                     peer.value("interface").toString(),
                                     peer.value("localIp").toString(), peer.value("localMask").toString(),
                                     peer.value("localGateway").toString()});
        }
        result.legs.append(networkLeg);
    }
    if (!validate(result).isEmpty())
        return false;
    *plan = result;
    return true;
}

QString ReceiverNetworkPlanPolicy::preview(const ReceiverNetworkPlan &plan)
{
    QStringList lines{plan.serviceOnly ? QStringLiteral("独立模拟器 A/B 服务地址")
                                      : (plan.directLink ? QStringLiteral("多网卡直连")
                                      : (plan.legs.size() == 2
                                             ? QStringLiteral("A/B 双网交换机接入")
                                             : QStringLiteral("交换机接入")))};
    for (const auto &networkLeg : plan.legs) {
        lines.append((plan.directIedOnly ? QStringLiteral("%1 网：承载网卡 %2；IED 地址共 %3 个")
                                        : QStringLiteral("%1 网：承载网卡 %2；本机/IED 地址共 %3 个"))
            .arg(networkLeg.name, networkLeg.carrier)
            .arg(networkLeg.addresses.size()));
        for (const auto &peer : networkLeg.peers)
            lines.append(networkLeg.routeViaGateway
                ? QStringLiteral("  %1/32 → 网关 %2 → %3").arg(peer.ip, networkLeg.gateway, peer.interfaceName)
                : QStringLiteral("  %1/32 → 直达 %2").arg(peer.ip, peer.interfaceName));
    }
    if (plan.rebuildInterfaces) {
        if (plan.directIedOnly) {
            lines.append(QStringLiteral("所选下行网卡的原有 IPv4 地址和路由将被替换；仅承载网卡配置 IED 地址，其他下行网卡仅配置接收方回程路由。"));
            return lines.join('\n');
        }
        lines.append(QStringLiteral("网络设置：所选网卡的原有 IPv4 地址和路由将被替换，设置填写的本机 IP、所选 IED IP 和接收方路由。"));
        if (plan.directLink)
            lines.append(QStringLiteral("每张直连网卡使用各自填写的本机 IP 和掩码，首张启用网卡承载 IED 地址。"));
        return lines.join('\n');
    }
    lines.append(plan.serviceOnly
        ? QStringLiteral("仅添加本机和 IED 服务地址，不修改默认网关、网桥或系统永久网络文件。")
        : QStringLiteral("仅添加必要地址和上述回程路由，不修改默认网关、网桥或系统永久网络文件。"));
    lines.append(QStringLiteral("新增 IP 作为 /32 辅助地址；已有同卡地址仅借用，不改前缀。此方案处理 MMS，不复制 GOOSE 到其他网卡。"));
    lines.append(QStringLiteral("旧资源尽力清理，无法清理时保留记录并警告。直连会调整必要 ARP 参数。"));
    lines.append(QStringLiteral("配置仅在本次系统运行期生效。请先完成实际接线；网络应用通过回读校验后才能启动服务。"));
    return lines.join('\n');
}

namespace {
QJsonObject confirmationRequest(const ReceiverNetworkPlan &plan, quint16 port, const QString &context)
{
    auto target = plan;
    target.approvedMoves = {}; // 方案预览缓存不包含单次迁移授权；授权永不沿用至下一次点击。
    return {{"plan", ReceiverNetworkPlanPolicy::encode(target)}, {"port", int(port)}, {"context", context}};
}
}

bool ReceiverNetworkConfirmation::required(const ReceiverNetworkPlan &plan, quint16 port,
                                          const QString &context, bool restoreOnly) const
{
    return restoreOnly || m_lastApplied != confirmationRequest(plan, port, context);
}

void ReceiverNetworkConfirmation::applied(const ReceiverNetworkPlan &plan, quint16 port,
                                         const QString &context)
{
    m_lastApplied = confirmationRequest(plan, port, context);
}

void ReceiverNetworkConfirmation::clear()
{
    m_lastApplied = {};
}
