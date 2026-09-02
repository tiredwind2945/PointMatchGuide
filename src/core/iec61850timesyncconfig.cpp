#include "iec61850timesyncconfig.h"

#include "iec61850networkvalidation.h"
#include "receivernetworkplan.h"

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
    const QString interfaceName = directLink
        ? config.interfaceName.trimmed() : carrierInterface.trimmed();
    if (interfaceName.isEmpty()) {
        return directLink
            ? QStringLiteral("多网卡直连时必须选择对时网卡。")
            : QStringLiteral("请先在左侧选择 IED 承载网卡，再启用 SNTP 对时。");
    }
    return {};
}

QString Iec61850TimeSyncConfigPolicy::appendToPlan(
    const Iec61850TimeSyncConfig &config, ReceiverNetworkPlan *plan)
{
    if (!plan)
        return QStringLiteral("对时网络方案输出为空。");
    const QString inputError = validateInput(
        config, plan->directLink, plan->carrier);
    if (!inputError.isEmpty() || !config.enabled)
        return inputError;

    const QString serverIp = config.serverIp.trimmed();
    if (plan->addresses.contains(serverIp))
        return QStringLiteral("对时装置 IP 与本机或 IED 服务 IP 冲突：") + serverIp;
    const QString expectedInterface = plan->directLink
        ? config.interfaceName.trimmed() : plan->carrier;
    for (const auto &peer : plan->peers) {
        if (peer.ip != serverIp)
            continue;
        // 远动机或监控后台可以同时提供 SNTP。复用已有对端和主机路由，
        // 避免为了同一个物理设备向网络方案追加重复 IP。
        if (peer.interfaceName == expectedInterface)
            return {};
        return QStringLiteral("对时装置 IP 已由接收方网卡 %1 使用，不能同时指定网卡 %2：%3")
            .arg(peer.interfaceName, expectedInterface, serverIp);
    }

    ReceiverNetworkPlan result = *plan;
    result.peers.append({serverIp, expectedInterface});
    const QString planError = ReceiverNetworkPlanPolicy::validate(result);
    if (!planError.isEmpty())
        return QStringLiteral("对时装置网络配置无效：") + planError;
    *plan = result;
    return {};
}

QString Iec61850TimeSyncConfigPolicy::validatePlanMembership(
    const Iec61850TimeSyncConfig &config, const ReceiverNetworkPlan &plan)
{
    const QString inputError = validateInput(config, plan.directLink, plan.carrier);
    if (!inputError.isEmpty() || !config.enabled)
        return inputError;
    const QString expectedInterface = plan.directLink
        ? config.interfaceName.trimmed() : plan.carrier;
    for (const auto &peer : plan.peers) {
        if (peer.ip == config.serverIp.trimmed()
            && peer.interfaceName == expectedInterface) {
            return {};
        }
    }
    return QStringLiteral("对时装置未包含在受控网络方案中。");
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
