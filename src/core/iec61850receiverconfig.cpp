#include "iec61850receiverconfig.h"
#include "iec61850networkvalidation.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

Iec61850ReceiverConfig Iec61850ReceiverConfigPolicy::defaults()
{
    Iec61850ReceiverConfig config;
    config.receivers = {{QStringLiteral("远动机1"), "remote", {}, {}, true},
                        {QStringLiteral("远动机2"), "remote", {}, {}, true},
                        {QStringLiteral("监控后台"), "backend", {}, {}, true}};
    return config;
}

QString Iec61850ReceiverConfigPolicy::validate(const Iec61850ReceiverConfig &config)
{
    QSet<QString> names, ips, interfaces;
    int enabled = 0;
    for (const auto &receiver : config.receivers) {
        const QString name = receiver.name.trimmed();
        if (name.isEmpty() || names.contains(name))
            return QStringLiteral("接收方名称不能为空或重复");
        names.insert(name);
        if (receiver.role != "remote" && receiver.role != "backend")
            return name + QStringLiteral("：接收方角色无效");
        if (!receiver.enabled)
            continue;
        ++enabled;
        const QString ip = receiver.ip.trimmed();
        if (ip.isEmpty())
            return name + QStringLiteral("：请填写 Client 源 IP");
        const QString error = Iec61850NetworkValidation::validateClientAddress(ip, name, false);
        if (!error.isEmpty())
            return error;
        if (ips.contains(ip))
            return name + QStringLiteral("：Client 源 IP 与其他启用的接收方重复");
        ips.insert(ip);
        if (config.directLink) {
            const QString interfaceName = receiver.directInterface.trimmed();
            if (interfaceName.isEmpty())
                return name + QStringLiteral("：请选择直连网卡");
            if (interfaces.contains(interfaceName))
                return QStringLiteral("多网卡直连要求每个启用接收方使用不同网卡");
            interfaces.insert(interfaceName);
        }
    }
    if (enabled == 0)
        return QStringLiteral("请至少启用一个接收方");
    if (!config.directLink && config.switchInterface.trimmed().isEmpty())
        return QStringLiteral("请在左侧选择 IED 网卡，交换机接入共用该网卡");
    return {};
}

QString Iec61850ReceiverConfigPolicy::encode(const Iec61850ReceiverConfig &config)
{
    QJsonArray rows;
    for (const auto &receiver : config.receivers) {
        rows.append(QJsonObject{{"name", receiver.name.trimmed()}, {"role", receiver.role},
                               {"ip", receiver.ip.trimmed()},
                               {"interface", receiver.directInterface.trimmed()},
                               {"enabled", receiver.enabled}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {"version", 1}, {"mode", config.directLink ? "direct" : "switch"},
        {"switchInterface", config.switchInterface.trimmed()}, {"receivers", rows}
    }).toJson(QJsonDocument::Compact));
}

bool Iec61850ReceiverConfigPolicy::decode(const QString &json, Iec61850ReceiverConfig *config)
{
    if (!config)
        return false;
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
    const QJsonObject object = document.object();
    const QString mode = object.value("mode").toString();
    if (!document.isObject() || object.value("version").toDouble() != 1.0
        || (mode != "direct" && mode != "switch") || !object.value("receivers").isArray()
        || !object.value("switchInterface").isString())
        return false;
    Iec61850ReceiverConfig result;
    result.directLink = mode == "direct";
    result.switchInterface = object.value("switchInterface").toString();
    for (const auto &value : object.value("receivers").toArray()) {
        if (!value.isObject())
            return false;
        const auto row = value.toObject();
        const QString role = row.value("role").toString();
        if (!row.value("enabled").isBool() || !row.value("name").isString()
            || !row.value("ip").isString() || !row.value("interface").isString()
            || (role != "remote" && role != "backend"))
            return false;
        result.receivers.append({row.value("name").toString(), row.value("role").toString(),
                                 row.value("ip").toString(), row.value("interface").toString(),
                                 row.value("enabled").toBool()});
    }
    *config = result;
    return true;
}
