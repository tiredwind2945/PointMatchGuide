#include "windowsreceivernetworkexecutor.h"
#include "platform/network/windows/windowsnetworkrows.h"
#include "platform/network/windows/windowsnetworkstate.h"
#include "platform/network/windows/windowsnetworkresourcepolicy.h"
#include <QElapsedTimer>
#include <QHostAddress>
#include <QThread>
#include <QUuid>
#include <memory>
#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

namespace {
struct TableCloser { void operator()(void *value) const { if (value) FreeMibTable(value); } };
QString failure(const QString &action, DWORD code)
{
    return code == NO_ERROR ? QString() : QStringLiteral("%1失败（Windows 错误 %2）。").arg(action).arg(code);
}
QString guidString(const GUID &guid) { return QUuid(guid).toString(); }
QString idFor(const NET_LUID &luid)
{
    GUID guid{};
    return ConvertInterfaceLuidToGuid(&luid, &guid) == NO_ERROR ? guidString(guid) : QString();
}
QString interfaceRow(const QString &id, MIB_IF_ROW2 *row)
{
    if (!WindowsNetworkResourcePolicy::validId(id))
        return QStringLiteral("网络资源 GUID 不合法。");
    const GUID guid = QUuid(id);
    *row = {};
    auto code = ConvertInterfaceGuidToLuid(&guid, &row->InterfaceLuid);
    if (code == NO_ERROR)
        code = GetIfEntry2(row);
    if (code != NO_ERROR)
        return failure(QStringLiteral("查找网卡 %1").arg(id), code);
    if (row->Type != IF_TYPE_ETHERNET_CSMACD && row->Type != IF_TYPE_IEEE80211)
        return QStringLiteral("所选网卡不是以太网或无线网卡：") + id;
    return {};
}
SOCKADDR_INET addressOf(const QString &text)
{
    SOCKADDR_INET result{};
    result.Ipv4.sin_family = AF_INET;
    result.Ipv4.sin_addr.s_addr = htonl(QHostAddress(text).toIPv4Address());
    return result;
}
QString addressText(const SOCKADDR_INET &address)
{
    return QHostAddress(ntohl(address.Ipv4.sin_addr.s_addr)).toString();
}
bool validIp(const QString &ip)
{
    return Iec61850NetworkValidation::validateClientAddress(ip, "IP", true).isEmpty();
}
QJsonObject addressSnapshot(const MIB_UNICASTIPADDRESS_ROW &row)
{
    return {{"dev", idFor(row.InterfaceLuid)}, {"local", addressText(row.Address)},
        {"prefixlen", int(row.OnLinkPrefixLength)}, {"skipSource", bool(row.SkipAsSource)},
        {"manual", row.PrefixOrigin == IpPrefixOriginManual && row.SuffixOrigin == IpSuffixOriginManual
            && row.ValidLifetime == INFINITE && row.PreferredLifetime == INFINITE}};
}
QJsonObject routeSnapshot(const MIB_IPFORWARD_ROW2 &row)
{
    return {{"dev", idFor(row.InterfaceLuid)}, {"dst", addressText(row.DestinationPrefix.Prefix) + "/32"},
        {"gateway", addressText(row.NextHop)}, {"metric", double(row.Metric)}, {"protocol", int(row.Protocol)},
        {"immortal", bool(row.Immortal)}, {"publish", bool(row.Publish)},
        {"loopback", bool(row.Loopback)}, {"autoconfigure", bool(row.AutoconfigureAddress)},
        {"sitePrefix", int(row.SitePrefixLength)},
        {"infinite", row.ValidLifetime == INFINITE && row.PreferredLifetime == INFINITE}};
}

QString readResource(const QString &kind, const QString &key, QJsonValue *value)
{
    *value = QJsonValue(QJsonValue::Null);
    if (kind == "link" || kind == "hostmode") {
        const QString id = kind == "link" ? key : key.section('/', 0, 0);
        const QString field = key.section('/', 1);
        if (kind == "hostmode" && field != "send" && field != "receive")
            return QStringLiteral("不支持的网卡收发参数。");
        MIB_IF_ROW2 link{};
        QString error = interfaceRow(id, &link);
        if (!error.isEmpty()) return error;
        if (kind == "link") {
            *value = link.AdminStatus == NET_IF_ADMIN_STATUS_UP;
            return {};
        }
        MIB_IPINTERFACE_ROW row{};
        InitializeIpInterfaceEntry(&row);
        row.Family = AF_INET;
        row.InterfaceLuid = link.InterfaceLuid;
        error = failure("读取网卡 IPv4 收发状态", GetIpInterfaceEntry(&row));
        if (error.isEmpty()) *value = field == "send" ? bool(row.WeakHostSend) : bool(row.WeakHostReceive);
        return error;
    }
    if (!validIp(key)) return QStringLiteral("网络资源 IP 不合法。");
    if (kind == "address") {
        PMIB_UNICASTIPADDRESS_TABLE raw = nullptr;
        const auto code = GetUnicastIpAddressTable(AF_INET, &raw);
        const std::unique_ptr<void, TableCloser> guard(raw);
        if (code != NO_ERROR) return failure("枚举 IPv4 地址", code);
        for (ULONG i = 0; i < raw->NumEntries; ++i) {
            const auto &row = raw->Table[i];
            if (addressText(row.Address) != key) continue;
            if (!value->isNull()) { *value = QJsonObject{{"conflict", "multiple addresses"}}; return {}; }
            *value = addressSnapshot(row);
        }
        return {};
    }
    if (kind == "route") {
        PMIB_IPFORWARD_TABLE2 raw = nullptr;
        const auto code = GetIpForwardTable2(AF_INET, &raw);
        const std::unique_ptr<void, TableCloser> guard(raw);
        if (code != NO_ERROR) return failure("枚举 IPv4 路由", code);
        for (ULONG i = 0; i < raw->NumEntries; ++i) {
            const auto &row = raw->Table[i];
            if (row.DestinationPrefix.PrefixLength != 32 || addressText(row.DestinationPrefix.Prefix) != key) continue;
            if (!value->isNull()) { *value = QJsonObject{{"conflict", "multiple routes"}}; return {}; }
            *value = routeSnapshot(row);
        }
        return {};
    }
    return QStringLiteral("不支持的网络资源类型：") + kind;
}

QString writeResource(const QString &kind, const QString &key, const QJsonValue &target)
{
    if (kind == "link" || kind == "hostmode") {
        if (!target.isBool()) return QStringLiteral("网卡参数必须为布尔值。");
        const QString id = kind == "link" ? key : key.section('/', 0, 0);
        const QString field = key.section('/', 1);
        MIB_IF_ROW2 link{};
        const QString error = interfaceRow(id, &link);
        if (!error.isEmpty()) return error;
        if (kind == "link") {
            MIB_IFROW row{};
            row.dwIndex = link.InterfaceIndex;
            row.dwAdminStatus = target.toBool() ? MIB_IF_ADMIN_STATUS_UP : MIB_IF_ADMIN_STATUS_DOWN;
            return failure("设置网卡状态", SetIfEntry(&row));
        }
        if (field != "send" && field != "receive") return QStringLiteral("非法收发参数。");
        MIB_IPINTERFACE_ROW row{};
        InitializeIpInterfaceEntry(&row);
        row.Family = AF_INET;
        row.InterfaceLuid = link.InterfaceLuid;
        auto code = GetIpInterfaceEntry(&row);
        if (code != NO_ERROR) return failure("读取 IPv4 接口", code);
        // 读改写，仅修改所管理字段；不触碰 forwarding、metric、DHCP 和 DNS。
        if (field == "send") row.WeakHostSend = target.toBool();
        else row.WeakHostReceive = target.toBool();
        row.SitePrefixLength = 0; // Windows IPv4 SetIpInterfaceEntry 要求该字段为 0。
        return failure("设置弱主机收发", SetIpInterfaceEntry(&row));
    }
    if ((kind != "address" && kind != "route") || !validIp(key)) return QStringLiteral("非法网络资源。");
    QJsonValue current;
    QString error = readResource(kind, key, &current);
    if (!error.isEmpty()) return error;
    // 先校验新旧双方，避免删除旧资源后才发现目标参数损坏。
    for (const auto &value : {current, target}) {
        if (value.isNull()) continue;
        const auto object = value.toObject();
        MIB_IF_ROW2 row{};
        error = interfaceRow(object.value("dev").toString(), &row);
        if (!error.isEmpty()) return error;
        const auto canonical = kind == "address" ? WindowsNetworkResourcePolicy::address(key, object.value("dev").toString())
            : WindowsNetworkResourcePolicy::route(key, object.value("dev").toString());
        if (object != canonical) return QStringLiteral("拒绝修改非本工具规范的地址或路由。");
    }
    const auto change = [&](const QJsonValue &value, bool create) -> QString {
        if (value.isNull()) return {};
        MIB_IF_ROW2 link{};
        const QString lookup = interfaceRow(value.toObject().value("dev").toString(), &link);
        if (!lookup.isEmpty()) return lookup;
        if (kind == "address") {
            const auto row = WindowsNetworkRows::address(key, link.InterfaceLuid);
            return failure(create ? "添加辅助 IP" : "移除辅助 IP",
                create ? CreateUnicastIpAddressEntry(&row) : DeleteUnicastIpAddressEntry(&row));
        }
        const auto row = WindowsNetworkRows::route(key, link.InterfaceLuid);
        return failure(create ? "添加接收方主机路由" : "移除接收方主机路由",
            create ? CreateIpForwardEntry2(&row) : DeleteIpForwardEntry2(&row));
    };
    error = change(current, false);
    return error.isEmpty() ? change(target, true) : error;
}

QString verify(const ReceiverNetworkPlan &plan, const QMap<QString, QString> &ids)
{
    // 地址创建是异步 DAD；不能仅因 API 返回成功就启动 Server。
    QElapsedTimer timer;
    timer.start();
    while (true) {
        bool tentative = false;
        for (const auto &networkLeg : plan.legs) {
            for (const auto &ip : networkLeg.addresses) {
                MIB_IF_ROW2 link{};
                QString error = interfaceRow(ids.value(networkLeg.carrier), &link);
                if (!error.isEmpty()) return error;
                MIB_UNICASTIPADDRESS_ROW row{};
                InitializeUnicastIpAddressEntry(&row);
                row.InterfaceLuid = link.InterfaceLuid;
                row.Address = addressOf(ip);
                error = failure("检查服务地址 " + ip, GetUnicastIpAddressEntry(&row));
                if (!error.isEmpty()) return error;
                if (row.DadState == IpDadStateTentative) tentative = true;
                else if (row.DadState != IpDadStatePreferred)
                    return QStringLiteral("%1 网地址 %2 未就绪或检测到重复地址（DAD=%3）。")
                        .arg(networkLeg.name, ip).arg(int(row.DadState));
            }
        }
        if (!tentative) break;
        if (timer.elapsed() >= 15000) return QStringLiteral("等待地址重复检测超时，请检查网线及 IP 冲突。");
        QThread::msleep(100); // 仅助手进程等待，主界面不阻塞。
    }
    for (const auto &networkLeg : plan.legs) {
        for (const auto &peer : networkLeg.peers) {
            for (const auto &ip : networkLeg.addresses) {
                const auto source = addressOf(ip), destination = addressOf(peer.ip);
                MIB_IPFORWARD_ROW2 route{};
                SOCKADDR_INET bestSource{};
                const QString error = failure("校验回程 " + ip + " → " + peer.ip,
                    GetBestRoute2(nullptr, 0, &source, &destination, 0, &route, &bestSource));
                if (!error.isEmpty()) return error;
                if (idFor(route.InterfaceLuid) != ids.value(peer.interfaceName)
                    || route.NextHop.Ipv4.sin_addr.s_addr != 0)
                    return QStringLiteral("%1 网实际回程网卡与接入方案不一致：%2 → %3。")
                        .arg(networkLeg.name, ip, peer.ip);
            }
        }
    }
    return {};
}
}
#endif

QString WindowsReceiverNetworkExecutor::inspect(QMap<QString, QString> *interfaces)
{
#ifndef Q_OS_WIN
    Q_UNUSED(interfaces);
    return QStringLiteral("仅支持 Windows。");
#else
    if (!interfaces) return QStringLiteral("网卡输出为空。");
    PMIB_IF_TABLE2 raw = nullptr;
    const auto code = GetIfTable2(&raw);
    const std::unique_ptr<void, TableCloser> guard(raw);
    if (code != NO_ERROR) return failure("枚举网卡", code);
    QMap<QString, QString> result;
    for (ULONG i = 0; i < raw->NumEntries; ++i) {
        const auto &row = raw->Table[i];
        if (row.Type == IF_TYPE_ETHERNET_CSMACD || row.Type == IF_TYPE_IEEE80211)
            result.insert(QString::fromWCharArray(row.Alias), guidString(row.InterfaceGuid));
    }
    *interfaces = result;
    return {};
#endif
}

QString WindowsReceiverNetworkExecutor::apply(const ReceiverNetworkPlan &plan, bool restoreOnly, ManagedNetworkFeedback *feedback)
{
#ifndef Q_OS_WIN
    Q_UNUSED(plan);
    Q_UNUSED(restoreOnly);
    Q_UNUSED(feedback);
    return QStringLiteral("仅支持 Windows。");
#else
    // RegCreateKeyEx 和写网络 API 同时验证实际管理员权限；非管理员无法落地任何改动。
    QMap<QString, QString> ids;
    QVector<ManagedNetworkResource> desired;
    QString error;
    if (!restoreOnly) {
        error = inspect(&ids);
        if (error.isEmpty()) error = WindowsNetworkResourcePolicy::build(plan, ids, &desired);
        if (!error.isEmpty()) return error;
        // 地址复用统一交由 Core 事务判定，且在恢复 pending 事务之后读取实况。
    }
    ManagedNetworkTransaction::Backend backend;
    backend.read = readResource;
    backend.write = writeResource;
    backend.approvedMoves = plan.approvedMoves;
    if (!restoreOnly) backend.verify = [plan, ids] { return verify(plan, ids); };
    return WindowsNetworkState::transact(desired, backend, feedback);
#endif
}
