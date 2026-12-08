#include "platform/network/common/iec61850receiverconfig.h"
#include "platform/network/common/iec61850timesyncconfig.h"
#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/common/iec61850networkrequestbuilder.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

namespace {
// 使用虚拟网卡名，测试只校验方案，不修改实际网络。
Iec61850ReceiverConfig exampleConfig()
{
    auto config = Iec61850ReceiverConfigPolicy::defaults();
    config.receivers.insert(1, {QStringLiteral("远动机2"), "remote", {}, {}, {}, true});
    config.switchInterface = "eth0";
    config.switchInterfaceB = "eth1";
    for (int row = 0; row < config.receivers.size(); ++row) {
        config.receivers[row].ip = QStringLiteral("172.16.0.%1").arg(row + 1);
        config.receivers[row].ipB = QStringLiteral("172.17.0.%1").arg(row + 1);
        config.receivers[row].directInterface = QStringLiteral("eth%1").arg(row);
    }
    return config;
}
}

class Iec61850ReceiverConfigTest : public QObject
{
    Q_OBJECT
private slots:
    void directIedOnlyUsesSelectedAddressesAndPeerRoutes()
    {
        auto config = exampleConfig();
        config.directLink = true;
        config.receivers.removeAt(1);
        config.receivers[0].localIp = "203.0.113.90"; // 旧下行配置不参与新方案。
        const QVector<Iec61850IedAddressRow> ieds{{"selected", "192.0.2.15", {}, true},
                                                 {"ignored", "192.0.2.16", {}, false}};
        ReceiverNetworkPlan plan;
        const auto error = ReceiverNetworkPlanPolicy::buildDirectIedOnly(config, false, ieds, &plan);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(plan.legs.first().addresses, QStringList{"192.0.2.15"});
        QCOMPARE(plan.legs.first().mask, QString("255.255.255.255"));
        const auto peers = plan.legs.first().peers;
        QCOMPARE(peers.size(), 2);
        QVERIFY(peers[0].localIp.isEmpty() && peers[1].localIp.isEmpty());
        QCOMPARE(peers[1].interfaceName, QString("eth2"));
        Iec61850TimeSyncConfig sync{true, "172.16.0.9", "eth2"};
        QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(sync, &plan).isEmpty());
        QCOMPARE(Iec61850TimeSyncConfigPolicy::sourceAddress(sync, plan), QString("192.0.2.15"));
        ReceiverNetworkPlan decoded;
        QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(plan), &decoded));
        QVERIFY(decoded.directIedOnly);
        QCOMPARE(decoded.legs.first().peers.last().interfaceName, QString("eth2"));
        QCOMPARE(decoded.legs.first().iedNamesByAddress, QJsonObject({{"192.0.2.15", "selected"}}));
        decoded.legs.first().iedNamesByAddress.insert("192.0.2.16", "ignored");
        QVERIFY(!ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(decoded), &decoded));
        config.receivers[1].ip = "192.0.2.15";
        QVERIFY(!ReceiverNetworkPlanPolicy::buildDirectIedOnly(config, false, ieds, &decoded).isEmpty());
        config.receivers[1].ip = "172.16.0.3";
        QVERIFY(!ReceiverNetworkPlanPolicy::buildDirectIedOnly(config, true, ieds, &decoded).isEmpty());
    }
    void defaultsRespectMonitoringBackendSelection();
    void independent104Card();
    void singleReceiverDualAddressRoundTrip();
    void threeReceiversAndSingleReceiver();
    void invalidInputs_data();
    void invalidInputs();
    void roundTripAndCorruptInput();
    void directLinkVisitMarkerCodec();
    void directLocalAddressCodec();
    void rebuildDirectPlan();
    void dualSwitchPlan();
    void largePlanPreservesOrderAndRejectsDuplicateIedAddresses();
    void singleNetworkDirectPlan_data();
    void singleNetworkDirectPlan();
    void timeSyncValidationAndCodec();
    void directTimeSyncUsesSelectedCard();
    void switchRoutingAndMultisubnetIeds();
};

void Iec61850ReceiverConfigTest::switchRoutingAndMultisubnetIeds()
{
    auto config = exampleConfig();
    config.receivers.resize(1);
    config.receivers[0].ip = "198.51.100.20";
    const QVector<Iec61850IedAddressRow> ieds{{"IED", "203.0.113.10", {}, true}};
    Iec61850NetworkSettings network{"eth0", "192.0.2.100", "255.255.255.0", "192.0.2.254"};
    ReceiverNetworkPlan plan, decoded;
    QVERIFY(ReceiverNetworkPlanPolicy::build(config, network, {}, false, false, ieds, &plan, true).isEmpty());
    QVERIFY(!plan.legs.first().routeViaGateway);
    config.routeViaGatewayA = true;
    Iec61850ReceiverConfig restored;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(Iec61850ReceiverConfigPolicy::encode(config), &restored));
    QVERIFY(restored.routeViaGatewayA);
    QVERIFY(ReceiverNetworkPlanPolicy::build(restored, network, {}, false, false, ieds, &plan, true).isEmpty());
    QVERIFY(plan.legs.first().routeViaGateway);
    QVERIFY(ReceiverNetworkPlanPolicy::preview(plan).contains("网关 192.0.2.254"));
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(plan), &decoded));
    QVERIFY(decoded.legs.first().routeViaGateway);
    network.gateway.clear();
    QVERIFY(!ReceiverNetworkPlanPolicy::build(restored, network, {}, false, false, ieds, &plan, true).isEmpty());
    network.gateway = "192.0.3.1";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(restored, network, {}, false, false, ieds, &plan, true).isEmpty());
    network.gateway = "192.0.2.254";
    restored.receivers[0].ip = network.gateway;
    QVERIFY(!ReceiverNetworkPlanPolicy::build(restored, network, {}, false, false, ieds, &plan, true).isEmpty());
    restored.directLink = true;
    restored.receivers[0].directInterface = "eth0";
    restored.receivers[0].localIp = "192.0.2.100";
    restored.receivers[0].localMask = "255.255.255.0";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(restored, network, {}, false, false, ieds, &plan, true).isEmpty());
}

void Iec61850ReceiverConfigTest::directTimeSyncUsesSelectedCard()
{
    auto receivers = exampleConfig();
    receivers.receivers.resize(2);
    receivers.directLink = true;
    receivers.receivers[0].localIp = "172.16.0.100";
    receivers.receivers[0].localMask = "255.255.255.0";
    receivers.receivers[1].ip = "192.168.20.2";
    receivers.receivers[1].localIp = "192.168.20.100";
    receivers.receivers[1].localMask = "255.255.255.0";
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers,
        {"eth0", "172.16.0.100", "255.255.255.0", {}}, {}, false, false,
        {{"IED", "172.16.0.101", {}, true}}, &plan, true).isEmpty());
    Iec61850TimeSyncConfig sync{true, "192.168.20.3", "eth1"};
    QCOMPARE(Iec61850TimeSyncConfigPolicy::sourceAddress(sync, plan), QString("192.168.20.100"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(sync, &plan).isEmpty());
    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(sync, plan).isEmpty());
    auto decoded = ReceiverNetworkPlan{};
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(plan), &decoded));
    sync.serverIp = "192.168.21.3";
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(sync, &plan).isEmpty());
}

void Iec61850ReceiverConfigTest::rebuildDirectPlan()
{
    auto config = exampleConfig();
    config.directLink = true;
    config.receivers.resize(2);
    config.receivers[0].ip = "172.16.0.1";
    config.receivers[0].localIp = "172.16.0.100";
    config.receivers[0].localMask = "255.255.255.0";
    config.receivers[1].ip = "192.168.20.2";
    config.receivers[1].localIp = "192.168.20.100";
    config.receivers[1].localMask = "255.255.255.0";
    config.receivers[1].localGateway = "192.168.20.1";
    const Iec61850NetworkSettings first{"eth0", "172.16.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{{"IED", "172.16.0.101", {}, true}};
    ReceiverNetworkPlan plan, decoded;
    QVERIFY(ReceiverNetworkPlanPolicy::build(config, first, {}, false, false, ieds, &plan, true).isEmpty());
    QVERIFY(plan.rebuildInterfaces);
    QCOMPARE(plan.legs.first().peers[1].localIp, QString("192.168.20.100"));
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(plan), &decoded));
    QCOMPARE(decoded.legs.first().peers[1].localMask, QString("255.255.255.0"));
    QCOMPARE(decoded.legs.first().peers[1].localGateway, QString("192.168.20.1"));
    auto switched = config;
    switched.directLink = false;
    ReceiverNetworkPlan switchPlan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(switched, first, {}, false, false, ieds, &switchPlan, true).isEmpty());
    QCOMPARE(switchPlan.legs.first().peers[1].interfaceName, first.netcard);
    QVERIFY(switchPlan.legs.first().peers[1].localGateway.isEmpty());
    QCOMPARE(switched.receivers[1].localGateway, QString("192.168.20.1"));
    auto conflicting = ReceiverNetworkPlanPolicy::encode(plan);
    conflicting.insert("reserved104Interface", "eth1");
    QVERIFY(!ReceiverNetworkPlanPolicy::decode(conflicting, &decoded));
    conflicting.insert("reserved104Interface", 7);
    QVERIFY(!ReceiverNetworkPlanPolicy::decode(conflicting, &decoded));
    conflicting = ReceiverNetworkPlanPolicy::encode(plan);
    conflicting.insert("reserved104Interfaces", QJsonArray{"eth9", "eth1"});
    QVERIFY(!ReceiverNetworkPlanPolicy::decode(conflicting, &decoded));
    conflicting.insert("reserved104Interfaces", QJsonArray{"eth9", "eth8"});
    QVERIFY(ReceiverNetworkPlanPolicy::decode(conflicting, &decoded));
    QCOMPARE(decoded.reserved104Interfaces, QStringList({"eth9", "eth8"}));
    config.receivers[1].localIp = "172.16.0.100";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(config, first, {}, false, false, ieds, &plan, true).isEmpty());
    config.receivers[1].localIp = "192.168.21.100";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(config, first, {}, false, false, ieds, &plan, true).isEmpty());
    config.receivers[1].localIp.clear();
    QVERIFY(!ReceiverNetworkPlanPolicy::build(config, first, {}, false, false, ieds, &plan, true).isEmpty());
}

void Iec61850ReceiverConfigTest::directLocalAddressCodec()
{
    auto config = exampleConfig();
    config.directLink = true;
    config.receivers[0].localIp = "172.16.0.100";
    config.receivers[0].localMask = "255.255.255.0";
    config.receivers[1].localIp = "192.168.1.100";
    config.receivers[1].localMask = "255.255.255.128";
    auto object = QJsonDocument::fromJson(Iec61850ReceiverConfigPolicy::encode(config).toUtf8()).object();
    Iec61850ReceiverConfig decoded;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(QString::fromUtf8(QJsonDocument(object).toJson()), &decoded));
    QCOMPARE(decoded.receivers[0].localIp, config.receivers[0].localIp);
    QCOMPARE(decoded.receivers[1].localMask, config.receivers[1].localMask);
    auto rows = object.value("receivers").toArray();
    auto oldRows = rows;
    auto oldRow = oldRows.at(0).toObject();
    oldRow.remove("localIp");
    oldRow.remove("localMask");
    oldRows.replace(0, oldRow);
    auto oldObject = object;
    oldObject.insert("receivers", oldRows);
    Iec61850ReceiverConfig oldDecoded;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(QString::fromUtf8(QJsonDocument(oldObject).toJson()), &oldDecoded));
    QVERIFY(oldDecoded.receivers[0].localIp.isEmpty());
    QVERIFY(oldDecoded.receivers[0].localMask.isEmpty());
    auto row = rows.at(0).toObject();
    row.insert("localIp", 7);
    rows.replace(0, row);
    object.insert("receivers", rows);
    QVERIFY(!Iec61850ReceiverConfigPolicy::decode(QString::fromUtf8(QJsonDocument(object).toJson()), &decoded));
    QCOMPARE(decoded.receivers[0].localIp, config.receivers[0].localIp);
}

void Iec61850ReceiverConfigTest::independent104Card()
{
    auto config = exampleConfig();
    QVERIFY(Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("", config).isEmpty());
    QVERIFY(Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth9", config).isEmpty());
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth0", config).isEmpty());
    QVERIFY(Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth1", config).isEmpty());
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth1", config, false, true).isEmpty());
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth1", config, true, false).isEmpty());
    config.directLink = true;
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth2", config).isEmpty());
    config.receivers[2].enabled = false;
    QVERIFY(Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth2", config).isEmpty());
    config.receivers[2].directInterface = "eth9";
    QVERIFY(Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation("eth9", config).isEmpty());
}

void Iec61850ReceiverConfigTest::directLinkVisitMarkerCodec()
{
    auto config = Iec61850ReceiverConfigPolicy::defaults(false);
    Iec61850ReceiverConfig decoded;
    const auto unvisited = Iec61850ReceiverConfigPolicy::encode(config);
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(unvisited, &decoded));
    QVERIFY(!decoded.directLinkVisited);
    config.directLinkVisited = true;
    const auto visited = Iec61850ReceiverConfigPolicy::encode(config);
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(visited, &decoded));
    QVERIFY(decoded.directLinkVisited);
    auto object = QJsonDocument::fromJson(visited.toUtf8()).object();
    object.insert("directLinkVisited", "true");
    QVERIFY(!Iec61850ReceiverConfigPolicy::decode(QString::fromUtf8(QJsonDocument(object).toJson()), &decoded));
}

void Iec61850ReceiverConfigTest::defaultsRespectMonitoringBackendSelection()
{
    const auto legacy = Iec61850ReceiverConfigPolicy::defaults();
    QCOMPARE(legacy.receivers.size(), 2);
    QCOMPARE(legacy.receivers[0].name, QString("远动机1"));
    QCOMPARE(legacy.receivers[0].role, QString("remote"));
    QCOMPARE(legacy.receivers[1].name, QString("监控后台"));
    QCOMPARE(legacy.receivers[1].role, QString("backend"));
    QVERIFY(legacy.receivers[0].enabled); QVERIFY(legacy.receivers[1].enabled);
    QCOMPARE(Iec61850ReceiverConfigPolicy::encode(Iec61850ReceiverConfigPolicy::defaults(true)),
             Iec61850ReceiverConfigPolicy::encode(legacy));

    const auto remoteOnly = Iec61850ReceiverConfigPolicy::defaults(false);
    QCOMPARE(remoteOnly.receivers.size(), 1);
    QCOMPARE(remoteOnly.receivers[0].name, QString("远动机1"));
    QCOMPARE(remoteOnly.receivers[0].role, QString("remote"));
    QVERIFY(remoteOnly.receivers[0].enabled);
    QVERIFY(remoteOnly.receivers[0].ip.isEmpty()); QVERIFY(remoteOnly.receivers[0].ipB.isEmpty());
    QVERIFY(!remoteOnly.directLink);
}

void Iec61850ReceiverConfigTest::singleReceiverDualAddressRoundTrip()
{
    auto config = Iec61850ReceiverConfigPolicy::defaults(false);
    config.switchInterface = "eth0"; config.switchInterfaceB = "eth1";
    config.receivers[0].ip = "172.16.0.1"; config.receivers[0].ipB = "172.17.0.1";
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config, false, true).isEmpty());
    const QString encoded = Iec61850ReceiverConfigPolicy::encode(config);
    Iec61850ReceiverConfig decoded;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(encoded, &decoded));
    QCOMPARE(decoded.receivers.size(), 1);
    QCOMPARE(decoded.receivers[0].name, QString("远动机1"));
    QCOMPARE(decoded.receivers[0].role, QString("remote"));
    QCOMPARE(decoded.receivers[0].ip, QString("172.16.0.1"));
    QCOMPARE(decoded.receivers[0].ipB, QString("172.17.0.1"));
    QVERIFY(decoded.receivers[0].enabled);
    QCOMPARE(Iec61850ReceiverConfigPolicy::encode(decoded), encoded);
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(decoded, false, true).isEmpty());

    config.receivers.append({QStringLiteral("监控后台"), "backend", "172.16.0.2", "172.17.0.2", {}, true});
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config, false, true).isEmpty());
    decoded = Iec61850ReceiverConfigPolicy::defaults(false);
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(Iec61850ReceiverConfigPolicy::encode(config), &decoded));
    QCOMPARE(decoded.receivers.size(), 2);
    QCOMPARE(decoded.receivers[1].role, QString("backend"));
    QCOMPARE(decoded.receivers[1].ipB, QString("172.17.0.2"));
}

void Iec61850ReceiverConfigTest::threeReceiversAndSingleReceiver()
{
    auto config = exampleConfig();
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
    config.directLink = true;
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
    config.receivers[1].enabled = false;
    config.receivers[1].ip.clear();
    config.receivers[2].enabled = false;
    config.receivers[2].directInterface.clear();
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
    config.receivers[0].enabled = false;
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
}

void Iec61850ReceiverConfigTest::invalidInputs_data()
{
    QTest::addColumn<int>("kind");
    for (int i = 0; i < 14; ++i)
        QTest::newRow(qPrintable(QString::number(i))) << i;
}

void Iec61850ReceiverConfigTest::invalidInputs()
{
    QFETCH(int, kind);
    auto config = exampleConfig();
    switch (kind) {
    case 0: config.receivers[0].ip.clear(); break;
    case 1: config.receivers[0].ip = "172.16.0.256"; break;
    case 2: config.receivers[0].ip = "172.16.00.1"; break;
    case 3: config.receivers[0].ip = "127.0.0.1"; break;
    case 4: config.receivers[0].ip = "224.0.0.1"; break;
    case 5: config.receivers[0].ip = "172.16.0.1:102"; break;
    case 6: config.receivers[0].ip = config.receivers[1].ip; break;
    case 7: config.receivers[0].name.clear(); break;
    case 8: config.receivers[0].name = config.receivers[1].name; break;
    case 9: config.receivers[0].role = "invalid"; break;
    case 10: config.switchInterface.clear(); break;
    case 11:
        config.directLink = true;
        config.receivers[2].directInterface = config.receivers[0].directInterface;
        break;
    case 12:
        config.directLink = true;
        config.receivers[2].directInterface.clear();
        break;
    case 13: config.receivers.clear(); break;
    }
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
}

void Iec61850ReceiverConfigTest::roundTripAndCorruptInput()
{
    auto config = exampleConfig();
    config.directLink = true;
    const QString encoded = Iec61850ReceiverConfigPolicy::encode(config);
    Iec61850ReceiverConfig decoded;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(encoded, &decoded));
    QCOMPARE(Iec61850ReceiverConfigPolicy::encode(decoded), encoded);
    // 解析失败不得覆盖调用方已有数据。
    for (const auto &bad : QStringList{"", "[]", "{", "{}",
             "{\"version\":2,\"mode\":\"switch\",\"receivers\":[]}",
             "{\"version\":1,\"mode\":\"switch\",\"receivers\":[{}]}"}) {
        QVERIFY(!Iec61850ReceiverConfigPolicy::decode(bad, &decoded));
        QCOMPARE(Iec61850ReceiverConfigPolicy::encode(decoded), encoded);
    }
    QVERIFY(!Iec61850ReceiverConfigPolicy::decode(encoded, nullptr));
}

void Iec61850ReceiverConfigTest::dualSwitchPlan()
{
    const auto receivers = exampleConfig();
    const Iec61850NetworkSettings networkA{
        "eth0", "172.16.0.100", "255.255.255.0", {}};
    const Iec61850NetworkSettings networkB{
        "eth1", "172.17.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{
        {"IED1", "172.16.0.101", "172.17.0.101", true},
        {"IED2", "172.16.0.102", "172.17.0.102", true}};
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(
        receivers, networkA, networkB, false, true, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.size(), 2);
    QCOMPARE(plan.legs.at(0).name, QString("A"));
    QCOMPARE(plan.legs.at(1).name, QString("B"));
    QCOMPARE(plan.legs.at(0).carrier, QString("eth0"));
    QCOMPARE(plan.legs.at(1).carrier, QString("eth1"));
    QCOMPARE(plan.legs.at(0).peers.first().ip, QString("172.16.0.1"));
    QCOMPARE(plan.legs.at(1).peers.first().ip, QString("172.17.0.1"));
    const Iec61850TimeSyncConfig timeSync{true, "172.16.0.50", "eth0"};
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(timeSync, &plan).isEmpty());
    QCOMPARE(plan.legs.at(0).peers.last().ip, QString("172.16.0.50"));
    QCOMPARE(plan.legs.at(0).peers.last().interfaceName, QString("eth0"));
    QCOMPARE(plan.legs.at(1).peers.size(), receivers.receivers.size());
    const Iec61850TimeSyncConfig timeSyncB{true, "172.17.0.50", "eth1"};
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(timeSyncB, &plan).isEmpty());
    QCOMPARE(Iec61850TimeSyncConfigPolicy::sourceAddress(timeSyncB, plan), QString("172.17.0.100"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(timeSyncB, plan).isEmpty());
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(
        {true, "172.16.0.50", "missing-sntp-card"}, &plan).isEmpty());
    QVERIFY(Iec61850TimeSyncConfigPolicy::sourceAddress(
        {true, "172.16.0.50", "missing-sntp-card"}, plan).isEmpty());

    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(timeSync, plan).isEmpty());

    QVector<Iec61850IedAddressRow> bulkIeds;
    bulkIeds.reserve(170);
    for (int i = 0; i < 170; ++i) {
        bulkIeds.append({QStringLiteral("IED%1").arg(i + 1),
            QStringLiteral("172.16.0.%1").arg(i + 10),
            QStringLiteral("172.17.0.%1").arg(i + 10), true});
    }
    auto bulkA = networkA;
    auto bulkB = networkB;
    bulkA.ip = "172.16.0.250";
    bulkB.ip = "172.17.0.250";
    QVERIFY(ReceiverNetworkPlanPolicy::build(
        receivers, bulkA, bulkB, false, true, bulkIeds, &plan).isEmpty());
    QCOMPARE(plan.legs.at(0).addresses.size(), 171);
    QCOMPARE(plan.legs.at(1).addresses.size(), 171);

    auto direct = receivers;
    direct.directLink = true;
    QVERIFY(!ReceiverNetworkPlanPolicy::build(
        direct, networkA, networkB, false, true, ieds, &plan).isEmpty());
    QVERIFY(plan.legs.isEmpty());
    auto incomplete = ieds;
    incomplete[1].ipB.clear();
    QVERIFY(!ReceiverNetworkPlanPolicy::build(
        receivers, networkA, networkB, false, true, incomplete, &plan).isEmpty());
    auto withGooseOnly = ieds;
    withGooseOnly.append({"IED_GOOSE_ONLY", {}, {}, true});
    QVERIFY(ReceiverNetworkPlanPolicy::build(
        receivers, networkA, networkB, false, true, withGooseOnly, &plan).isEmpty());
    QCOMPARE(plan.legs.at(0).addresses.size(), 3);
    QCOMPARE(plan.legs.at(1).addresses.size(), 3);
    auto sameCardB = networkB;
    sameCardB.netcard = networkA.netcard;
    QVERIFY(ReceiverNetworkPlanPolicy::build(
        receivers, networkA, sameCardB, false, true, ieds, &plan).isEmpty());
    const Iec61850TimeSyncConfig sharedCardSync{true, "172.17.0.1", networkA.netcard};
    QCOMPARE(Iec61850TimeSyncConfigPolicy::sourceAddress(sharedCardSync, plan), networkB.ip);
}

void Iec61850ReceiverConfigTest::largePlanPreservesOrderAndRejectsDuplicateIedAddresses()
{
    auto receivers = Iec61850ReceiverConfigPolicy::defaults(false);
    receivers.switchInterface = "eth0";
    receivers.receivers[0].ip = "198.51.100.21";
    const Iec61850NetworkSettings network{"eth0", "10.1.0.1", "255.255.0.0", {}};
    QVector<Iec61850IedAddressRow> ieds{{"carrier", "10.1.0.1", {}, true}};
    for (int i = 0; i < 1024; ++i)
        ieds.append({QStringLiteral("IED%1").arg(i),
                     QStringLiteral("10.1.%1.%2").arg(i / 254).arg(i % 254 + 2), {}, true});
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.first().addresses.size(), 1025);
    QCOMPARE(plan.legs.first().addresses.first(), network.ip);
    QCOMPARE(plan.legs.first().addresses.at(1), ieds.at(1).ipA);
    QCOMPARE(plan.legs.first().addresses.last(), ieds.last().ipA);
    ieds.append({"duplicate", ieds.last().ipA, {}, true});
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    QVERIFY(plan.legs.isEmpty());
    ieds.last().selected = false;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.first().addresses.size(), 1025);
}

void Iec61850ReceiverConfigTest::singleNetworkDirectPlan_data()
{
    QTest::addColumn<bool>("useB");
    QTest::newRow("single-A") << false;
    QTest::newRow("single-B") << true;
}

void Iec61850ReceiverConfigTest::singleNetworkDirectPlan()
{
    QFETCH(bool, useB);
    auto receivers = exampleConfig();
    receivers.directLink = true;
    receivers.receivers[2].enabled = false;
    receivers.receivers[2].directInterface.clear();
    const Iec61850NetworkSettings a{"eth0", "172.16.0.100", "255.255.255.0", {}};
    const Iec61850NetworkSettings b{"eth1", "172.17.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{
        {"IED1", "172.16.0.101", "172.17.0.101", true}};
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, a, b, useB, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.size(), 1);
    const auto &leg = plan.legs.first();
    QCOMPARE(leg.name, QString(useB ? "B" : "A"));
    QCOMPARE(leg.carrier, QString(useB ? "eth1" : "eth0"));
    QCOMPARE(leg.addresses, (QStringList{useB ? "172.17.0.100" : "172.16.0.100",
                                       useB ? "172.17.0.101" : "172.16.0.101"}));
    QCOMPARE(leg.peers.size(), 2);
    QCOMPARE(leg.peers[0].ip, QString(useB ? "172.17.0.1" : "172.16.0.1"));
    QCOMPARE(leg.peers[0].interfaceName, QString("eth0"));
    QCOMPARE(leg.peers[1].ip, QString(useB ? "172.17.0.2" : "172.16.0.2"));
    QCOMPARE(leg.peers[1].interfaceName, QString("eth1"));

    ReceiverNetworkPlan decoded;
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(plan), &decoded));
    QCOMPARE(ReceiverNetworkPlanPolicy::encode(decoded), ReceiverNetworkPlanPolicy::encode(plan));
    receivers.receivers[1].directInterface = "eth0";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, a, b, useB, false, ieds, &plan).isEmpty());
    QVERIFY(plan.legs.isEmpty());
    receivers.receivers[1].directInterface = "eth1";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, a, b, useB, true, ieds, &plan).isEmpty());
    QVERIFY(plan.legs.isEmpty());
}

void Iec61850ReceiverConfigTest::timeSyncValidationAndCodec()
{
    Iec61850TimeSyncConfig disabled;
    QCOMPARE(Iec61850TimeSyncConfigPolicy::modeName(false), QString("本地时钟"));
    QVERIFY(!Iec61850TimeSyncConfigPolicy::isEnabledMode("本地时钟"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::isEnabledMode("sntp"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::validateInput(disabled, false, {}).isEmpty());

    Iec61850TimeSyncConfig config{true, "172.16.0.50", "eth2"};
    Iec61850TimeSyncConfig decoded;
    QVERIFY(Iec61850TimeSyncConfigPolicy::decode(
        Iec61850TimeSyncConfigPolicy::encode(config), &decoded));
    QCOMPARE(decoded.enabled, config.enabled);
    QCOMPARE(decoded.serverIp, config.serverIp);
    QCOMPARE(decoded.interfaceName, config.interfaceName);
    QVERIFY(!Iec61850TimeSyncConfigPolicy::decode({}, &decoded));

    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(exampleConfig(),
        {"eth0", "172.16.0.100", "255.255.255.0", {}}, false, false,
        {{"IED1", "172.16.0.101", {}, true}}, &plan).isEmpty());
    auto outside = config;
    outside.serverIp = "172.17.0.50";
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(outside, &plan).isEmpty());
    auto duplicate = config;
    duplicate.serverIp = "172.16.0.1";
    duplicate.interfaceName = "eth0";
    const int peerCount = plan.legs.first().peers.size();
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(duplicate, &plan).isEmpty());
    QCOMPARE(plan.legs.first().peers.size(), peerCount); // 远动机同时提供 SNTP 时复用已有对端。
    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(duplicate, plan).isEmpty());

    auto directReceivers = exampleConfig();
    directReceivers.directLink = true;
    ReceiverNetworkPlan directPlan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(directReceivers,
        {"eth0", "172.16.0.100", "255.255.255.0", {}}, false, false,
        {{"IED1", "172.16.0.101", {}, true}}, &directPlan).isEmpty());
    duplicate.interfaceName = "eth0";
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(duplicate, &directPlan).isEmpty());
    QCOMPARE(directPlan.legs.first().peers.size(), directReceivers.receivers.size());
    duplicate.interfaceName = "eth2";
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(duplicate, &directPlan).isEmpty());
    auto serviceConflict = config;
    serviceConflict.serverIp = "172.16.0.101";
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(serviceConflict, &plan).isEmpty());
    config.interfaceName.clear();
    QVERIFY(!Iec61850TimeSyncConfigPolicy::validateInput(config, true, "eth0").isEmpty());
}

QTEST_GUILESS_MAIN(Iec61850ReceiverConfigTest)
#include "iec61850receiverconfigtest.moc"
