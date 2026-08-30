#include "core/managednetworktransaction.h"
#include "core/receivernetworkplan.h"
#include "core/linuxnetworkresourcecodec.h"
#include <QtTest>
#include <QMap>
#include <stdexcept>

namespace {
// 注入资源后端，测试绝不修改宿主机网络。失败可发生在写入之后。
struct FakeNetwork {
    QMap<QString, QJsonValue> values;
    QJsonObject state;
    int writes = 0;
    int failAt = -1;
    int crashAt = -1;
    bool persistenceFails = false;
    bool verifyFails = false;
    bool emulateLinkDown = false;
    ManagedNetworkTransaction::Backend backend()
    {
        return {
            [this](const QString &kind, const QString &key, QJsonValue *value) {
                *value = values.value(kind + ':' + key, QJsonValue(QJsonValue::Null));
                if (emulateLinkDown && kind == "route" && value->isObject()) {
                    auto route = value->toObject();
                    const QString link = "link:" + route.value("dev").toString();
                    if (values.contains(link) && !values.value(link).toBool()) {
                        route.insert("flags", QJsonArray{"linkdown"});
                        *value = route;
                    }
                }
                return QString();
            },
            [this](const QString &kind, const QString &key, const QJsonValue &value) {
                ++writes;
                if (value.isNull()) values.remove(kind + ':' + key);
                else values[kind + ':' + key] = value;
                if (writes == crashAt) throw std::runtime_error("simulated process crash");
                return writes == failAt ? QStringLiteral("injected write failure") : QString();
            },
            [this](const QJsonObject &saved) {
                if (persistenceFails) return QStringLiteral("disk full");
                state = saved;
                return QString();
            },
            [this]() { return verifyFails ? QStringLiteral("wrong return interface") : QString(); }
        };
    }
    QString apply(const QVector<ManagedNetworkResource> &plan)
    { return ManagedNetworkTransaction::apply(plan, state, backend()); }
};

QVector<ManagedNetworkResource> planFor(bool direct, int count)
{
    QVector<ManagedNetworkResource> plan{{"link", "eth0", true},
        {"address", "172.16.0.100", QJsonObject{{"dev", "eth0"}, {"prefix", 32}}}};
    for (int i = 0; i < count; ++i)
        plan.append({"route", QStringLiteral("172.16.0.%1").arg(i + 1),
            QJsonObject{{"dev", direct ? QStringLiteral("eth%1").arg(i) : QStringLiteral("eth0")}}});
    if (direct)
        plan.append({"sysctl", "arp_ignore", 0});
    return plan;
}
}

class ReceiverNetworkTransactionTest : public QObject {
    Q_OBJECT
private slots:
    void modeAndReceiverChanges();
    void failures_data();
    void failures();
    void interruptedOperation();
    void outsideChangesAndBorrowing();
    void failedPersistenceAndVerification();
    void addressMoveAndRollbackConflict();
    void planValidationAndCodec();
    void carrierSelectionIsAuthoritative();
    void numericRouteSnapshot();
    void migrateBeforeOldLinkDown();
    void confirmationDoesNotReplaceNetworkVerification();
};

void ReceiverNetworkTransactionTest::confirmationDoesNotReplaceNetworkVerification()
{
    ReceiverNetworkPlan plan;
    plan.carrier = "eth0";
    plan.mask = "255.255.255.0";
    plan.addresses = QStringList{"172.16.0.100"};
    plan.peers = {{"172.16.0.1", "eth0"}};
    ReceiverNetworkConfirmation confirmation;
    QVERIFY(confirmation.required(plan, 102, "project1", false));
    confirmation.applied(plan, 102, "project1");
    QVERIFY(!confirmation.required(plan, 102, "project1", false));
    QVERIFY(confirmation.required(plan, 102, "project1", true));
    QVERIFY(confirmation.required(plan, 8102, "project1", false));
    QVERIFY(confirmation.required(plan, 102, "project2", false));
    auto changed = plan;
    // 显式指定单个元素类型，避免 GCC 将花括号同时匹配为 QVector 追加重载。
    changed.peers.append(ReceiverNetworkPeer{QStringLiteral("172.16.0.2"), QStringLiteral("eth0")});
    QCOMPARE(changed.peers.size(), plan.peers.size() + 1);
    QCOMPARE(changed.peers.last().ip, QStringLiteral("172.16.0.2"));
    QCOMPARE(changed.peers.last().interfaceName, QStringLiteral("eth0"));
    QVERIFY(confirmation.required(changed, 102, "project1", false));
    changed = plan;
    changed.addresses.append("172.16.0.101");
    QVERIFY(confirmation.required(changed, 102, "project1", false));
    confirmation.clear(); // 应用失败、取消或恢复后均不能复用确认。
    QVERIFY(confirmation.required(plan, 102, "project1", false));

    FakeNetwork network;
    const auto resources = planFor(false, 2);
    QVERIFY(network.apply(resources).isEmpty());
    const int writes = network.writes;
    network.verifyFails = true;
    // 即使目标没变化且不需写入，启动仍执行真实后端校验，不信任确认快照。
    QVERIFY(!network.apply(resources).isEmpty());
    QCOMPARE(network.writes, writes);
}

void ReceiverNetworkTransactionTest::modeAndReceiverChanges()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"sysctl:arp_ignore", 2}, {"route:unrelated", "keep"}};
    const auto original = network.values;
    QVERIFY(network.apply(planFor(true, 2)).isEmpty());
    QVERIFY(network.apply(planFor(true, 3)).isEmpty());
    QCOMPARE(network.values.value("route:172.16.0.3").toObject().value("dev").toString(), QString("eth2"));
    const int writes = network.writes;
    QVERIFY(network.apply(planFor(true, 3)).isEmpty());
    QCOMPARE(network.writes, writes); // 重复应用幂等。
    QVERIFY(network.apply(planFor(false, 3)).isEmpty());
    QCOMPARE(network.values.value("sysctl:arp_ignore").toInt(), 2);
    QCOMPARE(network.values.value("route:172.16.0.2").toObject().value("dev").toString(), QString("eth0"));
    QVERIFY(network.apply(planFor(false, 1)).isEmpty());
    QVERIFY(!network.values.contains("route:172.16.0.3"));
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, original);
}

void ReceiverNetworkTransactionTest::failures_data()
{
    QTest::addColumn<int>("step");
    for (int i = 1; i <= 6; ++i)
        QTest::newRow(qPrintable(QString::number(i))) << i;
}

void ReceiverNetworkTransactionTest::failures()
{
    QFETCH(int, step);
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"sysctl:arp_ignore", 2}};
    const auto original = network.values;
    network.failAt = step;
    QVERIFY(network.apply(planFor(true, 3)).contains(QStringLiteral("已回滚")));
    QCOMPARE(network.values, original);
    QCOMPARE(network.state.value("phase").toString(), QString("committed"));
}

void ReceiverNetworkTransactionTest::interruptedOperation()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"sysctl:arp_ignore", 2}};
    QVERIFY(network.apply(planFor(false, 1)).isEmpty());
    const auto before = network.values;
    network.crashAt = network.writes + 2;
    bool crashed = false;
    try { network.apply(planFor(true, 3)); }
    catch (const std::runtime_error &) { crashed = true; }
    QVERIFY(crashed);
    QCOMPARE(network.state.value("phase").toString(), QString("pending"));
    network.crashAt = -1;
    QVERIFY(network.apply(planFor(false, 1)).isEmpty());
    QCOMPARE(network.values, before);
}

void ReceiverNetworkTransactionTest::outsideChangesAndBorrowing()
{
    FakeNetwork network;
    auto plan = planFor(false, 2);
    network.values["address:172.16.0.100"] = plan.at(1).value;
    const auto borrowed = network.values;
    QVERIFY(network.apply(plan).isEmpty());
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, borrowed); // 原本就有的地址不能删除。
    network.values["route:172.16.0.1"] = "external route";
    const int writes = network.writes;
    QVERIFY(!network.apply(plan).isEmpty());
    QCOMPARE(network.writes, writes);
    network.values.remove("route:172.16.0.1");
    QVERIFY(network.apply(plan).isEmpty());
    network.values["route:172.16.0.2"] = "changed by admin";
    const auto external = network.values;
    QVERIFY(!network.apply({}).isEmpty());
    QCOMPARE(network.values, external);
}

void ReceiverNetworkTransactionTest::failedPersistenceAndVerification()
{
    FakeNetwork network;
    network.persistenceFails = true;
    QVERIFY(!network.apply(planFor(false, 1)).isEmpty());
    QCOMPARE(network.writes, 0);
    network.persistenceFails = false;
    network.verifyFails = true;
    QVERIFY(network.apply(planFor(false, 1)).contains(QStringLiteral("已回滚")));
    QVERIFY(network.values.isEmpty());
}

void ReceiverNetworkTransactionTest::addressMoveAndRollbackConflict()
{
    FakeNetwork network;
    auto direct = planFor(false, 1);
    QVERIFY(network.apply(direct).isEmpty());
    auto moved = direct;
    moved[1].value = QJsonObject{{"dev", "eth3"}, {"prefix", 32}};
    QVERIFY(network.apply(moved).isEmpty());
    QCOMPARE(network.values.value("address:172.16.0.100"), moved[1].value);
    QVERIFY(network.apply(direct).isEmpty());
    network.crashAt = network.writes + 1;
    try { network.apply(moved); } catch (const std::runtime_error &) {}
    QCOMPARE(network.state.value("phase").toString(), QString("pending"));
    network.values["address:172.16.0.100"] = QJsonObject{{"dev", "admin"}};
    const auto external = network.values;
    network.crashAt = -1;
    QVERIFY(!network.apply(direct).isEmpty());
    QCOMPARE(network.values, external); // 中断后外部改过的资源仍不能覆盖。
    QCOMPARE(network.state.value("phase").toString(), QString("pending"));
}

void ReceiverNetworkTransactionTest::planValidationAndCodec()
{
    auto receivers = Iec61850ReceiverConfigPolicy::defaults();
    receivers.switchInterface = "eth3";
    for (int i = 0; i < receivers.receivers.size(); ++i) {
        receivers.receivers[i].ip = QStringLiteral("172.16.0.%1").arg(i + 1);
        receivers.receivers[i].directInterface = QStringLiteral("eth%1").arg(i);
    }
    const Iec61850NetworkSettings network{"eth0", "172.16.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{{"IED1", "172.16.0.101", "172.16.0.201", true}};
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.carrier, QString("eth0")); // 交换机共用左侧网卡，忽略右侧快照。
    for (const auto &peer : plan.peers) QCOMPARE(peer.interfaceName, QString("eth0"));
    receivers.directLink = true;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, true, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.carrier, QString("eth0"));
    QVERIFY(plan.addresses.contains("172.16.0.201"));
    ReceiverNetworkPlan decoded;
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(plan), &decoded));
    QCOMPARE(ReceiverNetworkPlanPolicy::encode(decoded), ReceiverNetworkPlanPolicy::encode(plan));
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, network, false, true, ieds, &plan).isEmpty());
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, network, false, false, {}, &plan).isEmpty());
    receivers.receivers[2].ip = "172.17.0.3";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    receivers.receivers[2].ip = "172.16.0.101";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    receivers.receivers[2].ip = "172.16.0.3";
    receivers.receivers[2].directInterface = "eth1";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    receivers.receivers[2].directInterface = "eth2;bad";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    receivers.receivers[2].directInterface = "eth2";
    auto badNetwork = network;
    badNetwork.gateway = "not-an-ip";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, badNetwork, false, false, ieds, &plan).isEmpty());
}

void ReceiverNetworkTransactionTest::carrierSelectionIsAuthoritative()
{
    auto receivers = Iec61850ReceiverConfigPolicy::defaults();
    for (int row = 0; row < receivers.receivers.size(); ++row) {
        receivers.receivers[row].ip = QStringLiteral("172.16.0.%1").arg(row + 1);
        receivers.receivers[row].directInterface = QStringLiteral("eth%1").arg(row);
    }
    const Iec61850NetworkSettings network{"eth1", "172.16.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{{"IED1", "172.16.0.101", {}, true}};
    ReceiverNetworkPlan plan;
    // 空/陈旧快照不构成另一来源；所有交换机回程必须跟随左侧。
    for (const auto &snapshot : QStringList{QString(), "eth9", "bad;interface"}) {
        receivers.switchInterface = snapshot;
        QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
        QCOMPARE(plan.carrier, QString("eth1"));
        for (const auto &peer : plan.peers) QCOMPARE(peer.interfaceName, plan.carrier);
    }
    receivers.switchInterface = "eth0";
    for (const auto &invalidCard : QStringList{QString(), "bad;interface"}) {
        auto invalid = network;
        invalid.netcard = invalidCard;
        QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, invalid, false, false, ieds, &plan).isEmpty());
    }
    receivers.directLink = true;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.peers.at(0).interfaceName, QString("eth0"));
    QCOMPARE(plan.peers.at(2).interfaceName, QString("eth2"));
    auto outside = network;
    outside.netcard = "eth9";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, outside, false, false, ieds, &plan).isEmpty());
    receivers.directLink = false;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, outside, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.carrier, QString("eth9"));
}

void ReceiverNetworkTransactionTest::numericRouteSnapshot()
{
    const QJsonObject route{{"dst", "172.16.0.1"}, {"protocol", "242"}, {"scope", 253},
        {"table", 254}, {"dev", "eth0"}, {"flags", QJsonArray()}};
    const auto normalized = LinuxNetworkResourceCodec::routeSnapshot({route}, "172.16.0.1").toObject();
    QCOMPARE(normalized.value("protocol").toInt(), LinuxNetworkResourceCodec::routeProtocol);
    QCOMPARE(normalized.value("scope").toString(), QString("link"));
    QCOMPARE(normalized.value("dst").toString(), QString("172.16.0.1/32"));
    QVERIFY(!normalized.contains("table"));
    auto external = route;
    external.insert("gateway", "172.16.0.254");
    QVERIFY(LinuxNetworkResourceCodec::routeSnapshot({external}, "172.16.0.1") != normalized);
    QVERIFY(LinuxNetworkResourceCodec::routeSnapshot({}, "172.16.0.1").isNull());
    QVERIFY(LinuxNetworkResourceCodec::routeSnapshot({route, external}, "172.16.0.1") != normalized);
}

void ReceiverNetworkTransactionTest::migrateBeforeOldLinkDown()
{
    FakeNetwork network;
    network.emulateLinkDown = true;
    network.values = {{"link:eth0", false}, {"link:eth1", false}};
    const auto original = network.values;
    const QVector<ManagedNetworkResource> oldPlan{{"link", "eth0", true},
        {"address", "172.16.0.100", QJsonObject{{"dev", "eth0"}}},
        {"route", "172.16.0.1", QJsonObject{{"dev", "eth0"}}}};
    auto next = oldPlan;
    next[0].key = "eth1";
    next[1].value = QJsonObject{{"dev", "eth1"}};
    next[2].value = QJsonObject{{"dev", "eth1"}};
    QVERIFY(network.apply(oldPlan).isEmpty());
    const auto active = network.values;
    network.failAt = network.writes + 3; // 路由写后失败，旧网卡尚未关闭。
    QVERIFY(network.apply(next).contains(QStringLiteral("已回滚")));
    QCOMPARE(network.values, active);
    network.failAt = -1;
    QVERIFY(network.apply(next).isEmpty());
    QVERIFY(!network.values.value("link:eth0").toBool());
    QVERIFY(network.values.value("link:eth1").toBool());
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, original);
}

QTEST_GUILESS_MAIN(ReceiverNetworkTransactionTest)
#include "receivernetworktransactiontest.moc"
