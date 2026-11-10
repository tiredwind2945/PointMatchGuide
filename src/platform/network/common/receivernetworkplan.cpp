#include "receivernetworkplan.h"
#include "iec61850networkrequestbuilder.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace {
bool safeInterface(const QString &name)
{
#ifdef Q_OS_WIN
    // Windows 使用系统适配器别名，允许中文及空格；后端通过 GUID 定位，不拼接 shell。
    static const QRegularExpression pattern(QStringLiteral("^[^\\x00-\\x1f\\x7f;\"/\\\\]{1,256}$"));
    return name == name.trimmed() && pattern.match(name).hasMatch();
#else
    // Linux IFNAMSIZ=16；拒绝路径/控制字符和 sysctl 分隔符，避免参数含义改变。
    static const QRegularExpression pattern(QStringLiteral("^[a-zA-Z0-9_-]{1,15}$"));
    return pattern.match(name).hasMatch() && name != "lo" && name != "all" && name != "default";
#endif
}
}

QString ReceiverNetworkPlanPolicy::validate(const ReceiverNetworkPlan &plan)
{
    if (plan.legs.isEmpty() || plan.legs.size() > 2)
        return QStringLiteral("网络方案必须包含一条或两条网络腿。");
    if (plan.legs.size() == 2 && plan.directLink)
        return QStringLiteral("IEC 61850 A/B 双网仅支持交换机接入。");
    if (plan.serviceOnly && plan.directLink)
        return QStringLiteral("独立模拟服务地址方案不支持直连接收方模式。");

    QSet<QString> legNames, carriers, addresses, peers;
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
        if (carriers.contains(networkLeg.carrier))
            return QStringLiteral("A 网与 B 网必须使用不同的承载网卡。");
        legNames.insert(networkLeg.name);
        carriers.insert(networkLeg.carrier);

        QSet<QString> legCards;
        for (const auto &ip : networkLeg.addresses) {
            if (ip != ip.trimmed()
                || !Iec61850NetworkValidation::validateClientAddress(
                        ip, networkLeg.name + QStringLiteral(" 网服务 IP"), true).isEmpty())
                return QStringLiteral("%1 网服务地址必须是完整、有效的单播 IPv4：%2")
                    .arg(networkLeg.name, ip);
            const QString error = Iec61850NetworkValidation::validate(
                {networkLeg.carrier, ip, networkLeg.mask, {}});
            if (!error.isEmpty() || addresses.contains(ip) || peers.contains(ip))
                return QStringLiteral("%1 网服务地址 %2：%3")
                    .arg(networkLeg.name, ip, error.isEmpty() ? QStringLiteral("地址重复") : error);
            if (!Iec61850NetworkValidation::isSameSubnet(
                    ip, networkLeg.addresses.first(), networkLeg.mask))
                return QStringLiteral("%1 网要求本机、所选 IED 和接收方处于同一网段。")
                    .arg(networkLeg.name);
            addresses.insert(ip);
        }
        for (const auto &peer : networkLeg.peers) {
            if (peer.ip != peer.ip.trimmed()
                || !Iec61850NetworkValidation::validateClientAddress(
                        peer.ip, networkLeg.name + QStringLiteral(" 网接收方 IP"), true).isEmpty())
                return QStringLiteral("%1 网接收方地址必须是完整、有效的单播 IPv4：%2")
                    .arg(networkLeg.name, peer.ip);
            if (!safeInterface(peer.interfaceName) || peers.contains(peer.ip)
                || addresses.contains(peer.ip))
                return QStringLiteral("%1 网接收方 IP 重复、与服务地址冲突，或网卡名称不合法。")
                    .arg(networkLeg.name);
            // 交换机上的接收方可位于不同网段；受控事务为每个源 IP 建立
            // 同卡 /32 on-link 回程路由。直连模式仍保留原有同网段约束。
            if (plan.directLink) {
                const QString error = Iec61850NetworkValidation::validate(
                    {peer.interfaceName, peer.ip, networkLeg.mask, {}});
                if (!error.isEmpty()) return error;
                if (!Iec61850NetworkValidation::isSameSubnet(
                        peer.ip, networkLeg.addresses.first(), networkLeg.mask))
                    return QStringLiteral("%1 网直连接收方 %2 不在服务地址所在网段。")
                        .arg(networkLeg.name, peer.ip);
            }
            if (plan.directLink ? legCards.contains(peer.interfaceName)
                                : peer.interfaceName != networkLeg.carrier)
                return QStringLiteral("直连接收方必须各用一张网卡；交换机接收方必须使用本网络腿的共享网卡。");
            peers.insert(peer.ip);
            legCards.insert(peer.interfaceName);
        }
        if (!plan.serviceOnly && !legCards.contains(networkLeg.carrier))
            return QStringLiteral("%1 网 IED 承载网卡必须参与接收方网络。")
                .arg(networkLeg.name);
    }
    if (plan.legs.size() == 2
        && (!legNames.contains(QStringLiteral("A")) || !legNames.contains(QStringLiteral("B"))))
        return QStringLiteral("双网方案必须同时包含 A 网和 B 网。");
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
    // 网络方案只管理服务地址和精确回程路由，不应用界面中的默认网关。
    const QString networkError = Iec61850NetworkValidation::validate(
        {result.carrier, network.ip.trimmed(), result.mask, {}});
    if (!networkError.isEmpty())
        return name + QStringLiteral(" 网：") + networkError;
    result.addresses.append(network.ip.trimmed());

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
        if (ip != result.addresses.first())
            result.addresses.append(ip);
    }
    if (iedAddresses.isEmpty())
        return QStringLiteral("请至少选择一个具有 %1 网服务 IP 的 IED。").arg(name);

    for (const auto &receiver : receivers.receivers) {
        if (!receiver.enabled)
            continue;
        const QString ip = name == QStringLiteral("B") ? receiver.ipB : receiver.ip;
        result.peers.append({ip.trimmed(), receivers.directLink
            ? receiver.directInterface.trimmed() : result.carrier});
    }
    plan->legs.append(result);
    return {};
}
}

QString ReceiverNetworkPlanPolicy::build(const Iec61850ReceiverConfig &receivers,
    const Iec61850NetworkSettings &networkA, const Iec61850NetworkSettings &networkB,
    bool useB, bool dualNetwork, const QVector<Iec61850IedAddressRow> &ieds,
    ReceiverNetworkPlan *plan)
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
            peers.append(QJsonObject{{"ip", peer.ip}, {"interface", peer.interfaceName}});
        legs.append(QJsonObject{{"name", networkLeg.name}, {"carrier", networkLeg.carrier},
            {"mask", networkLeg.mask},
            {"addresses", QJsonArray::fromStringList(networkLeg.addresses)}, {"peers", peers}});
    }
    return {{"version", plan.serviceOnly ? 3 : 2}, {"direct", plan.directLink},
            {"serviceOnly", plan.serviceOnly}, {"legs", legs},
            {"approvedMoves", plan.approvedMoves}};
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
    QJsonArray legs;
    if (version == 1) {
        if (!json.value("addresses").isArray() || !json.value("peers").isArray())
            return false;
        legs.append(QJsonObject{{"name", "A"}, {"carrier", json.value("carrier")},
            {"mask", json.value("mask")}, {"addresses", json.value("addresses")},
            {"peers", json.value("peers")}});
    } else if ((version == 2 || version == 3) && json.value("legs").isArray()) {
        if (version == 3 && !json.value("serviceOnly").isBool())
            return false;
        result.serviceOnly = version == 3 && json.value("serviceOnly").toBool();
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
        ReceiverNetworkLeg networkLeg{object.value("name").toString(),
            object.value("carrier").toString(), object.value("mask").toString()};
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
            networkLeg.peers.append({peer.value("ip").toString(),
                                     peer.value("interface").toString()});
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
        lines.append(QStringLiteral("%1 网：承载网卡 %2；本机/IED 地址共 %3 个")
            .arg(networkLeg.name, networkLeg.carrier)
            .arg(networkLeg.addresses.size()));
        for (const auto &peer : networkLeg.peers)
            lines.append(QStringLiteral("  %1/32 → %2").arg(peer.ip, peer.interfaceName));
    }
    lines.append(plan.serviceOnly
        ? QStringLiteral("仅添加本机和 IED 服务地址，不修改默认网关、网桥或系统永久网络文件。")
        : QStringLiteral("仅添加必要地址和上述回程路由，不修改默认网关、网桥或系统永久网络文件。"));
    lines.append(QStringLiteral("新增 IP 作为 /32 辅助地址；已有同卡地址仅借用，不改前缀。此方案处理 MMS，不复制 GOOSE 到其他网卡。"));
#ifdef Q_OS_WIN
    if (plan.directLink)
        lines.append(QStringLiteral("Windows 直连会启用参与网卡的弱主机收发；该接口级设置也可能影响其他本机 IP，不是接收方访问白名单。请确保各线独立直连。"));
    lines.append(QStringLiteral("不关闭 DHCP、不修改 DNS 或防火墙。旧资源清理问题只警告；影响本次配置的冲突需先处理。"));
#else
    lines.append(QStringLiteral("旧资源尽力清理，无法清理时保留记录并警告。直连会调整必要 ARP 参数。"));
#endif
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
