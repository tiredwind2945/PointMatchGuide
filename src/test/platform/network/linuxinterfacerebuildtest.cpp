#include "platform/network/linux/linuxinterfacerebuild.h"
#include "platform/network/common/receivernetworkplan.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QtTest>

namespace {
struct Fake {
    QString uuid = "11111111-2222-3333-4444-555555555555";
    QMap<QString, QString> profile{{"ipv4.method", "auto"}, {"ipv4.addresses", ""},
        {"ipv4.gateway", ""}, {"ipv4.routes", ""}, {"ipv4.routing-rules", ""},
        {"ipv4.route-table", "0"}, {"ipv4.route-metric", "-1"}, {"ipv4.never-default", "no"},
        {"ipv6.method", "auto"}, {"ipv6.may-fail", "yes"}};
    QStringList calls;
    QString failContains;
    bool failed = false;
    bool multiPath = false;
    bool formatListsWithSpaces = false;
    bool simulateChangedAutomaticRoute = false;
    bool extraRoute = false;
    bool wrongGatewayRoute = false;
    QString extraRouteDestination = "203.0.113.0/24";
    bool routesRestored = false, addressesRestored = false;
    bool kernelAddressesCleared = false, kernelRoutesCleared = false;
    bool inactive = false, createdProfile = false, active = true, directRoute = false;
    bool deviceAutoconnect = true;
    bool connectionSharedWithOtherCard = false;
    QString profileBinding = "eth0";
    bool dropCarrierOnActivation = false;
    bool noIpv6Router = false;
    QString deviceType = "ethernet";
    QString activationState = "30 (disconnected)";
    QJsonArray linkFlags{"BROADCAST", "MULTICAST", "UP", "LOWER_UP"};
    QString profileName;
    QByteArray globalAddresses = R"([{"ifname":"eth0","addr_info":[]},{"ifname":"eth9","addr_info":[]}])";
    QByteArray manualAddressView, manualRouteView;
    QMap<QString, int> sysctls{{"net.ipv4.conf.all.arp_ignore", 0}, {"net.ipv4.conf.eth0.arp_ignore", 1},
        {"net.ipv4.conf.eth0.arp_announce", 0}, {"net.ipv4.conf.eth0.arp_filter", 0}};
    LinuxInterfaceRebuild::Runner runner()
    {
        return [this](const QString &program, const QStringList &args, const QByteArray &input) -> LinuxInterfaceRebuild::Result {
            const auto command = program + ' ' + args.join(' ');
            calls << command;
            if (!failContains.isEmpty() && command.contains(failContains) && !failed) {
                failed = true; return {false, {}, QStringLiteral("injected error")};
            }
            if (program == "sysctl") {
                if (args.value(0) == "-n") return {true, QByteArray::number(sysctls.value(args.value(1), -1)), {}};
                if (args.value(0) == "-w") {
                    const auto key = args.value(1).section('=', 0, 0);
                    sysctls[key] = args.value(1).section('=', 1).toInt();
                    return {true, {}, {}};
                }
            }
            if (program == "nmcli") {
                if (args.contains("UUID,TYPE")) return {true, uuid.toUtf8() + ":802-3-ethernet\n", {}};
                if (args.contains("connection.interface-name,802-3-ethernet.mac-address,connection.id"))
                    return {true, profileBinding.toUtf8() + "\n\n" + (profileName.isEmpty() ? QByteArray("System profile") : profileName.toUtf8()) + '\n', {}};
                if (args.contains("UUID,DEVICE")) {
                    QByteArray rows = active ? uuid.toUtf8() + ":eth0\n" : QByteArray{};
                    if (connectionSharedWithOtherCard) rows += uuid.toUtf8() + ":eth9\n";
                    return {true, rows, {}};
                }
                if (args.contains("GENERAL.CON-UUID")) return {true, active ? uuid.toUtf8() : QByteArray("--"), {}};
                if (args.contains("GENERAL.CON-UUID,GENERAL.CON-PATH"))
                    return {true, active ? uuid.toUtf8() + "\n/org/freedesktop/NetworkManager/ActiveConnection/1\n"
                                         : QByteArray("\n\n"), {}};
                if (args.contains("GENERAL.AUTOCONNECT")) return {true, deviceAutoconnect ? "yes" : "no", {}};
                if (args.contains("GENERAL.DBUS-PATH")) return {true, "/org/freedesktop/NetworkManager/Devices/3\n", {}};
                if (args.value(0) == "device" && args.value(1) == "set" && args.contains("autoconnect")) {
                    deviceAutoconnect = args.last() == "yes";
                    return {true, {}, {}};
                }
                if (args.contains("GENERAL.TYPE")) return {true, deviceType.toUtf8(), {}};
                if (args.contains("GENERAL.STATE")) return {true, activationState.toUtf8(), {}};
                if (args.contains("UUID")) return {true, createdProfile ? uuid.toUtf8() : QByteArray{}, {}};
                if (args.contains("connection.id")) return {true, profileName.toUtf8(), {}};
                if (args.contains("connection.interface-name")) return {true, profileBinding.toUtf8(), {}};
                if (args.value(0) == "-g") {
                    auto value = profile.value(args.value(1));
                    if (args.value(1).startsWith("ipv6.") && !args.contains("-e"))
                        value.replace(":", "\\:");
                    if (formatListsWithSpaces && (args.value(1) == "ipv4.addresses"
                            || args.value(1) == "ipv4.routes" || args.value(1) == "ipv4.routing-rules"))
                        value.replace(",", ", ");
                    return {true, value.toUtf8(), {}};
                }
                if (args.value(0) == "connection" && args.value(1) == "modify") {
                    for (int i = 4; i + 1 < args.size(); i += 2) profile[args.at(i)] = args.at(i + 1);
                }
                if (args.startsWith("connection") && args.value(1) == "add") {
                    uuid = args.value(args.indexOf("connection.uuid") + 1);
                    profileName = args.value(args.indexOf("con-name") + 1);
                    for (int i = 2; i + 1 < args.size(); i += 2) {
                        if (args.at(i).startsWith("ipv4.") || args.at(i).startsWith("ipv6."))
                            profile[args.at(i)] = args.at(i + 1);
                    }
                    createdProfile = true;
                }
                if (args.contains("delete")) {
                    createdProfile = false;
                    active = false;
                }
                if (args.contains("down")) active = false;
                if (args.contains("device") && args.contains("disconnect")) {
                    active = false;
                    deviceAutoconnect = false;
                }
                if (args.contains("up")) {
                    active = true;
                    deviceAutoconnect = true;
                    kernelAddressesCleared = kernelRoutesCleared = false;
                }
                if (args.contains("up") && noIpv6Router && profile.value("ipv4.method") == "disabled"
                    && profile.value("ipv6.method") == "auto")
                    return {false, {}, QStringLiteral("模拟等待 IPv6 路由通告超时")};
                if (args.contains("up") && dropCarrierOnActivation && profile.value("ipv4.method") == "manual")
                    linkFlags = {"NO-CARRIER", "BROADCAST", "MULTICAST", "UP"};
                if (args.contains("up") && simulateChangedAutomaticRoute && profile.value("ipv4.method") == "auto")
                    extraRoute = true;
                return {true, {}, {}};
            }
            if (args.value(0) == "-j" && args.value(1) == "link") {
                const auto card = args.last();
                const QJsonObject device{{"ifname", card}, {"ifindex", card == "eth0" ? 3 : 4},
                    {"address", "02:00:00:00:00:01"}, {"link_type", "ether"}, {"flags", linkFlags}};
                return {true, QJsonDocument(QJsonArray{device}).toJson(QJsonDocument::Compact), {}};
            }
            if (args.contains("address") && args.contains("flush")) kernelAddressesCleared = true;
            if (args.contains("route") && args.contains("flush")) {
                extraRoute = false; directRoute = false; kernelRoutesCleared = true;
            }
            if (args.contains("route") && args.contains("add")) directRoute = true;
            if (args.contains("route") && args.contains("show")) {
                if (kernelRoutesCleared && !directRoute) return {true, "[]", {}};
                if (multiPath) return {true, R"([{"nexthops":[{}]}])", {}};
                if (directRoute) return {true, R"([{"dst":"192.0.2.1","protocol":"static"}])", {}};
                if (inactive && !active) return {true, "[]", {}};
                if (profile.value("ipv4.method") == "manual" && !manualRouteView.isEmpty())
                    return {true, manualRouteView, {}};
                if (profile.value("ipv4.method") == "manual" && profile.value("ipv4.routes").contains("192.0.2.1/32 192.0.2.254"))
                    return {true, R"([{"dst":"default","gateway":"192.0.2.254","protocol":"static"},{"dst":"192.0.2.254","protocol":"static"},{"dst":"192.0.2.1","gateway":"192.0.2.254","protocol":"static"}])", {}};
                if (profile.value("ipv4.method") == "manual" && profile.value("ipv4.addresses") == "192.0.2.100/24")
                    return {true, R"([{"dst":"default","gateway":"192.0.2.1","protocol":"static"}])", {}};
                if (profile.value("ipv4.method") == "manual" && profile.value("ipv4.gateway") == "192.0.2.254")
                    return {true, R"([{"dst":"default","gateway":"192.0.2.254","protocol":"static"},{"dst":"192.0.2.254","protocol":"static"},{"dst":"192.0.2.1","protocol":"static"}])", {}};
                if (profile.value("ipv4.method") == "manual")
                    return {true, R"([{"dst":"192.0.2.1","protocol":"static"}])", {}};
                if (simulateChangedAutomaticRoute) {
                    if (extraRoute)
                        return {true, QString(R"([{"dst":"%1","protocol":"static","metric":554}])").arg(extraRouteDestination).toUtf8(), {}};
                    return {true, R"([{"dst":"203.0.113.0/24","protocol":"static","metric":550}])", {}};
                }
                return {true, "[]", {}};
            }
            if (args.contains("route") && args.contains("save")) return {true, QByteArray("routes\0", 7), {}};
            if (args.contains("address") && args.contains("save")) return {true, QByteArray("addresses\0", 10), {}};
            if (args.contains("address") && args.contains("restore")) {
                addressesRestored = input == QByteArray("addresses\0", 10); kernelAddressesCleared = false;
                return {addressesRestored, {}, {}};
            }
            if (args.contains("route") && args.contains("restore")) {
                routesRestored = input == QByteArray("routes\0", 7); kernelRoutesCleared = false;
                return {routesRestored, {}, {}};
            }
            if (args.contains("address") && args.contains("show") && !args.contains("dev")) return {true, globalAddresses, {}};
            if (args.contains("address") && args.contains("show")
                && (kernelAddressesCleared || (inactive && !active) || profile.value("ipv4.method") == "disabled"))
                return {true, "[]", {}};
            if (args.contains("address") && args.contains("show") && profile.value("ipv4.method") == "manual"
                && !manualAddressView.isEmpty()) return {true, manualAddressView, {}};
            if (args.contains("address") && args.contains("show"))
                if (profile.value("ipv4.method") == "manual" && profile.value("ipv4.addresses") == "192.0.2.100/24")
                    return {true, R"([{"addr_info":[{"family":"inet","local":"192.0.2.100","prefixlen":24}]}])", {}};
            if (args.contains("address") && args.contains("show"))
                return {true, profile.value("ipv4.method") == "auto" ? QByteArray(R"([{"addr_info":[]}])") : QByteArray(R"([{"addr_info":[{"family":"inet","local":"192.0.2.100","prefixlen":24},{"family":"inet","local":"192.0.2.101","prefixlen":32}]}])"), {}};
            if (args.contains("route") && args.contains("get")) {
                if (profile.value("ipv4.routes").contains("192.0.2.1/32 192.0.2.254") && !wrongGatewayRoute)
                    return {true, R"([{"dev":"eth0","gateway":"192.0.2.254"}])", {}};
                return {true, R"([{"dev":"eth0"}])", {}};
            }
            return {true, {}, {}};
        };
    }
};
NetworkInterfaceRebuild::Target target()
{
    return {"eth0", {{"ip", "192.0.2.100"}, {"mask", "255.255.255.0"},
        {"addresses", QJsonArray{"192.0.2.100", "192.0.2.101"}},
        {"sources", QJsonArray{"192.0.2.100", "192.0.2.101"}},
        {"peers", QJsonArray{"192.0.2.1"}}, {"direct", false}}};
}
NetworkInterfaceRebuild::Target directTarget(bool carrier = true)
{
    auto desired = target();
    desired.configuration.insert("direct", true);
    desired.configuration.insert("directIedOnly", true);
    desired.configuration.insert("mask", carrier ? "255.255.255.255" : "");
    if (!carrier) {
        desired.configuration.insert("addresses", QJsonArray());
        desired.configuration.insert("ip", "");
    }
    return desired;
}
ReceiverNetworkPlan sharedPlan(int receivers)
{
    ReceiverNetworkPlan plan;
    plan.rebuildInterfaces = true;
    plan.legs = {{"A", "eth0", "255.255.255.0", {"192.0.2.100", "192.0.2.101"}, {}},
                 {"B", "eth0", "255.255.255.128", {"198.51.100.100", "198.51.100.101"}, {}}};
    for (int i = 1; i <= receivers; ++i) {
        plan.legs[0].peers.append({QStringLiteral("192.0.2.%1").arg(i), "eth0"});
        plan.legs[1].peers.append({QStringLiteral("198.51.100.%1").arg(i), "eth0"});
    }
    return plan;
}
}
class LinuxInterfaceRebuildTest : public QObject {
    Q_OBJECT
private slots:
    void success();
    void networkManagerFormatsListsWithSpaces();
    void recoveryAcceptsLegacyListFormatting();
    void rejectsMalformedProfileReadback();
    void rollbackRestoresRoutesAfterAutomaticMetricChanges();
    void rollbackPreservesUnexpectedRoutes();
    void failedApplyRestores();
    void unsafeAndChangedInput();
    void directArpSettingsRestore();
    void globalArpSettingIsNotChanged();
    void preventsOtherInterfaceIpCollision();
    void preservesOtherLegacyInterfaces();
    void static104GatewayAndRollback();
    void switchGatewayAndRollback();
    void routedPeerAndRollback();
    void sharedNetworkPrefixes_data();
    void sharedNetworkPrefixes();
    void sharedNetworkPeerLimit();
    void inactiveDirectCard_data();
    void inactiveDirectCard();
    void inactiveDirectCardRefusal_data();
    void inactiveDirectCardRefusal();
    void directLinkPreflightIgnoresProfileState_data();
    void directLinkPreflightIgnoresProfileState();
    void directLinkPreflightChecksEveryCardBeforeWriting();
    void directLinkDropsDuringApplication();
    void directCleanupReadbackRejectsResidue_data();
    void directCleanupReadbackRejectsResidue();
    void directCleanupQuiescesOldConnection_data();
    void directCleanupQuiescesOldConnection();
    void directCleanupRejectsSharedConnection();
    void replacementClearsSavedConfigAndNeverRollsBack_data();
    void replacementClearsSavedConfigAndNeverRollsBack();
    void replacementLeavesUnselectedAndSharedSavedProfilesAlone();
    void replacementPausesAutoconnect_data();
    void replacementPausesAutoconnect();
    void activationConflictDiagnostics_data();
    void activationConflictDiagnostics();
    void routeOnlyActiveProfile_data();
    void routeOnlyActiveProfile();
    void recoversRouteOnlyJournalWithoutIpv6();
    void assignsUnusedDirectRoutingTable_data();
    void assignsUnusedDirectRoutingTable();
};
void LinuxInterfaceRebuildTest::inactiveDirectCard_data()
{
    QTest::addColumn<bool>("carrier");
    QTest::newRow("ied-carrier") << true;
    QTest::newRow("route-only") << false;
}
void LinuxInterfaceRebuildTest::inactiveDirectCard()
{
    QFETCH(bool, carrier);
    const auto desired = directTarget(carrier);
    const auto makeBackend = [carrier](Fake &fake, QJsonObject &journal) {
        fake.inactive = true;
        fake.active = false;
        if (carrier)
            fake.manualAddressView = R"([{"addr_info":[{"family":"inet","local":"192.0.2.100","prefixlen":32},{"family":"inet","local":"192.0.2.101","prefixlen":32}]}])";
        auto backend = LinuxInterfaceRebuild::backend(fake.runner());
        backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
        return backend;
    };
    QJsonObject journal;
    Fake successful;
    auto backend = makeBackend(successful, journal);
    const auto error = NetworkInterfaceRebuild::apply({desired}, journal, backend);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(successful.createdProfile && successful.active);
    QCOMPARE(successful.directRoute, !carrier);
    QCOMPARE(successful.profile.value("ipv4.method"), carrier ? QString("manual") : QString("disabled"));
    QCOMPARE(successful.profile.value("ipv4.addresses"), carrier ? QString("192.0.2.100/32,192.0.2.101/32") : QString());
    QVERIFY(journal.isEmpty());

    Fake failed;
    failed.failContains = "route get";
    backend = makeBackend(failed, journal);
    const auto failure = NetworkInterfaceRebuild::apply({desired}, journal, backend);
    QVERIFY2(failure.contains("已恢复原网络配置"), qPrintable(failure));
    QVERIFY(!failed.createdProfile && !failed.active && !failed.directRoute);
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::inactiveDirectCardRefusal_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("state");
    QTest::addColumn<QString>("message");
    QTest::newRow("unmanaged") << QString("ethernet") << QString("10 (unmanaged)") << QString("未由 NetworkManager 管理");
    QTest::newRow("unavailable-with-carrier") << QString("ethernet") << QString("20 (unavailable)") << QString("暂不可用");
    QTest::newRow("activating") << QString("ethernet") << QString("40 (prepare)") << QString("40 (prepare)");
    QTest::newRow("no-state") << QString("ethernet") << QString() << QString("未返回网卡状态");
    QTest::newRow("wifi") << QString("wifi") << QString("30 (disconnected)") << QString("设备类型是“wifi”");
}
void LinuxInterfaceRebuildTest::inactiveDirectCardRefusal()
{
    QFETCH(QString, type);
    QFETCH(QString, state);
    QFETCH(QString, message);
    Fake fake;
    fake.inactive = true;
    fake.active = false;
    fake.deviceType = type;
    fake.activationState = state;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    int persistCalls = 0;
    backend.persist = [&persistCalls](const QJsonObject &) { ++persistCalls; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({directTarget()}, {}, backend);
    QVERIFY2(error.startsWith("网卡 eth0："), qPrintable(error));
    QVERIFY2(error.contains(message), qPrintable(error));
    QVERIFY(!fake.createdProfile && !fake.active);
    QCOMPARE(persistCalls, 0);
}
void LinuxInterfaceRebuildTest::directLinkPreflightIgnoresProfileState_data()
{
    QTest::addColumn<bool>("active");
    QTest::addColumn<QJsonArray>("flags");
    QTest::addColumn<QString>("message");
    const QJsonArray noCarrier{"NO-CARRIER", "BROADCAST", "MULTICAST", "UP"};
    QTest::newRow("active-without-carrier") << true << noCarrier << QString("未检测到物理链路");
    QTest::newRow("inactive-without-carrier") << false << noCarrier << QString("未检测到物理链路");
    QTest::newRow("administratively-down") << false << QJsonArray{"BROADCAST", "MULTICAST"} << QString("未启用，无法确认物理链路");
    QTest::newRow("unknown-carrier") << true << QJsonArray{"UP"} << QString("无法确认物理链路状态");
    QTest::newRow("missing-flags") << true << QJsonArray{} << QString("无法确认物理链路状态");
}
void LinuxInterfaceRebuildTest::directLinkPreflightIgnoresProfileState()
{
    QFETCH(bool, active);
    QFETCH(QJsonArray, flags);
    QFETCH(QString, message);
    Fake fake;
    fake.active = active;
    fake.linkFlags = flags;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    int persistCalls = 0;
    backend.persist = [&persistCalls](const QJsonObject &) { ++persistCalls; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({directTarget()}, {}, backend);
    QVERIFY2(error.startsWith("网卡 eth0：") && error.contains(message), qPrintable(error));
    QCOMPARE(persistCalls, 0);
    QVERIFY(!fake.createdProfile);
    QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
}
void LinuxInterfaceRebuildTest::directLinkPreflightChecksEveryCardBeforeWriting()
{
    Fake first, second;
    second.linkFlags = {"NO-CARRIER", "BROADCAST", "MULTICAST", "UP"};
    const auto firstRunner = first.runner(), secondRunner = second.runner();
    auto backend = LinuxInterfaceRebuild::backend([&](const QString &program, const QStringList &args, const QByteArray &input) {
        return args.contains("eth1") ? secondRunner(program, args, input) : firstRunner(program, args, input);
    });
    int persistCalls = 0;
    backend.persist = [&persistCalls](const QJsonObject &) { ++persistCalls; return QString(); };
    auto secondTarget = directTarget(false);
    secondTarget.interfaceName = "eth1";
    const auto error = NetworkInterfaceRebuild::apply({directTarget(), secondTarget}, {}, backend);
    QVERIFY2(error.startsWith("网卡 eth1：未检测到物理链路"), qPrintable(error));
    QCOMPARE(persistCalls, 0);
    QCOMPARE(first.profile.value("ipv4.method"), QString("auto"));
}
void LinuxInterfaceRebuildTest::directLinkDropsDuringApplication()
{
    Fake fake;
    fake.dropCarrierOnActivation = true;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject journal;
    backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({directTarget()}, journal, backend);
    QVERIFY2(error.startsWith("网卡 eth0：未检测到物理链路"), qPrintable(error));
    QVERIFY2(error.contains("已恢复原网络配置"), qPrintable(error));
    QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::directCleanupReadbackRejectsResidue_data()
{
    QTest::addColumn<QString>("resource");
    QTest::addColumn<QByteArray>("output");
    QTest::addColumn<QString>("reason");
    QTest::newRow("address-remains") << QString("address")
        << QByteArray(R"([{"addr_info":[{"family":"inet","local":"192.0.2.20","prefixlen":24}]}])")
        << QString("清理后仍有 IPv4 地址");
    QTest::newRow("route-remains") << QString("route")
        << QByteArray(R"([{"dst":"192.0.2.1","protocol":"static"}])")
        << QString("清理后仍有 IPv4 路由");
    QTest::newRow("no-address-data") << QString("address") << QByteArray("[{}]") << QString("无法确认 IPv4 地址已清空");
    QTest::newRow("invalid-route-data") << QString("route") << QByteArray("{}") << QString("无法确认 IPv4 路由已清空");
    QTest::newRow("autoconnect-reenabled") << QString("GENERAL.AUTOCONNECT") << QByteArray("yes")
        << QString("自动连接被重新启用");
    QTest::newRow("connection-reappears") << QString("GENERAL.CON-UUID") << QByteArray("11111111-2222-3333-4444-555555555555")
        << QString("检测到活动连接");
}
void LinuxInterfaceRebuildTest::directCleanupReadbackRejectsResidue()
{
    QFETCH(QString, resource);
    QFETCH(QByteArray, output);
    QFETCH(QString, reason);
    Fake fake;
    const auto run = fake.runner();
    bool injected = false, newProfileActivated = false;
    auto backend = LinuxInterfaceRebuild::backend([&](const QString &program, const QStringList &args, const QByteArray &input) {
        if (program == "nmcli" && args.contains("up") && fake.profile.value("ipv4.method") == "manual")
            newProfileActivated = true;
        const bool reading = (program == "ip" || program == "nmcli") && args.contains("show");
        if (!injected && fake.kernelAddressesCleared && fake.kernelRoutesCleared
            && reading && args.contains(resource)) {
            injected = true;
            return LinuxInterfaceRebuild::Result{true, output, {}};
        }
        return run(program, args, input);
    });
    QJsonObject journal;
    backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({directTarget()}, {}, backend);
    QVERIFY2(error.contains(reason) && error.contains("未激活新配置"), qPrintable(error));
    QVERIFY2(error.contains("已恢复原网络配置"), qPrintable(error));
    QVERIFY(!newProfileActivated);
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::directCleanupQuiescesOldConnection_data()
{
    QTest::addColumn<bool>("initiallyAutomatic");
    QTest::addColumn<bool>("fail");
    QTest::newRow("success-restores-enabled") << true << false;
    QTest::newRow("success-restores-disabled") << false << false;
    QTest::newRow("rollback-restores-enabled") << true << true;
    QTest::newRow("rollback-restores-disabled") << false << true;
}
void LinuxInterfaceRebuildTest::directCleanupQuiescesOldConnection()
{
    QFETCH(bool, initiallyAutomatic);
    QFETCH(bool, fail);
    Fake fake;
    fake.deviceAutoconnect = initiallyAutomatic;
    fake.manualAddressView = R"([{"addr_info":[{"family":"inet","local":"192.0.2.100","prefixlen":32},{"family":"inet","local":"192.0.2.101","prefixlen":32}]}])";
    if (fail) fake.failContains = "route get";
    const auto run = fake.runner();
    bool oldConnectionWasActiveDuringFlush = false;
    auto backend = LinuxInterfaceRebuild::backend([&](const QString &program, const QStringList &args, const QByteArray &input) {
        if (program == "ip" && args.contains("flush") && !fake.kernelAddressesCleared
            && (fake.active || fake.deviceAutoconnect) && !fake.failed)
            oldConnectionWasActiveDuringFlush = true;
        return run(program, args, input);
    });
    QJsonObject journal;
    backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({directTarget()}, {}, backend);
    if (fail) {
        QVERIFY2(error.contains("已恢复原网络配置"), qPrintable(error));
        QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
    } else {
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
    QVERIFY(!oldConnectionWasActiveDuringFlush);
    QVERIFY(fake.calls.contains("nmcli --wait 15 connection down apath /org/freedesktop/NetworkManager/ActiveConnection/1"));
    QCOMPARE(fake.deviceAutoconnect, initiallyAutomatic);
    QVERIFY(fake.active);
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::directCleanupRejectsSharedConnection()
{
    Fake fake;
    fake.connectionSharedWithOtherCard = true;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    int persistCalls = 0;
    backend.persist = [&](const QJsonObject &) { ++persistCalls; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({directTarget()}, {}, backend);
    QVERIFY2(error.contains("旧连接同时用于其他网卡"), qPrintable(error));
    QCOMPARE(persistCalls, 0);
    QVERIFY(fake.active && fake.deviceAutoconnect && !fake.kernelAddressesCleared);
}
void LinuxInterfaceRebuildTest::replacementClearsSavedConfigAndNeverRollsBack_data()
{
    QTest::addColumn<bool>("static104");
    QTest::addColumn<QString>("failure");
    QTest::newRow("61850-activation-fails") << false << QString("connection up");
    QTest::newRow("104-activation-fails") << true << QString("connection up");
    QTest::newRow("104-cleanup-fails") << true << QString("route flush");
    QTest::newRow("104-replaces-saved-config") << true << QString();
}
void LinuxInterfaceRebuildTest::replacementClearsSavedConfigAndNeverRollsBack()
{
    QFETCH(bool, static104);
    QFETCH(QString, failure);
    Fake fake;
    fake.active = false;
    fake.inactive = true;
    fake.profile["ipv4.method"] = "manual";
    fake.profile["ipv4.addresses"] = "203.0.113.50/24";
    fake.profile["ipv4.dns"] = "192.0.2.253";
    fake.profile["ipv4.routes"] = "203.0.113.0/24";
    fake.profile["ipv4.routing-rules"] = "priority 10618 from 203.0.113.50 table 61850";
    fake.failContains = failure;
    QVector<NetworkInterfaceRebuild::Target> targets{directTarget()};
    if (static104) QVERIFY(NetworkInterfaceRebuild::targetsForStatic104(
        {{"eth0", "192.0.2.100", "255.255.255.0", "192.0.2.1"}}, &targets).isEmpty());
    const auto originalProfile = fake.profile;
    const auto error = LinuxInterfaceRebuild::replaceIpv4(targets, fake.runner());
    if (failure.isEmpty()) {
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(fake.active);
    } else {
        QVERIFY2(error.contains("injected error"), qPrintable(error));
        QVERIFY(!fake.active);
    }
    QVERIFY(!fake.deviceAutoconnect);
    QVERIFY(fake.profile != originalProfile);
    QVERIFY(fake.profile.value("ipv4.dns").isEmpty());
    QVERIFY(fake.profile.value("ipv4.routing-rules").isEmpty());
    if (static104) QVERIFY(fake.profile.value("ipv4.routes").isEmpty());
    const auto allCalls = fake.calls.join('\n');
    if (failure == "route flush") {
        QCOMPARE(fake.profile.value("ipv4.method"), QString("disabled"));
        QVERIFY(fake.profile.value("ipv4.addresses").isEmpty());
        QVERIFY(!allCalls.contains("connection up"));
    } else {
        QCOMPARE(fake.profile.value("ipv4.method"), QString("manual"));
        QCOMPARE(fake.profile.value("ipv4.addresses"), static104 ? QString("192.0.2.100/24") : QString("192.0.2.100/32,192.0.2.101/32"));
        QCOMPARE(allCalls.count("connection up"), 1);
        QVERIFY(allCalls.indexOf("route flush") < allCalls.indexOf("ipv4.method manual"));
    }
    QVERIFY(!allCalls.contains("address restore") && !allCalls.contains("route restore"));
}
void LinuxInterfaceRebuildTest::replacementLeavesUnselectedAndSharedSavedProfilesAlone()
{
    Fake fake;
    QVector<NetworkInterfaceRebuild::Target> targets;
    QVERIFY(NetworkInterfaceRebuild::targetsForStatic104(
        {{"eth0", "192.0.2.100", "255.255.255.0", "192.0.2.1"}}, &targets).isEmpty());
    const QString other = "11111111-2222-3333-4444-555555555556";
    const QString unbound = "11111111-2222-3333-4444-555555555557";
    bool wroteOtherProfile = false;
    const auto run = fake.runner();
    const auto error = LinuxInterfaceRebuild::replaceIpv4(targets, [&](const QString &program, const QStringList &args,
                                                                      const QByteArray &input) -> LinuxInterfaceRebuild::Result {
        if (program == "nmcli" && args.contains("UUID,TYPE"))
            return {true, run(program, args, input).output + other.toUtf8() + ":802-3-ethernet\n"
                + unbound.toUtf8() + ":802-3-ethernet\n", {}};
        if (program == "nmcli" && (args.contains(other) || args.contains(unbound))) {
            if (args.contains("show"))
                return {true, args.contains(other) ? QByteArray("eth9\n\nManagement\n") : QByteArray("\n\nShared profile\n"), {}};
            wroteOtherProfile = true;
            return {false, {}, QStringLiteral("不应修改其他连接")};
        }
        return run(program, args, input);
    });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(!wroteOtherProfile);
    for (const auto &command : fake.calls) QVERIFY(!command.contains("dev eth9"));
}
void LinuxInterfaceRebuildTest::replacementPausesAutoconnect_data()
{
    QTest::addColumn<bool>("initiallyActive");
    QTest::addColumn<bool>("reEnabledAfterWrite");
    QTest::addColumn<bool>("propertyDenied");
    QTest::newRow("device-disconnect-blocks-autoactivation") << true << false << false;
    QTest::newRow("nmcli-succeeds-without-setting-property") << false << false << false;
    QTest::newRow("reestablish-block-before-new-activation") << true << true << false;
    QTest::newRow("dbus-rejects-property-write") << false << false << true;
}
void LinuxInterfaceRebuildTest::replacementPausesAutoconnect()
{
    QFETCH(bool, initiallyActive);
    QFETCH(bool, reEnabledAfterWrite);
    QFETCH(bool, propertyDenied);
    Fake fake;
    fake.active = initiallyActive;
    QVector<NetworkInterfaceRebuild::Target> targets;
    QVERIFY(NetworkInterfaceRebuild::targetsForStatic104(
        {{"eth0", "192.0.2.100", "255.255.255.0", "192.0.2.1"}}, &targets).isEmpty());
    const auto run = fake.runner();
    bool flushedWithoutPause = false;
    bool activatedWithoutPause = false;
    bool disconnected = false;
    int propertyWrites = 0;
    const auto error = LinuxInterfaceRebuild::replaceIpv4(targets, [&](const QString &program, const QStringList &args,
                                                                      const QByteArray &input) -> LinuxInterfaceRebuild::Result {
        if (program == "nmcli" && args.contains("device") && args.contains("set"))
            return {true, {}, {}}; // Older nmcli can silently ignore an unsuccessful property write.
        if (program == "busctl") {
            ++propertyWrites;
            if (args.mid(4) != QStringList({"org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager/Devices/3",
                    "org.freedesktop.NetworkManager.Device", "Autoconnect", "b", "false"}))
                return {false, {}, QStringLiteral("unexpected property write")};
            if (propertyDenied) return {false, {}, QStringLiteral("Access denied")};
            fake.deviceAutoconnect = false;
            return {true, {}, {}};
        }
        if (program == "nmcli" && args.contains("disconnect")) disconnected = true;
        if (program == "ip" && args.contains("flush") && (fake.active || fake.deviceAutoconnect))
            flushedWithoutPause = true;
        if (program == "nmcli" && args.contains("up") && (fake.active || fake.deviceAutoconnect))
            activatedWithoutPause = true;
        const auto result = run(program, args, input);
        if (program == "nmcli" && args.contains("modify") && args.contains("manual") && reEnabledAfterWrite)
            fake.deviceAutoconnect = true;
        return result;
    });
    if (propertyDenied) {
        QVERIFY2(error.contains("未能暂停网卡自动连接") && error.contains("Access denied"), qPrintable(error));
        QVERIFY(!fake.kernelAddressesCleared && !fake.kernelRoutesCleared && !fake.active);
        QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
        QCOMPARE(propertyWrites, 1);
    } else {
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(fake.active && !fake.deviceAutoconnect);
        QCOMPARE(propertyWrites, reEnabledAfterWrite ? 3 : 2);
    }
    QCOMPARE(disconnected, initiallyActive);
    QVERIFY(!flushedWithoutPause && !activatedWithoutPause);
}
void LinuxInterfaceRebuildTest::activationConflictDiagnostics_data()
{
    QTest::addColumn<bool>("matched");
    QTest::addColumn<bool>("ipOnlyFailure");
    QTest::addColumn<bool>("journalAvailable");
    QTest::newRow("confirmed-conflict") << true << false << true;
    QTest::newRow("nm-success-without-ipv4") << true << true << true;
    QTest::newRow("only-unrelated-events") << false << false << true;
    QTest::newRow("journal-unavailable") << false << false << false;
}
void LinuxInterfaceRebuildTest::activationConflictDiagnostics()
{
    QFETCH(bool, matched);
    QFETCH(bool, ipOnlyFailure);
    QFETCH(bool, journalAvailable);
    Fake fake;
    if (!ipOnlyFailure) fake.failContains = "connection up";
    auto desired = directTarget();
    desired.configuration.insert("iedNamesByAddress", QJsonObject{{"192.0.2.100", "PL1002"}});
    const auto run = fake.runner();
    auto backend = LinuxInterfaceRebuild::backend([&](const QString &program, const QStringList &args, const QByteArray &input) {
        if (ipOnlyFailure && program == "ip" && args.contains("address") && args.contains("show")
            && fake.active && fake.profile.value("ipv4.method") == "manual")
            return LinuxInterfaceRebuild::Result{true, "[]", {}};
        if (program != "journalctl") return run(program, args, input);
        if (!journalAvailable) return LinuxInterfaceRebuild::Result{false, {}, QStringLiteral("no journal")};
        const auto now = QDateTime::currentMSecsSinceEpoch() * 1000;
        const auto entry = [now](const QString &card, const QString &ip, qint64 age = 0) {
            return QJsonDocument(QJsonObject{
                {"__REALTIME_TIMESTAMP", QString::number(now - age)},
                {"_SYSTEMD_UNIT", "NetworkManager.service"},
                {"MESSAGE", QStringLiteral("device (%1): IPv4 DAD result: address %2 is duplicate").arg(card, ip)}
            }).toJson(QJsonDocument::Compact) + '\n';
        };
        QByteArray events = entry("eth1", "192.0.2.100") + entry("eth0", "192.0.2.100", 10000000)
            + entry("eth0", "192.0.2.150");
        if (matched) events += entry("eth0", "192.0.2.100");
        return LinuxInterfaceRebuild::Result{true, events, {}};
    });
    QJsonObject journal;
    backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({desired}, {}, backend);
    QVERIFY(error.contains("网卡 eth0 激活失败"));
    if (matched) {
        QVERIFY2(error.contains("IPv4 地址冲突") && error.contains("IED PL1002（192.0.2.100）"), qPrintable(error));
        QVERIFY(!error.contains("192.0.2.150"));
    } else {
        QVERIFY2(error.contains("injected error") && !error.contains("地址冲突"), qPrintable(error));
    }
    QVERIFY(error.contains("已恢复原网络配置"));
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::routeOnlyActiveProfile_data()
{
    QTest::addColumn<bool>("failVerify");
    QTest::newRow("no-ipv6-router") << false;
    QTest::newRow("restore-ipv6-on-failure") << true;
}
void LinuxInterfaceRebuildTest::routeOnlyActiveProfile()
{
    QFETCH(bool, failVerify);
    Fake fake;
    fake.noIpv6Router = true;
    fake.profile["ipv6.may-fail"] = "no";
    fake.profile["ipv6.addresses"] = "2001:db8::10/64";
    fake.profile["ipv6.gateway"] = "2001:db8::1";
    fake.profile["ipv6.dns"] = "2001:db8::53,2001:db8::54";
    fake.profile["ipv6.dns-search"] = "example.test";
    fake.profile["ipv6.routes"] = "2001:db8:1::/64";
    if (failVerify) fake.failContains = "route get";
    const auto original = fake.profile;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject journal;
    backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({directTarget(false)}, journal, backend);
    if (failVerify) {
        QVERIFY2(error.contains("injected error") && error.contains("已恢复原网络配置"), qPrintable(error));
        QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
        for (auto it = original.cbegin(); it != original.cend(); ++it) {
            if (it.key().startsWith("ipv6.")) QCOMPARE(fake.profile.value(it.key()), it.value());
        }
    } else {
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(fake.profile.value("ipv4.method"), QString("disabled"));
        QCOMPARE(fake.profile.value("ipv6.method"), QString("ignore"));
        QCOMPARE(fake.profile.value("ipv6.may-fail"), QString("yes"));
        for (const auto &key : {"ipv6.addresses", "ipv6.gateway", "ipv6.dns", "ipv6.dns-search"})
            QVERIFY(fake.profile.value(key).isEmpty());
        QCOMPARE(fake.profile.value("ipv6.routes"), original.value("ipv6.routes"));
        QVERIFY(fake.directRoute);
    }
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::recoversRouteOnlyJournalWithoutIpv6()
{
    Fake fake;
    fake.profile["ipv6.method"] = "dhcp";
    const auto desired = directTarget(false);
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject snapshot;
    QVERIFY(backend.snapshot(desired, &snapshot).isEmpty());
    auto profile = snapshot.value("profile").toObject();
    for (const auto &key : profile.keys()) {
        if (key.startsWith("ipv6.")) profile.remove(key);
    }
    snapshot.insert("profile", profile);
    snapshot.remove("deviceAutoconnect");
    snapshot.insert("staged", true);
    // Simulate an older transaction that wrote the route-only profile without changing IPv6.
    QVERIFY(backend.prepare(desired, snapshot).isEmpty());
    QVERIFY(backend.clearForRestore(desired, snapshot).isEmpty());
    const auto error = backend.restore(desired, snapshot);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
    QCOMPARE(fake.profile.value("ipv6.method"), QString("dhcp"));
    QVERIFY(fake.addressesRestored && fake.routesRestored);
}
void LinuxInterfaceRebuildTest::assignsUnusedDirectRoutingTable_data()
{
    QTest::addColumn<QByteArray>("rules");
    QTest::addColumn<QByteArray>("routes");
    QTest::addColumn<int>("table");
    QTest::newRow("free") << QByteArray("[]") << QByteArray("[]") << 61850;
    QTest::newRow("already-used") << QByteArray(R"([{"table":"61850"}])")
        << QByteArray(R"([{"table":61851}])") << 61852;
    QTest::newRow("invalid-table-report") << QByteArray(R"([{"table":"unknown"}])")
        << QByteArray("[]") << 0;
}
void LinuxInterfaceRebuildTest::assignsUnusedDirectRoutingTable()
{
    QFETCH(QByteArray, rules);
    QFETCH(QByteArray, routes);
    QFETCH(int, table);
    const LinuxInterfaceRebuild::Runner runner =
        [&](const QString &program, const QStringList &args, const QByteArray &) -> LinuxInterfaceRebuild::Result {
        if (program == "ip" && args == QStringList{"-N", "-j", "-4", "rule", "show"}) return {true, rules, {}};
        if (program == "ip" && args == QStringList{"-N", "-j", "-4", "route", "show", "table", "all"}) return {true, routes, {}};
        return {false, {}, QStringLiteral("意外的路由命令")};
    };
    auto second = directTarget(false);
    second.interfaceName = "eth1";
    QVector<NetworkInterfaceRebuild::Target> targets{directTarget(), second};
    const auto error = LinuxInterfaceRebuild::assignDirectRoutingTable(&targets, runner);
    if (table) {
        QVERIFY2(error.isEmpty(), qPrintable(error));
        for (const auto &target : targets) QCOMPARE(target.configuration.value("directRouteTable").toInt(), table);
    } else {
        QVERIFY2(error.contains("无法识别"), qPrintable(error));
        for (const auto &target : targets) QVERIFY(!target.configuration.contains("directRouteTable"));
    }
}
void LinuxInterfaceRebuildTest::sharedNetworkPrefixes_data()
{
    QTest::addColumn<int>("bPrefix");
    QTest::addColumn<int>("iedPrefix");
    QTest::newRow("configured-prefixes") << 25 << 32;
    QTest::newRow("incorrect-B-local-prefix") << 32 << 32;
    QTest::newRow("incorrect-IED-alias-prefix") << 25 << 25;
}
void LinuxInterfaceRebuildTest::sharedNetworkPrefixes()
{
    QFETCH(int, bPrefix);
    QFETCH(int, iedPrefix);
    QVector<NetworkInterfaceRebuild::Target> targets;
    QVERIFY(NetworkInterfaceRebuild::targetsForPlan(sharedPlan(1), &targets).isEmpty());
    QCOMPARE(targets.size(), 1);
    Fake fake;
    fake.manualAddressView = QByteArray(R"([{"addr_info":[{"family":"inet","local":"192.0.2.100","prefixlen":24},{"family":"inet","local":"192.0.2.101","prefixlen":32},{"family":"inet","local":"198.51.100.100","prefixlen":%1},{"family":"inet","local":"198.51.100.101","prefixlen":%2}]}])")
                                 .replace("%1", QByteArray::number(bPrefix)).replace("%2", QByteArray::number(iedPrefix));
    fake.manualRouteView = R"([{"dst":"192.0.2.1","protocol":"static"},{"dst":"198.51.100.1","protocol":"static"}])";
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject journal;
    backend.persist = [&journal](const auto &state) { journal = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply(targets, journal, backend);
    if (bPrefix == 25 && iedPrefix == 32) {
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(fake.profile.value("ipv4.addresses"), QString("192.0.2.100/24,192.0.2.101/32,198.51.100.100/25,198.51.100.101/32"));
    } else {
        QVERIFY2(error.contains("掩码回读与目标不一致"), qPrintable(error));
        QVERIFY2(error.contains("已恢复原网络配置"), qPrintable(error));
        QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
        QVERIFY(fake.routesRestored && fake.addressesRestored);
    }
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::sharedNetworkPeerLimit()
{
    for (const int count : {16, 17, 32}) {
        QVector<NetworkInterfaceRebuild::Target> targets;
        QVERIFY(NetworkInterfaceRebuild::targetsForPlan(sharedPlan(count), &targets).isEmpty());
        QCOMPARE(targets.size(), 1);
        QCOMPARE(targets.first().configuration.value("peers").toArray().size(), count * 2);
        Fake fake;
        const auto error = LinuxInterfaceRebuild::validateAddressOwnership(targets, fake.runner());
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
    QVector<NetworkInterfaceRebuild::Target> targets;
    QVERIFY(!NetworkInterfaceRebuild::targetsForPlan(sharedPlan(33), &targets).isEmpty());
    QVERIFY(targets.isEmpty());
}
void LinuxInterfaceRebuildTest::routedPeerAndRollback()
{
    auto desired = target();
    desired.configuration.insert("gateway", "192.0.2.254");
    desired.configuration.insert("gatewayIp", "192.0.2.100");
    desired.configuration.insert("gatewayMask", "255.255.255.0");
    desired.configuration.insert("peerGateways", QJsonObject{{"192.0.2.1", "192.0.2.254"}});
    Fake fake;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject journal;
    backend.persist = [&journal](const auto &state) { journal = state; return QString(); };
    auto result = NetworkInterfaceRebuild::apply({desired}, journal, backend);
    QVERIFY2(result.isEmpty(), qPrintable(result));
    QCOMPARE(fake.profile.value("ipv4.routes"), QString("192.0.2.1/32 192.0.2.254,192.0.2.254/32"));
    Fake failing;
    failing.wrongGatewayRoute = true;
    auto failingBackend = LinuxInterfaceRebuild::backend(failing.runner());
    failingBackend.persist = [&journal](const auto &state) { journal = state; return QString(); };
    result = NetworkInterfaceRebuild::apply({desired}, journal, failingBackend);
    QVERIFY2(result.contains("已恢复原网络配置"), qPrintable(result));
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::switchGatewayAndRollback()
{
    auto desired = target();
    desired.configuration.insert("gateway", "192.0.2.254");
    desired.configuration.insert("gatewayIp", "192.0.2.100");
    desired.configuration.insert("gatewayMask", "255.255.255.0");
    Fake fake;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject journal;
    backend.persist = [&journal](const auto &state) { journal = state; return QString(); };
    const auto result = NetworkInterfaceRebuild::apply({desired}, journal, backend);
    QVERIFY2(result.isEmpty(), qPrintable(result));
    QCOMPARE(fake.profile.value("ipv4.gateway"), QString("192.0.2.254"));
    QCOMPARE(fake.profile.value("ipv4.routes"), QString("192.0.2.1/32,192.0.2.254/32"));
    QVERIFY(journal.isEmpty());
    Fake failing;
    failing.failContains = "route get";
    auto failingBackend = LinuxInterfaceRebuild::backend(failing.runner());
    failingBackend.persist = [&journal](const auto &state) { journal = state; return QString(); };
    const auto failure = NetworkInterfaceRebuild::apply({desired}, journal, failingBackend);
    QVERIFY2(failure.contains("已恢复原网络配置"), qPrintable(failure));
    QVERIFY(journal.isEmpty());
}
void LinuxInterfaceRebuildTest::static104GatewayAndRollback()
{
    const auto settings = QVector<NetworkStaticConfiguration::Settings>{{"eth0", "192.0.2.100", "255.255.255.0", "192.0.2.1"}};
    QVector<NetworkInterfaceRebuild::Target> targets;
    QVERIFY(NetworkInterfaceRebuild::targetsForStatic104(settings, &targets).isEmpty());
    Fake fake;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const auto &state) { saved = state; return QString(); };
    const auto success = NetworkInterfaceRebuild::apply(targets, saved, backend);
    QVERIFY2(success.isEmpty(), qPrintable(success));
    QCOMPARE(fake.profile.value("ipv4.gateway"), QString("192.0.2.1"));
    QCOMPARE(fake.profile.value("ipv4.never-default"), QString("no"));
    QVERIFY(saved.isEmpty());

    Fake failing;
    failing.failContains = "connection up";
    auto failingBackend = LinuxInterfaceRebuild::backend(failing.runner());
    failingBackend.persist = [&saved](const auto &state) { saved = state; return QString(); };
    const auto failure = NetworkInterfaceRebuild::apply(targets, saved, failingBackend);
    QVERIFY2(failure.contains("已恢复原网络配置"), qPrintable(failure));
    QCOMPARE(failing.profile.value("ipv4.method"), QString("auto"));
    QVERIFY(failing.addressesRestored && failing.routesRestored);
    QVERIFY(saved.isEmpty());
}
void LinuxInterfaceRebuildTest::success()
{
    Fake fake;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const QJsonObject &state) { saved = state; return QString(); };
    const auto result = NetworkInterfaceRebuild::apply({target()}, saved, backend);
    QVERIFY2(result.isEmpty(), qPrintable(result));
    QCOMPARE(fake.profile.value("ipv4.method"), QString("manual"));
    QCOMPARE(fake.profile.value("ipv4.addresses"), QString("192.0.2.100/24,192.0.2.101/32"));
    QCOMPARE(fake.profile.value("ipv4.routes"), QString("192.0.2.1/32"));
    QVERIFY(saved.isEmpty());
}
void LinuxInterfaceRebuildTest::networkManagerFormatsListsWithSpaces()
{
    Fake fake;
    fake.formatListsWithSpaces = true;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const QJsonObject &state) { saved = state; return QString(); };
    fake.failContains = "route get";
    const auto failure = NetworkInterfaceRebuild::apply({target()}, saved, backend);
    QVERIFY2(failure.contains("已恢复原网络配置"), qPrintable(failure));
    QVERIFY(saved.isEmpty());
    const auto success = NetworkInterfaceRebuild::apply({target()}, saved, backend);
    QVERIFY2(success.isEmpty(), qPrintable(success));
    QVERIFY(saved.isEmpty());
}
void LinuxInterfaceRebuildTest::recoveryAcceptsLegacyListFormatting()
{
    Fake fake;
    fake.profile["ipv4.addresses"] = "192.0.2.20/24,192.0.2.21/24";
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject snapshot;
    QVERIFY(backend.snapshot(target(), &snapshot).isEmpty());
    auto profile = snapshot.value("profile").toObject();
    profile.insert("ipv4.addresses", "192.0.2.20/24, 192.0.2.21/24");
    snapshot.insert("profile", profile);
    snapshot.insert("staged", true);
    QVERIFY(backend.prepare(target(), snapshot).isEmpty());
    QVERIFY(backend.clearForRestore(target(), snapshot).isEmpty());
    const auto error = backend.restore(target(), snapshot);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(fake.addressesRestored);
    QVERIFY(fake.routesRestored);
}
void LinuxInterfaceRebuildTest::rejectsMalformedProfileReadback()
{
    Fake fake;
    fake.profile["ipv4.addresses"] = "192.0.2.20/24,\r192.0.2.21/24";
    const auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject snapshot;
    QVERIFY(!backend.snapshot(target(), &snapshot).isEmpty());
}
void LinuxInterfaceRebuildTest::rollbackRestoresRoutesAfterAutomaticMetricChanges()
{
    Fake fake;
    fake.simulateChangedAutomaticRoute = true;
    fake.failContains = "route get";
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const QJsonObject &state) { saved = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({target()}, saved, backend);
    QVERIFY2(error.contains("已恢复原网络配置"), qPrintable(error));
    QVERIFY(saved.isEmpty());
}
void LinuxInterfaceRebuildTest::rollbackPreservesUnexpectedRoutes()
{
    Fake fake;
    fake.simulateChangedAutomaticRoute = true;
    fake.extraRouteDestination = "203.0.114.0/24";
    fake.failContains = "route get";
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const QJsonObject &state) { saved = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({target()}, saved, backend);
    QVERIFY2(error.contains("外部路由"), qPrintable(error));
    QVERIFY(!saved.isEmpty());
    QVERIFY(fake.extraRoute);
}
void LinuxInterfaceRebuildTest::failedApplyRestores()
{
    Fake fake;
    fake.failContains = "address flush";
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const QJsonObject &state) { saved = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({target()}, saved, backend);
    QVERIFY2(!error.isEmpty(), qPrintable(error));
    QCOMPARE(fake.profile.value("ipv4.method"), QString("auto"));
    QVERIFY(fake.addressesRestored); QVERIFY(fake.routesRestored); QVERIFY(saved.isEmpty());
}
void LinuxInterfaceRebuildTest::unsafeAndChangedInput()
{
    Fake fake;
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject snapshot;
    auto invalid = target(); invalid.interfaceName = "eth0;reboot";
    QVERIFY(!backend.snapshot(invalid, &snapshot).isEmpty());
    QVERIFY(fake.calls.isEmpty());
    fake.multiPath = true;
    QVERIFY(!backend.snapshot(target(), &snapshot).isEmpty());
    fake.multiPath = false;
    QVERIFY(backend.snapshot(target(), &snapshot).isEmpty());
    fake.profile["ipv4.method"] = "manual";
    QVERIFY(!backend.apply(target(), snapshot).isEmpty());
    QVERIFY(!backend.restore(target(), snapshot).isEmpty());
}
void LinuxInterfaceRebuildTest::directArpSettingsRestore()
{
    Fake fake;
    fake.failContains = "route get";
    auto direct = target(); direct.configuration.insert("direct", true);
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const QJsonObject &state) { saved = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({direct}, saved, backend);
    QVERIFY(!error.isEmpty());
    QCOMPARE(fake.sysctls.value("net.ipv4.conf.all.arp_ignore"), 0);
    QCOMPARE(fake.sysctls.value("net.ipv4.conf.eth0.arp_ignore"), 1);
    QCOMPARE(fake.sysctls.value("net.ipv4.conf.eth0.arp_announce"), 0);
    QCOMPARE(fake.sysctls.value("net.ipv4.conf.eth0.arp_filter"), 0);
    QVERIFY(saved.isEmpty());
}
void LinuxInterfaceRebuildTest::globalArpSettingIsNotChanged()
{
    Fake fake;
    fake.sysctls["net.ipv4.conf.all.arp_ignore"] = 1;
    auto direct = target(); direct.configuration.insert("direct", true);
    auto backend = LinuxInterfaceRebuild::backend(fake.runner());
    QJsonObject saved;
    backend.persist = [&saved](const QJsonObject &state) { saved = state; return QString(); };
    const auto error = NetworkInterfaceRebuild::apply({direct}, saved, backend);
    QVERIFY(error.contains("全局 ARP"));
    QCOMPARE(fake.sysctls.value("net.ipv4.conf.all.arp_ignore"), 1);
    QVERIFY(saved.isEmpty());
    for (const auto &call : fake.calls) QVERIFY(!call.startsWith("sysctl -w"));
}
void LinuxInterfaceRebuildTest::preventsOtherInterfaceIpCollision()
{
    Fake fake;
    QVERIFY(LinuxInterfaceRebuild::validateAddressOwnership({target()}, fake.runner()).isEmpty());
    fake.globalAddresses = R"([{"ifname":"eth9","addr_info":[{"local":"192.0.2.101"}]}])";
    QVERIFY(!LinuxInterfaceRebuild::validateAddressOwnership({target()}, fake.runner()).isEmpty());
    fake.globalAddresses = R"([{"ifname":"eth0","addr_info":[{"local":"192.0.2.101"}]}])";
    QVERIFY(LinuxInterfaceRebuild::validateAddressOwnership({target()}, fake.runner()).isEmpty());
}
void LinuxInterfaceRebuildTest::preservesOtherLegacyInterfaces()
{
    const QJsonObject selected{{"kind", "address"}, {"key", "192.0.2.101"},
        {"original", QJsonValue(QJsonValue::Null)}, {"applied", QJsonObject{{"dev", "eth0"}}}};
    const QJsonObject other{{"kind", "route"}, {"key", "198.51.100.1"},
        {"original", QJsonValue(QJsonValue::Null)}, {"applied", QJsonObject{{"dev", "eth9"}}}};
    const QJsonObject global{{"kind", "sysctl"}, {"key", "net.ipv4.conf.all.arp_ignore"}, {"original", 1}, {"applied", 0}};
    const QJsonObject state{{"version", 1}, {"phase", "committed"}, {"resources", QJsonArray{selected, other, global}}};
    QJsonObject remaining;
    QVERIFY(LinuxInterfaceRebuild::partitionLegacyState(state, {"eth0"}, &remaining).isEmpty());
    QCOMPARE(remaining.value("resources").toArray(), QJsonArray{other});
    QVERIFY(LinuxInterfaceRebuild::partitionLegacyState(state, {"eth0"}, &remaining, true).isEmpty());
    QCOMPARE(remaining.value("resources").toArray(), (QJsonArray{other, global}));
    auto invalid = state; invalid.insert("phase", "pending");
    QVERIFY(!LinuxInterfaceRebuild::partitionLegacyState(invalid, {"eth0"}, &remaining).isEmpty());
}
QTEST_GUILESS_MAIN(LinuxInterfaceRebuildTest)
#include "linuxinterfacerebuildtest.moc"
