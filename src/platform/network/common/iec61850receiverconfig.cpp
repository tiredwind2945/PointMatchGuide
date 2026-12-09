#include "iec61850receiverconfig.h"
#include "iec61850networkvalidation.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

Iec61850ReceiverConfig Iec61850ReceiverConfigPolicy::defaults(bool includeMonitoringBackend)
{
    Iec61850ReceiverConfig config;
    config.receivers = {{QStringLiteral("远动机1"), "remote", {}, {}, {}, true}};
    if (includeMonitoringBackend)
        config.receivers.append({QStringLiteral("监控后台"), "backend", {}, {}, {}, true});
    return config;
}

QString Iec61850ReceiverConfigPolicy::validate(
    const Iec61850ReceiverConfig &config, bool useB, bool dualNetwork, InvalidField *invalidField)
{
    if (invalidField) *invalidField = {};
    if (dualNetwork && config.directLink)
        return QStringLiteral("IEC 61850 A/B 双网仅支持交换机接入，请切换为交换机接入。");

    QSet<QString> names, ips, interfaces;
    int enabled = 0;
    for (int i = 0; i < config.receivers.size(); ++i) {
        const auto &receiver = config.receivers.at(i);
        if (invalidField) *invalidField = {i, {}};
        const QString name = receiver.name.trimmed();
        if (name.isEmpty() || names.contains(name))
            return QStringLiteral("接收方名称不能为空或重复");
        names.insert(name);
        if (receiver.role != "remote" && receiver.role != "backend")
            return name + QStringLiteral("：接收方角色无效");
        if (!receiver.enabled)
            continue;
        ++enabled;
        const auto validateLeg = [&](const QString &ip, const QString &leg) -> QString {
            if (invalidField) invalidField->field = leg == QLatin1String("A") ? QStringLiteral("a") : QStringLiteral("b");
            const QString address = ip.trimmed();
            if (address.isEmpty())
                return name + QStringLiteral("：请填写 %1 网 Client 源 IP").arg(leg);
            const QString error = Iec61850NetworkValidation::validateClientAddress(
                address, name + ' ' + leg + QStringLiteral("网"), false);
            if (!error.isEmpty())
                return error;
            if (ips.contains(address))
                return name + QStringLiteral("：%1 网 Client 源 IP 与其他已配置地址重复").arg(leg);
            ips.insert(address);
            return {};
        };
        if (dualNetwork || !useB) {
            const QString error = validateLeg(receiver.ip, QStringLiteral("A"));
            if (!error.isEmpty())
                return error;
        }
        if (dualNetwork || useB) {
            const QString error = validateLeg(receiver.ipB, QStringLiteral("B"));
            if (!error.isEmpty())
                return error;
        }
        if (config.directLink) {
            if (invalidField) invalidField->field = QStringLiteral("card");
            const QString interfaceName = receiver.directInterface.trimmed();
            if (interfaceName.isEmpty())
                return name + QStringLiteral("：请选择直连网卡");
            if (interfaces.contains(interfaceName))
                return QStringLiteral("多网卡直连要求每个启用接收方使用不同网卡");
            interfaces.insert(interfaceName);
        }
    }
    if (invalidField) *invalidField = {};
    if (enabled == 0)
        return QStringLiteral("请至少启用一个接收方");
    if (!config.directLink) {
        if ((dualNetwork || !useB) && config.switchInterface.trimmed().isEmpty())
            return QStringLiteral("请先在左侧配置 A 网 IED 承载网卡，交换机接入共用该网卡");
        if ((dualNetwork || useB) && config.switchInterfaceB.trimmed().isEmpty())
            return QStringLiteral("请先在左侧配置 B 网 IED 承载网卡，交换机接入共用该网卡");
    }
    return {};
}

QString Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation(
    const QString &clientCard, const Iec61850ReceiverConfig &config, bool useB, bool dualNetwork)
{
    const QString card = clientCard.trimmed();
    if (card.isEmpty()) return {};
    const auto conflict = [&card](const QString &other) {
        if (other.trimmed().isEmpty()) return false;
        return card == other.trimmed();
    };
    if (config.directLink) {
        for (const auto &receiver : config.receivers)
            if (receiver.enabled && conflict(receiver.directInterface))
                return QStringLiteral("104 与 61850 不能共用网卡 %1，请分别选择网卡。").arg(card);
    } else if (((dualNetwork || !useB) && conflict(config.switchInterface))
            || ((dualNetwork || useB) && conflict(config.switchInterfaceB))) {
        return QStringLiteral("104 与 61850 不能共用网卡 %1，请分别选择网卡。").arg(card);
    }
    return {};
}

QString Iec61850ReceiverConfigPolicy::encode(const Iec61850ReceiverConfig &config)
{
    QJsonArray rows;
    for (const auto &receiver : config.receivers) {
        rows.append(QJsonObject{{"name", receiver.name.trimmed()}, {"role", receiver.role},
                               {"ipA", receiver.ip.trimmed()}, {"ipB", receiver.ipB.trimmed()},
                               {"interface", receiver.directInterface.trimmed()},
                               {"localIp", receiver.localIp.trimmed()},
                               {"localMask", receiver.localMask.trimmed()},
                               {"localGateway", receiver.localGateway.trimmed()},
                               {"enabled", receiver.enabled}});
    }
    QJsonObject object{
        {"version", 2}, {"mode", config.directLink ? "direct" : "switch"},
        {"switchInterfaceA", config.switchInterface.trimmed()},
        {"switchInterfaceB", config.switchInterfaceB.trimmed()}, {"receivers", rows},
        {"routeViaGatewayA", config.routeViaGatewayA}, {"routeViaGatewayB", config.routeViaGatewayB}
    };
    if (config.directLinkVisited)
        object.insert(QStringLiteral("directLinkVisited"), true);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

bool Iec61850ReceiverConfigPolicy::decode(const QString &json, Iec61850ReceiverConfig *config)
{
    if (!config)
        return false;
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
    const QJsonObject object = document.object();
    const QString mode = object.value("mode").toString();
    const int version = object.value("version").toInt();
    if (!document.isObject() || (version != 1 && version != 2)
        || (mode != "direct" && mode != "switch") || !object.value("receivers").isArray())
        return false;
    if (object.contains("directLinkVisited") && !object.value("directLinkVisited").isBool())
        return false;
    Iec61850ReceiverConfig result;
    if ((object.contains("routeViaGatewayA") && !object.value("routeViaGatewayA").isBool())
        || (object.contains("routeViaGatewayB") && !object.value("routeViaGatewayB").isBool())) return false;
    result.routeViaGatewayA = object.value("routeViaGatewayA").toBool();
    result.routeViaGatewayB = object.value("routeViaGatewayB").toBool();
    result.directLink = mode == "direct";
    result.directLinkVisited = object.value("directLinkVisited").toBool();
    if (version == 1) {
        if (!object.value("switchInterface").isString())
            return false;
        result.switchInterface = object.value("switchInterface").toString();
    } else {
        if (!object.value("switchInterfaceA").isString()
            || !object.value("switchInterfaceB").isString())
            return false;
        result.switchInterface = object.value("switchInterfaceA").toString();
        result.switchInterfaceB = object.value("switchInterfaceB").toString();
    }
    for (const auto &value : object.value("receivers").toArray()) {
        if (!value.isObject())
            return false;
        const auto row = value.toObject();
        const QString role = row.value("role").toString();
        const QString ipAKey = version == 1 ? QStringLiteral("ip") : QStringLiteral("ipA");
        if (!row.value("enabled").isBool() || !row.value("name").isString()
            || !row.value(ipAKey).isString() || !row.value("interface").isString()
            || (version == 2 && !row.value("ipB").isString())
            || (row.contains("localIp") && !row.value("localIp").isString())
            || (row.contains("localMask") && !row.value("localMask").isString())
            || (row.contains("localGateway") && !row.value("localGateway").isString())
            || (role != "remote" && role != "backend"))
            return false;
        result.receivers.append({row.value("name").toString(), row.value("role").toString(),
                                 row.value(ipAKey).toString(),
                                 version == 2 ? row.value("ipB").toString() : QString(),
                                 row.value("interface").toString(),
                                 row.value("enabled").toBool(), row.value("localIp").toString(),
                                 row.value("localMask").toString(), row.value("localGateway").toString()});
    }
    *config = result;
    return true;
}
