#include "windowsnetworkresourcepolicy.h"
#include <QSet>
#include <QUuid>

bool WindowsNetworkResourcePolicy::validId(const QString &id)
{
    const QUuid uuid(id);
    return !uuid.isNull() && uuid.toString() == id;
}

QJsonObject WindowsNetworkResourcePolicy::address(const QString &ip, const QString &id)
{
    return {{"dev", id}, {"local", ip}, {"prefixlen", 32}, {"skipSource", true}, {"manual", true}};
}

QJsonObject WindowsNetworkResourcePolicy::route(const QString &ip, const QString &id)
{
    // NETMGMT 是系统协议类型，不是归属凭据；归属仍由写前记录和完整快照判定。
    return {{"dev", id}, {"dst", ip + "/32"}, {"gateway", "0.0.0.0"},
            {"metric", 5}, {"protocol", 3}, {"immortal", true}, {"publish", false},
            {"loopback", false}, {"autoconfigure", false}, {"sitePrefix", 32}, {"infinite", true}};
}

QString WindowsNetworkResourcePolicy::build(const ReceiverNetworkPlan &plan,
    const QMap<QString, QString> &interfaceIds, QVector<ManagedNetworkResource> *output)
{
    if (!output)
        return QStringLiteral("Windows 网络资源输出为空。");
    const QString error = ReceiverNetworkPlanPolicy::validate(plan);
    if (!error.isEmpty())
        return error;
    QVector<ManagedNetworkResource> result;
    QSet<QString> cards, names;
    for (const auto &networkLeg : plan.legs) {
        // 独立模拟器没有接收方 peer，仍需显式确认承载网卡存在并处于启用状态。
        if (plan.serviceOnly) {
            const QString id = interfaceIds.value(networkLeg.carrier);
            if (!validId(id))
                return QStringLiteral("%1 网承载网卡未找到：%2")
                    .arg(networkLeg.name, networkLeg.carrier);
            if (!names.contains(networkLeg.carrier)) {
                names.insert(networkLeg.carrier);
                cards.insert(id);
                result.append({"link", id, true});
            }
        }
        for (const auto &peer : networkLeg.peers) {
            const QString id = interfaceIds.value(peer.interfaceName);
            if (!validId(id) || (plan.directLink && cards.contains(id)))
                return QStringLiteral("网卡未找到，或多个接收方实际选择了同一网卡：")
                    + peer.interfaceName;
            if (!names.contains(peer.interfaceName)) {
                names.insert(peer.interfaceName);
                cards.insert(id);
                result.append({"link", id, true});
            }
        }
        const QString carrier = interfaceIds.value(networkLeg.carrier);
        if (!validId(carrier) || !cards.contains(carrier))
            return QStringLiteral("%1 网 IED 承载网卡未参与接收方网络。")
                .arg(networkLeg.name);
    }
    // 先设置收发模型，再添加地址与路由；恢复时先删除路由/地址，再恢复收发模型。
    if (plan.directLink) {
        for (const auto &id : cards) {
            result.append({"hostmode", id + "/send", true});
            result.append({"hostmode", id + "/receive", true});
        }
    }
    for (const auto &networkLeg : plan.legs) {
        const QString carrier = interfaceIds.value(networkLeg.carrier);
        for (const auto &ip : networkLeg.addresses)
            result.append({"address", ip, address(ip, carrier)});
        for (const auto &peer : networkLeg.peers)
            result.append({"route", peer.ip,
                route(peer.ip, interfaceIds.value(peer.interfaceName))});
    }
    *output = result;
    return {};
}
