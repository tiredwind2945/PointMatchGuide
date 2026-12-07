#include "iec61850timesyncconfig.h"

#include "iec61850networkvalidation.h"
#include "receivernetworkplan.h"
#include <QNetworkInterface>
#include <QHostAddress>

namespace {
const QString kLocalClockMode = QStringLiteral("本地时钟");
const QString kSntpMode = QStringLiteral("SNTP");
}

QString Iec61850TimeSyncConfigPolicy::modeName(bool enabled)
{
    return enabled ? kSntpMode : kLocalClockMode;
}

bool Iec61850TimeSyncConfigPolicy::isEnabledMode(const QString &mode)
{
    return mode.trimmed().compare(kSntpMode, Qt::CaseInsensitive) == 0;
}

QString Iec61850TimeSyncConfigPolicy::validateInput(
    const Iec61850TimeSyncConfig &config, bool directLink,
    const QString &carrierInterface)
{
    if (!config.enabled)
        return {};
    const QString serverIp = config.serverIp.trimmed();
    if (serverIp.isEmpty())
        return QStringLiteral("启用 SNTP 对时后必须填写对时装置 IP。");
    const QString addressError = Iec61850NetworkValidation::validateClientAddress(
        serverIp, QStringLiteral("对时装置 IP"), true);
    if (!addressError.isEmpty())
        return addressError;
    const QString interfaceName = config.interfaceName.trimmed().isEmpty() && !directLink
        ? carrierInterface.trimmed() : config.interfaceName.trimmed();
    if (interfaceName.isEmpty()) {
        return directLink
            ? QStringLiteral("多网卡直连时必须选择对时网卡。")
            : QStringLiteral("请先在左侧选择 IED 承载网卡，再启用 SNTP 对时。");
    }
    return {};
}

namespace {
const ReceiverNetworkLeg *selectedLeg(const Iec61850TimeSyncConfig &config,
                                       const ReceiverNetworkPlan &plan)
{
    if (config.interfaceName.trimmed().isEmpty())
        return ReceiverNetworkPlanPolicy::leg(plan, QStringLiteral("A"));
    if (plan.directLink) {
        for (const auto &leg : plan.legs)
            for (const auto &peer : leg.peers)
                if (peer.interfaceName == config.interfaceName.trimmed()) return &leg;
        return nullptr;
    }
    // A/B 可共用一张物理卡；按目标地址所属网络腿选择源地址。
    for (const auto &leg : plan.legs)
        if (leg.carrier == config.interfaceName.trimmed())
            for (const auto &peer : leg.peers)
                if (peer.ip == config.serverIp.trimmed()) return &leg;
    for (const auto &leg : plan.legs)
        if (leg.carrier == config.interfaceName.trimmed()
            && Iec61850NetworkValidation::isSameSubnet(config.serverIp.trimmed(),
                                                       leg.addresses.value(0), leg.mask)) return &leg;
    for (const auto &leg : plan.legs)
        if (leg.carrier == config.interfaceName.trimmed()) return &leg;
    return nullptr;
}
}

QString Iec61850TimeSyncConfigPolicy::sourceAddress(
    const Iec61850TimeSyncConfig &config, const ReceiverNetworkPlan &plan)
{
    if (const auto *leg = selectedLeg(config, plan)) {
        if (plan.directIedOnly) return leg->addresses.value(0).trimmed();
        if (plan.directLink) {
            for (const auto &peer : leg->peers)
                if (peer.interfaceName == config.interfaceName.trimmed())
                    return peer.localIp.isEmpty() && peer.interfaceName == leg->carrier
                        ? leg->addresses.value(0).trimmed() : peer.localIp.trimmed();
            return {};
        }
        return leg->addresses.value(0).trimmed();
    }
    // 独立对时网卡只使用操作系统已经配置的同网段地址，不创建别名或默认路由。
    const QHostAddress server(config.serverIp);
    for (const auto &card : QNetworkInterface::allInterfaces()) {
        if (card.name() != config.interfaceName && card.humanReadableName() != config.interfaceName)
            continue;
        if (!(card.flags() & QNetworkInterface::IsUp)) return {};
        for (const auto &entry : card.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol
                && !entry.ip().isLoopback() && entry.ip() != server && entry.prefixLength() >= 0
                && server.isInSubnet(entry.ip(), entry.prefixLength()))
                return entry.ip().toString();
        }
    }
    return {};
}

QString Iec61850TimeSyncConfigPolicy::appendToPlan(
    const Iec61850TimeSyncConfig &config, ReceiverNetworkPlan *plan)
{
    if (!plan) return QStringLiteral("对时网络方案输出为空。");
    if (!config.enabled) return {};
    const auto *leg = selectedLeg(config, *plan);
    const QString error = validateInput(config, plan->directLink, leg ? leg->carrier : QString());
    if (!error.isEmpty()) return error;
    const QString ip = config.serverIp.trimmed();
    const QString interface = config.interfaceName.trimmed().isEmpty() && leg
        ? leg->carrier : config.interfaceName.trimmed();
    for (const auto &network : plan->legs) {
        if (network.addresses.contains(ip))
            return QStringLiteral("对时装置 IP 与本机或 IED 服务 IP 冲突：") + ip;
        for (const auto &peer : network.peers) {
            if (peer.ip == ip)
                return peer.interfaceName == interface ? QString()
                    : QStringLiteral("对时装置 IP 已由另一张接收方网卡使用：") + ip;
        }
    }
    if (!leg)
        return sourceAddress(config, *plan).isEmpty()
            ? QStringLiteral("所选对时网卡须已有与对时 IP 同网段的有效 IPv4 地址。") : QString();
    const QString name = leg->name;
    auto result = *plan;
    for (auto &network : result.legs) {
        if (network.name != name) continue;
        ReceiverNetworkPeer timePeer{ip, interface};
        if (result.directLink) {
            for (const auto &peer : network.peers) {
                if (peer.interfaceName != interface) continue;
                timePeer.localIp = peer.localIp;
                timePeer.localMask = peer.localMask;
                timePeer.localGateway = peer.localGateway;
                break;
            }
        }
        network.peers.append(timePeer);
    }
    const QString planError = ReceiverNetworkPlanPolicy::validate(result);
    if (!planError.isEmpty()) return QStringLiteral("对时装置网络配置无效：") + planError;
    *plan = result;
    return {};
}

QString Iec61850TimeSyncConfigPolicy::validatePlanMembership(
    const Iec61850TimeSyncConfig &config, const ReceiverNetworkPlan &plan)
{
    if (!config.enabled) return {};
    const auto *leg = selectedLeg(config, plan);
    const QString error = validateInput(config, plan.directLink, leg ? leg->carrier : QString());
    if (!error.isEmpty()) return error;
    const QString interface = config.interfaceName.trimmed().isEmpty() && leg
        ? leg->carrier : config.interfaceName.trimmed();
    for (const auto &network : plan.legs) {
        if (network.addresses.contains(config.serverIp.trimmed()))
            return QStringLiteral("对时装置 IP 与本机或 IED 服务 IP 冲突。");
        for (const auto &peer : network.peers) {
            if (peer.ip == config.serverIp.trimmed())
                return peer.interfaceName == interface ? QString()
                    : QStringLiteral("对时网卡与受控网络方案不一致。");
        }
    }
    if (!leg && !sourceAddress(config, plan).isEmpty()) return {};
    return QStringLiteral("对时装置未包含在受控网络方案中，或所选网卡没有可用源地址。");
}

QJsonObject Iec61850TimeSyncConfigPolicy::encode(
    const Iec61850TimeSyncConfig &config)
{
    return {{QStringLiteral("version"), 1},
            {QStringLiteral("enabled"), config.enabled},
            {QStringLiteral("serverIp"), config.serverIp.trimmed()},
            {QStringLiteral("interface"), config.interfaceName.trimmed()}};
}

bool Iec61850TimeSyncConfigPolicy::decode(
    const QJsonObject &object, Iec61850TimeSyncConfig *config)
{
    if (!config || object.value(QStringLiteral("version")).toInt() != 1
        || !object.value(QStringLiteral("enabled")).isBool()
        || !object.value(QStringLiteral("serverIp")).isString()
        || !object.value(QStringLiteral("interface")).isString()) {
        return false;
    }
    Iec61850TimeSyncConfig result;
    result.enabled = object.value(QStringLiteral("enabled")).toBool();
    result.serverIp = object.value(QStringLiteral("serverIp")).toString().trimmed();
    result.interfaceName = object.value(QStringLiteral("interface")).toString().trimmed();
    *config = result;
    return true;
}
