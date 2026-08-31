#include "receivernetworkplan.h"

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
    if (!safeInterface(plan.carrier) || plan.addresses.isEmpty() || plan.addresses.size() > 4096
        || plan.peers.isEmpty() || plan.peers.size() > 32)
        return QStringLiteral("承载网卡、服务地址或接收方数量不合法（最多 32 个接收方）。");
    QSet<QString> addresses, peers, cards;
    for (const auto &ip : plan.addresses) {
        if (ip != ip.trimmed() || !Iec61850NetworkValidation::validateClientAddress(ip, "服务 IP", true).isEmpty())
            return QStringLiteral("服务地址必须是完整、有效的单播 IPv4：") + ip;
        const QString error = Iec61850NetworkValidation::validate({plan.carrier, ip, plan.mask, {}});
        if (!error.isEmpty() || addresses.contains(ip))
            return QStringLiteral("服务地址 %1：%2").arg(ip, error.isEmpty() ? "地址重复" : error);
        if (!Iec61850NetworkValidation::isSameSubnet(ip, plan.addresses.first(), plan.mask))
            return QStringLiteral("本接入方案要求本机、所选 IED 和接收方处于同一网段。");
        addresses.insert(ip);
    }
    for (const auto &peer : plan.peers) {
        if (peer.ip != peer.ip.trimmed() || !Iec61850NetworkValidation::validateClientAddress(peer.ip, "接收方 IP", true).isEmpty())
            return QStringLiteral("接收方地址必须是完整、有效的单播 IPv4：") + peer.ip;
        if (!safeInterface(peer.interfaceName) || peers.contains(peer.ip) || addresses.contains(peer.ip))
            return QStringLiteral("接收方 IP 重复、与服务地址冲突，或网卡名称不合法。");
        const QString error = Iec61850NetworkValidation::validate({peer.interfaceName, peer.ip, plan.mask, {}});
        if (!error.isEmpty())
            return error;
        if (!Iec61850NetworkValidation::isSameSubnet(peer.ip, plan.addresses.first(), plan.mask))
            return QStringLiteral("接收方 %1 不在服务地址所在网段。").arg(peer.ip);
        if (plan.directLink ? cards.contains(peer.interfaceName) : peer.interfaceName != plan.carrier)
            return QStringLiteral("直连接收方必须各用一张网卡；交换机接收方必须使用共享网卡。");
        peers.insert(peer.ip);
        cards.insert(peer.interfaceName);
    }
    if (!cards.contains(plan.carrier))
        return QStringLiteral("左侧 IED 承载网卡必须是接收方使用的其中一张网卡。");
    return {};
}

QString ReceiverNetworkPlanPolicy::build(const Iec61850ReceiverConfig &receivers,
    const Iec61850NetworkSettings &network, bool useB, bool dualNetwork,
    const QVector<Iec61850IedAddressRow> &ieds, ReceiverNetworkPlan *plan)
{
    if (!plan)
        return QStringLiteral("网络方案输出为空。");
    if (dualNetwork)
        return QStringLiteral("接收方接线方案当前仅支持单网服务，请关闭 IEC 61850 A/B 双网后应用。");
    // 承载卡只有一个来源。JSON 中的共享卡只作快照，不能覆盖当前 IED 网络设置。
    auto effectiveReceivers = receivers;
    effectiveReceivers.switchInterface = network.netcard.trimmed();
    const QString error = Iec61850ReceiverConfigPolicy::validate(effectiveReceivers);
    if (!error.isEmpty())
        return error;
    ReceiverNetworkPlan result;
    result.directLink = receivers.directLink;
    result.carrier = network.netcard.trimmed();
    result.mask = network.mask.trimmed();
    // 本方案仅添加服务地址及接收方主机路由，不使用或修改系统默认网关。
    // 即便调用方带入了原网段的网关，也不能因此拒绝合法的服务 IP/掩码。
    const QString networkError = Iec61850NetworkValidation::validate(
        {result.carrier, network.ip.trimmed(), result.mask, {}});
    if (!networkError.isEmpty())
        return networkError;
    result.addresses.append(network.ip.trimmed());
    QSet<QString> iedAddresses;
    for (const auto &ied : ieds) {
        if (!ied.selected)
            continue;
        const QString ip = (useB ? ied.ipB : ied.ipA).trimmed();
        if (ip.isEmpty())
            continue; // 与单网服务的可见 IED 选择一致。
        if (iedAddresses.contains(ip))
            return QStringLiteral("多个所选 IED 使用相同服务 IP：") + ip;
        iedAddresses.insert(ip);
        if (!result.addresses.contains(ip))
            result.addresses.append(ip);
    }
    if (iedAddresses.isEmpty())
        return QStringLiteral("请至少选择一个具有当前侧服务 IP 的 IED。");
    for (const auto &receiver : receivers.receivers) {
        if (receiver.enabled)
            result.peers.append(ReceiverNetworkPeer{receiver.ip.trimmed(), receivers.directLink
                ? receiver.directInterface.trimmed() : result.carrier});
    }
    const QString validation = validate(result);
    if (validation.isEmpty())
        *plan = result;
    return validation;
}

QJsonObject ReceiverNetworkPlanPolicy::encode(const ReceiverNetworkPlan &plan)
{
    QJsonArray peers;
    for (const auto &peer : plan.peers)
        peers.append(QJsonObject{{"ip", peer.ip}, {"interface", peer.interfaceName}});
    return {{"version", 1}, {"direct", plan.directLink}, {"carrier", plan.carrier}, {"approvedMoves", plan.approvedMoves},
            {"mask", plan.mask}, {"addresses", QJsonArray::fromStringList(plan.addresses)}, {"peers", peers}};
}

bool ReceiverNetworkPlanPolicy::decode(const QJsonObject &json, ReceiverNetworkPlan *plan)
{
    if (!plan || json.value("version").toDouble() != 1 || !json.value("direct").isBool()
        || !json.value("addresses").isArray() || !json.value("peers").isArray())
        return false;
    ReceiverNetworkPlan result;
    result.directLink = json.value("direct").toBool();
    result.carrier = json.value("carrier").toString();
    result.mask = json.value("mask").toString();
    if (json.contains("approvedMoves") && !json.value("approvedMoves").isArray()) return false;
    result.approvedMoves = json.value("approvedMoves").toArray();
    if (result.approvedMoves.size() > 4096) return false;
    for (const auto &ip : json.value("addresses").toArray())
        result.addresses.append(ip.toString());
    for (const auto &value : json.value("peers").toArray()) {
        const auto peer = value.toObject();
        result.peers.append(ReceiverNetworkPeer{peer.value("ip").toString(), peer.value("interface").toString()});
    }
    if (!validate(result).isEmpty())
        return false;
    *plan = result;
    return true;
}

QString ReceiverNetworkPlanPolicy::preview(const ReceiverNetworkPlan &plan)
{
    QStringList lines{plan.directLink ? QStringLiteral("多网卡直连") : QStringLiteral("交换机接入"),
        QStringLiteral("IED 地址承载网卡：%1；本机/IED 地址共 %2 个").arg(plan.carrier).arg(plan.addresses.size())};
    for (const auto &peer : plan.peers)
        lines.append(QStringLiteral("%1/32 → %2").arg(peer.ip, peer.interfaceName));
    lines.append(QStringLiteral("仅添加必要地址和上述回程路由，不修改默认网关、网桥或系统永久网络文件。"));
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
