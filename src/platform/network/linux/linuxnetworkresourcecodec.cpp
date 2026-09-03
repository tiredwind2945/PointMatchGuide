#include "linuxnetworkresourcecodec.h"
#include <QJsonObject>

QJsonValue LinuxNetworkResourceCodec::routeSnapshot(const QJsonArray &rows, const QString &ip)
{
    if (rows.isEmpty())
        return QJsonValue(QJsonValue::Null);
    if (rows.size() != 1)
        return QJsonObject{{"conflictingRoutes", rows}};
    auto route = rows.first().toObject();
    route.insert("dst", ip + "/32");
    // ip -N 强制数值输出，消除 /etc/iproute2/rt_protos/rt_scopes 名称映射差异。
    if (route.value("protocol").toVariant().toString() == QString::number(routeProtocol))
        route.insert("protocol", routeProtocol);
    if (route.value("scope").toVariant().toString() == "253")
        route.insert("scope", "link");
    const QString table = route.value("table").toVariant().toString();
    if (table == "main" || table == "254")
        route.remove("table");
    if (route.value("flags").isArray()) {
        QJsonArray flags;
        // linkdown 是链路运行状态，不是管理员改写路由；换线时不能据此丢失迁移权限。
        for (const auto &flag : route.value("flags").toArray())
            if (flag != "linkdown") flags.append(flag);
        if (flags.isEmpty()) route.remove("flags");
        else route.insert("flags", flags);
    }
    // metric/gateway/multipath 等非预期字段保留，用于检测外部改动。
    return route;
}
