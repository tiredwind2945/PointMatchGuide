#include "platform/network/common/managednetworktransaction.h"
#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/linux/linuxnetworkresourcecodec.h"
#include "platform/network/linux/linuxreceivernetworkexecutor.h"
#include "platform/timesync/continuoussntprunner.h"
#include <QtTest>
#include <QMap>
#include <stdexcept>
#include <algorithm>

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
    QMap<QString, QString> readErrors;
    ManagedNetworkFeedback feedback;
    ManagedNetworkTransaction::Backend backend()
    {
        return {
            [this](const QString &kind, const QString &key, QJsonValue *value) {
                if (readErrors.contains(kind + ':' + key)) return readErrors.value(kind + ':' + key);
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
    { return ManagedNetworkTransaction::apply(plan, state, backend(), &feedback); }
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
    void migrateLastAddressAndRoute();
    void confirmationDoesNotReplaceNetworkVerification();
    void missingResourcesAreRecreated();
    void changedAddressIsBorrowed_data();
    void changedAddressIsBorrowed();
    void currentConflictsStillReject_data();
    void currentConflictsStillReject();
    void cleanupRequiresOwnership();
    void cleanupBefore104();
    void settingsUseCurrentRecoveryBaseline();
    void borrowingPersistenceAndVerificationFailures();
    void borrowingChecksForConcurrentChanges();
    void invalidDesiredDoesNotChangeState();
    void interruptedRepairAndBorrowing();
    void removedOldCardDoesNotBlock();
    void unrelatedOldChangeIsWarning();
    void cleanupFailureKeepsNewConfiguration();
    void interruptedCleanupDoesNotBlock();
    void unmanagedAddressMoveNeedsFreshApproval();
    void primaryAddressCannotBeMovedByApproval();
    void finalReadbackStillBlocksStartup();
    void feedbackRoundTrip();
    void continuousTimeSyncProtocol();
    void optionalCleanupKeepsDependencyOrder();
};

namespace {
QVector<ManagedNetworkResource> addressPlan()
{
    // .255 在 /16 中是合法主机地址；本次回归针对归属漂移，不按末字节猜广播地址。
    return {{"address", "172.16.0.255", QJsonObject{{"dev", "eth0"},
        {"local", "172.16.0.255"}, {"prefixlen", 32}, {"noprefixroute", true}, {"label", "eth0"}}}};
}
}

void ReceiverNetworkTransactionTest::missingResourcesAreRecreated()
{
    FakeNetwork network;
    const auto plan = planFor(false, 2);
    QVERIFY(network.apply(plan).isEmpty());
    network.values.remove("address:172.16.0.100");
    network.values.remove("route:172.16.0.1");
    const auto missing = network.values;
    const int writes = network.writes;
    network.failAt = writes + 2;
    QVERIFY(network.apply(plan).contains(QStringLiteral("已回滚")));
    QCOMPARE(network.values, missing); // 修复失败应回到“缺失”，不能恢复虚构的旧快照。
    network.failAt = -1;
    QVERIFY(network.apply(plan).isEmpty());
    QCOMPARE(network.values.value("address:172.16.0.100"), plan.at(1).value);
    QCOMPARE(network.values.value("route:172.16.0.1"), plan.at(2).value);
    QVERIFY(network.apply({}).isEmpty());
    QVERIFY(network.values.isEmpty());
}

void ReceiverNetworkTransactionTest::changedAddressIsBorrowed_data()
{
    QTest::addColumn<QString>("field");
    QTest::addColumn<QJsonValue>("value");
    QTest::newRow("linux-prefix") << QString("prefixlen") << QJsonValue(16);
    QTest::newRow("linux-route-flag") << QString("noprefixroute") << QJsonValue(false);
    QTest::newRow("linux-label") << QString("label") << QJsonValue("eth0:ied");
    QTest::newRow("dhcp") << QString("dynamic") << QJsonValue(true);
}

void ReceiverNetworkTransactionTest::changedAddressIsBorrowed()
{
    QFETCH(QString, field);
    QFETCH(QJsonValue, value);
    FakeNetwork network;
    const auto plan = addressPlan();
    QVERIFY(network.apply(plan).isEmpty());
    auto actual = plan.first().value.toObject();
    actual.insert(field, value);
    network.values["address:172.16.0.255"] = actual;
    const auto external = network.values;
    const int writes = network.writes;
    QVERIFY(network.apply(plan).isEmpty());
    QCOMPARE(network.writes, writes);
    QCOMPARE(network.values, external);
    QVERIFY(network.state.value("resources").toArray().isEmpty());
    QVERIFY(network.apply(plan).isEmpty()); // 再次启动也只借用。
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, external); // 不能仅更新 applied 快照后继续保留删除权限。
}

void ReceiverNetworkTransactionTest::currentConflictsStillReject_data()
{
    QTest::addColumn<QString>("key");
    QTest::addColumn<QJsonValue>("actual");
    QTest::newRow("address-moved") << QString("address:172.16.0.255")
        << QJsonValue(QJsonObject{{"dev", "eth9"}, {"local", "172.16.0.255"}, {"prefixlen", 32}});
    QTest::newRow("address-duplicate") << QString("address:172.16.0.255")
        << QJsonValue(QJsonObject{{"duplicateAddress", "172.16.0.255"}});
    QTest::newRow("wrong-route") << QString("route:172.16.0.1")
        << QJsonValue(QJsonObject{{"dev", "eth9"}, {"gateway", "172.16.0.254"}});
}

void ReceiverNetworkTransactionTest::currentConflictsStillReject()
{
    QFETCH(QString, key);
    QFETCH(QJsonValue, actual);
    FakeNetwork network;
    auto plan = addressPlan();
    plan.append(ManagedNetworkResource{"route", "172.16.0.1", QJsonObject{{"dev", "eth0"}}});
    QVERIFY(network.apply(plan).isEmpty());
    network.values[key] = actual;
    const auto external = network.values;
    const auto state = network.state;
    const int writes = network.writes;
    const QString error = network.apply(plan);
    QVERIFY(error.contains(key));
    QVERIFY(error.contains(QStringLiteral("期望：")));
    QVERIFY(error.contains(QStringLiteral("当前：")));
    QCOMPARE(network.writes, writes);
    QCOMPARE(network.values, external);
    QCOMPARE(network.state, state);
}

void ReceiverNetworkTransactionTest::cleanupRequiresOwnership()
{
    FakeNetwork network;
    const auto plan = addressPlan();
    QVERIFY(network.apply(plan).isEmpty());
    auto actual = plan.first().value.toObject();
    actual.insert("prefixlen", 16);
    network.values["address:172.16.0.255"] = actual;
    const auto state = network.state;
    const int writes = network.writes;
    QVERIFY(network.apply({}).contains(QStringLiteral("无法安全删除或恢复")));
    auto moved = plan;
    auto destination = plan.first().value.toObject();
    destination.insert("dev", "eth1");
    moved[0].value = destination;
    QVERIFY(!network.apply(moved).isEmpty()); // 未经确认不能移动已被外部改写的地址。
    QCOMPARE(network.writes, writes);
    QCOMPARE(network.state, state);
    network.values.remove("address:172.16.0.255");
    QVERIFY(network.apply({}).isEmpty()); // 本工具新增地址已经消失，无需删除。
    QCOMPARE(network.writes, writes);
    QVERIFY(network.state.value("resources").toArray().isEmpty());
}

void ReceiverNetworkTransactionTest::cleanupBefore104()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"link:eth9", false}, {"sysctl:arp_ignore", 2}};
    const auto original = network.values;
    const QVector<ManagedNetworkResource> old{{"link", "eth0", true}, {"link", "eth9", true},
                                               {"sysctl", "arp_ignore", 0}};
    QVERIFY(network.apply(old).isEmpty());
    bool applied = false;
    auto backend = network.backend();
    backend.verify = {};
    bool cleanAtStart = false;
    const auto start104 = [&]() -> QString {
        applied = true;
        cleanAtStart = network.values == original && network.state.value("resources").toArray().isEmpty();
        return {};
    };
    QVERIFY(LinuxReceiverNetworkExecutor::apply104AfterCleanup(network.state, backend, start104).isEmpty());
    QVERIFY(applied); QVERIFY(cleanAtStart);
    QCOMPARE(network.values, original);
    QVERIFY(network.state.value("resources").toArray().isEmpty());

    QVERIFY(network.apply(old).isEmpty());
    network.values["sysctl:arp_ignore"] = 1;
    applied = false;
    QVERIFY(!LinuxReceiverNetworkExecutor::apply104AfterCleanup(network.state, backend, start104).isEmpty());
    QVERIFY(!applied);
    network.values["sysctl:arp_ignore"] = 0;
    network.failAt = network.writes + 1;
    QVERIFY(!LinuxReceiverNetworkExecutor::apply104AfterCleanup(network.state, backend, start104).isEmpty());
    QVERIFY(!applied);
    network.failAt = -1;
    const auto fail104 = [&]() -> QString { applied = true; return QStringLiteral("104 failure"); };
    QCOMPARE(LinuxReceiverNetworkExecutor::apply104AfterCleanup(network.state, backend, fail104), QString("104 failure"));
    QVERIFY(applied);
    QCOMPARE(network.values, original);
    QVERIFY(network.state.value("resources").toArray().isEmpty());
}

void ReceiverNetworkTransactionTest::settingsUseCurrentRecoveryBaseline()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"sysctl:arp_ignore", 2}};
    const QVector<ManagedNetworkResource> plan{{"link", "eth0", true},
        {"sysctl", "arp_ignore", 0}};
    QVERIFY(network.apply(plan).isEmpty());
    network.values = {{"link:eth0", false}, {"sysctl:arp_ignore", 1}};
    const auto latest = network.values;
    QVERIFY(network.apply(plan).isEmpty());
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, latest); // 不能把管理员后来的 1 恢复为过期基线 2。
}

void ReceiverNetworkTransactionTest::borrowingPersistenceAndVerificationFailures()
{
    FakeNetwork network;
    const auto plan = addressPlan();
    QVERIFY(network.apply(plan).isEmpty());
    auto current = plan.first().value.toObject();
    current.insert("prefixlen", 16);
    network.values["address:172.16.0.255"] = current;
    const auto state = network.state;
    const auto external = network.values;
    const int writes = network.writes;
    network.persistenceFails = true;
    QVERIFY(!network.apply(plan).isEmpty());
    QCOMPARE(network.state, state);
    network.persistenceFails = false;
    network.verifyFails = true;
    QVERIFY(network.apply(plan).contains("wrong return interface"));
    QCOMPARE(network.state, state);
    QCOMPARE(network.values, external);
    QCOMPARE(network.writes, writes);
    network.verifyFails = false;
    QVERIFY(network.apply(plan).isEmpty());
}

void ReceiverNetworkTransactionTest::borrowingChecksForConcurrentChanges()
{
    FakeNetwork network;
    const auto plan = addressPlan();
    network.values["address:172.16.0.255"] = plan.first().value;
    auto backend = network.backend();
    const auto read = backend.read;
    int reads = 0;
    backend.read = [&](const QString &kind, const QString &key, QJsonValue *value) {
        if (++reads == 2) network.values.remove("address:172.16.0.255");
        return read(kind, key, value);
    };
    QVERIFY(ManagedNetworkTransaction::apply(plan, network.state, backend)
        .contains(QStringLiteral("应用后回读不一致")));
    QCOMPARE(network.writes, 0);
}

void ReceiverNetworkTransactionTest::invalidDesiredDoesNotChangeState()
{
    FakeNetwork network;
    auto plan = addressPlan();
    QVERIFY(network.apply(plan).isEmpty());
    const auto state = network.state;
    const int writes = network.writes;
    plan.append(plan.first());
    QVERIFY(network.apply(plan).contains(QStringLiteral("目标资源重复或为空")));
    plan.removeLast();
    plan[0].value = QJsonValue(QJsonValue::Null);
    QVERIFY(!network.apply(plan).isEmpty());
    QCOMPARE(network.writes, writes);
    QCOMPARE(network.state, state);
}

void ReceiverNetworkTransactionTest::interruptedRepairAndBorrowing()
{
    FakeNetwork network;
    auto plan = addressPlan();
    plan.append(ManagedNetworkResource{"route", "172.16.0.1", QJsonObject{{"dev", "eth0"}}});
    QVERIFY(network.apply(plan).isEmpty());
    auto actual = plan.first().value.toObject();
    actual.insert("prefixlen", 16);
    network.values["address:172.16.0.255"] = actual;
    network.values.remove("route:172.16.0.1");
    network.crashAt = network.writes + 1;
    bool interrupted = false;
    try { network.apply(plan); } catch (const std::runtime_error &) { interrupted = true; }
    QVERIFY(interrupted);
    QCOMPARE(network.state.value("phase").toString(), QString("pending"));
    network.crashAt = -1;
    // pending 先恢复到实际缺失状态，再补齐；同卡地址在恢复后重新判定借用。
    QVERIFY(network.apply(plan).isEmpty());
    QCOMPARE(network.values.value("address:172.16.0.255"), QJsonValue(actual));
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values.size(), 1);
    QCOMPARE(network.values.value("address:172.16.0.255"), QJsonValue(actual));
}

void ReceiverNetworkTransactionTest::confirmationDoesNotReplaceNetworkVerification()
{
    ReceiverNetworkPlan plan;
    plan.legs.append({"A", "eth0", "255.255.255.0",
                      {"172.16.0.100"}, {{"172.16.0.1", "eth0"}}});
    ReceiverNetworkConfirmation confirmation;
    QVERIFY(confirmation.required(plan, 102, "project1", false));
    confirmation.applied(plan, 102, "project1");
    QVERIFY(!confirmation.required(plan, 102, "project1", false));
    QVERIFY(confirmation.required(plan, 102, "project1", true));
    QVERIFY(confirmation.required(plan, 8102, "project1", false));
    QVERIFY(confirmation.required(plan, 102, "project2", false));
    auto changed = plan;
    // 显式指定单个元素类型，避免 GCC 将花括号同时匹配为 QVector 追加重载。
    changed.legs.first().peers.append(
        ReceiverNetworkPeer{QStringLiteral("172.16.0.2"), QStringLiteral("eth0")});
    QCOMPARE(changed.legs.first().peers.size(), plan.legs.first().peers.size() + 1);
    QCOMPARE(changed.legs.first().peers.last().ip, QStringLiteral("172.16.0.2"));
    QCOMPARE(changed.legs.first().peers.last().interfaceName, QStringLiteral("eth0"));
    QVERIFY(confirmation.required(changed, 102, "project1", false));
    changed = plan;
    changed.legs.first().addresses.append("172.16.0.101");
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
    receivers.receivers.insert(1, {QStringLiteral("远动机2"), "remote", {}, {}, {}, true});
    receivers.switchInterface = "eth3";
    for (int i = 0; i < receivers.receivers.size(); ++i) {
        receivers.receivers[i].ip = QStringLiteral("172.16.0.%1").arg(i + 1);
        receivers.receivers[i].ipB = QStringLiteral("172.16.0.%1").arg(i + 11);
        receivers.receivers[i].directInterface = QStringLiteral("eth%1").arg(i);
    }
    const Iec61850NetworkSettings network{"eth0", "172.16.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{{"IED1", "172.16.0.101", "172.16.0.201", true}};
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.first().carrier, QString("eth0")); // 交换机共用左侧网卡，忽略右侧快照。
    auto differentSubnets = receivers;
    differentSubnets.receivers[1].ip = "192.168.90.22";
    ReceiverNetworkPlan switchPlan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(differentSubnets, network, false, false, ieds, &switchPlan).isEmpty());
    QCOMPARE(switchPlan.legs.first().peers.at(1).ip, QString("192.168.90.22"));
    QCOMPARE(switchPlan.legs.first().peers.at(1).interfaceName, QString("eth0"));
    ReceiverNetworkPlan switchDecoded;
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(switchPlan), &switchDecoded));
    QCOMPARE(ReceiverNetworkPlanPolicy::encode(switchDecoded), ReceiverNetworkPlanPolicy::encode(switchPlan));
    for (const auto &peer : plan.legs.first().peers) QCOMPARE(peer.interfaceName, QString("eth0"));
    receivers.directLink = true;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, true, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.first().carrier, QString("eth0"));
    QVERIFY(plan.legs.first().addresses.contains("172.16.0.201"));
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
    // 接收方方案从不配置网关：空值、同网段值、原网段残留及非法残留都不改变结果。
    for (const bool direct : {false, true}) {
        receivers.directLink = direct;
        ReceiverNetworkPlan expected;
        QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &expected).isEmpty());
        for (const QString &gateway : QStringList{QString(), "172.16.0.254", "192.168.1.1", "not-an-ip"}) {
            auto withGateway = network;
            withGateway.gateway = gateway;
            QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, withGateway, false, false, ieds, &plan).isEmpty());
            QCOMPARE(ReceiverNetworkPlanPolicy::encode(plan), ReceiverNetworkPlanPolicy::encode(expected));
        }
    }
    // 忽略无关网关不等于放宽服务 IP/掩码校验。
    auto badNetwork = network;
    badNetwork.ip = "172.16.0.999";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, badNetwork, false, false, ieds, &plan).isEmpty());
    badNetwork = network;
    badNetwork.mask = "255.0.255.0";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, badNetwork, false, false, ieds, &plan).isEmpty());
}

void ReceiverNetworkTransactionTest::carrierSelectionIsAuthoritative()
{
    auto receivers = Iec61850ReceiverConfigPolicy::defaults();
    receivers.receivers.insert(1, {QStringLiteral("远动机2"), "remote", {}, {}, {}, true});
    for (int row = 0; row < receivers.receivers.size(); ++row) {
        receivers.receivers[row].ip = QStringLiteral("172.16.0.%1").arg(row + 1);
        receivers.receivers[row].ipB = QStringLiteral("172.17.0.%1").arg(row + 1);
        receivers.receivers[row].directInterface = QStringLiteral("eth%1").arg(row);
    }
    const Iec61850NetworkSettings network{"eth1", "172.16.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{{"IED1", "172.16.0.101", {}, true}};
    ReceiverNetworkPlan plan;
    // 空/陈旧快照不构成另一来源；所有交换机回程必须跟随左侧。
    for (const auto &snapshot : QStringList{QString(), "eth9", "bad;interface"}) {
        receivers.switchInterface = snapshot;
        QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
        QCOMPARE(plan.legs.first().carrier, QString("eth1"));
        for (const auto &peer : plan.legs.first().peers)
            QCOMPARE(peer.interfaceName, plan.legs.first().carrier);
    }
    receivers.switchInterface = "eth0";
    for (const auto &invalidCard : QStringList{QString(), "bad;interface"}) {
        auto invalid = network;
        invalid.netcard = invalidCard;
        QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, invalid, false, false, ieds, &plan).isEmpty());
    }
    receivers.directLink = true;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, network, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.first().peers.at(0).interfaceName, QString("eth0"));
    QCOMPARE(plan.legs.first().peers.at(2).interfaceName, QString("eth2"));
    auto outside = network;
    outside.netcard = "eth9";
    QVERIFY(!ReceiverNetworkPlanPolicy::build(receivers, outside, false, false, ieds, &plan).isEmpty());
    receivers.directLink = false;
    QVERIFY(ReceiverNetworkPlanPolicy::build(receivers, outside, false, false, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.first().carrier, QString("eth9"));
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
    external.insert("flags", QJsonArray{"linkdown"});
    QCOMPARE(LinuxNetworkResourceCodec::routeSnapshot({external}, "172.16.0.1"), QJsonValue(normalized));
    external.insert("flags", QJsonArray{"linkdown", "onlink"});
    QVERIFY(LinuxNetworkResourceCodec::routeSnapshot({external}, "172.16.0.1") != normalized);
    external = route;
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
    network.failAt = network.writes + 3; // 迁移写后失败，旧网卡尚未关闭。
    QVERIFY(network.apply(next).contains(QStringLiteral("已回滚")));
    QCOMPARE(network.values, active);
    network.failAt = -1;
    QVERIFY(network.apply(next).isEmpty());
    QVERIFY(!network.values.value("link:eth0").toBool());
    QVERIFY(network.values.value("link:eth1").toBool());
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, original);
}

namespace {
QVector<ManagedNetworkResource> cardPlan(const QString &card)
{
    auto address = addressPlan().first();
    auto value = address.value.toObject();
    value.insert("dev", card);
    value.insert("label", card);
    address.value = value;
    return {{"link", card, true}, address, {"route", "172.16.0.1", QJsonObject{{"dev", card}}}};
}
}

void ReceiverNetworkTransactionTest::migrateLastAddressAndRoute()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"link:eth1", false}};
    const auto original = network.values;
    auto backend = network.backend();
    const auto write = backend.write;
    const auto oldPlan = cardPlan("eth0");
    const auto newPlan = cardPlan("eth1");
    const QString addressKey = "address:" + oldPlan[1].key;
    const QString routeKey = "route:" + oldPlan[2].key;
    backend.write = [&](const QString &kind, const QString &key, const QJsonValue &target) {
        const auto oldCard = network.values.value(addressKey).toObject().value("dev").toString();
        const auto error = write(kind, key, target);
        // 本例每张卡最多一个 IPv4，移走最后一个地址会连带撤销该卡的旧路由。
        if (kind == "address" && !oldCard.isEmpty() && target.toObject().value("dev") != oldCard
            && network.values.value(routeKey).toObject().value("dev") == oldCard)
            network.values.remove(routeKey);
        return error;
    };
    const auto apply = [&](const QVector<ManagedNetworkResource> &desired) {
        return ManagedNetworkTransaction::apply(desired, network.state, backend);
    };
    QVERIFY(apply(oldPlan).isEmpty());
    const auto active = network.values;
    network.verifyFails = true;
    QVERIFY(apply(newPlan).contains(QStringLiteral("已回滚")));
    QCOMPARE(network.values, active);
    network.verifyFails = false;

    // 从预检到实际迁出之间，外部策略可能改变。此时撤销已迁移的路由，保留新策略。
    const QString externalKey = "route:203.0.113.7";
    const QJsonObject externalRoute{{"dev", "eth0"}, {"protocol", "static"}};
    backend.validateAddressMoves = [&](const QJsonArray &, const QJsonArray &) {
        if (network.values.value(routeKey) != newPlan[2].value) return QString();
        network.values.insert(externalKey, externalRoute);
        return QStringLiteral("出现外部路由");
    };
    QVERIFY(apply(newPlan).contains(QStringLiteral("出现外部路由")));
    auto withExternal = active;
    withExternal.insert(externalKey, externalRoute);
    QCOMPARE(network.values, withExternal);
    network.values.remove(externalKey);
    backend.validateAddressMoves = {};

    network.crashAt = network.writes + 3;
    QVERIFY_EXCEPTION_THROWN(apply(newPlan), std::runtime_error);
    QCOMPARE(network.state.value("phase").toString(), QString("pending"));
    network.crashAt = -1;
    QVERIFY(apply(oldPlan).isEmpty());
    QCOMPARE(network.values, active);
    const auto error = apply(newPlan);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(network.values.value(addressKey), newPlan[1].value);
    QCOMPARE(network.values.value(routeKey), newPlan[2].value);
    QVERIFY(apply({}).isEmpty());
    QCOMPARE(network.values, original);
}

void ReceiverNetworkTransactionTest::removedOldCardDoesNotBlock()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"link:eth1", false}};
    QVERIFY(network.apply(cardPlan("eth0")).isEmpty());
    network.values.remove("link:eth0");
    network.values.remove("address:172.16.0.255");
    network.values.remove("route:172.16.0.1");
    network.readErrors["link:eth0"] = "old device no longer exists";
    QVERIFY(network.apply(cardPlan("eth1")).isEmpty());
    QVERIFY(!network.feedback.warnings.isEmpty());
    QCOMPARE(network.values.value("address:172.16.0.255").toObject().value("dev").toString(), QString("eth1"));
    const auto resources = network.state.value("resources").toArray();
    QVERIFY(std::any_of(resources.begin(), resources.end(), [](const QJsonValue &value) {
        return value.toObject().value("kind") == "link" && value.toObject().value("key") == "eth0";
    })); // 无法清理的记录保留，不能偷偷丢失恢复信息。
}

void ReceiverNetworkTransactionTest::unrelatedOldChangeIsWarning()
{
    FakeNetwork network;
    network.values["sysctl:arp_ignore"] = 2;
    QVERIFY(network.apply(planFor(true, 1)).isEmpty());
    network.values["sysctl:arp_ignore"] = 1;
    const int writes = network.writes;
    QVERIFY(network.apply(planFor(false, 1)).isEmpty());
    QCOMPARE(network.writes, writes);
    QVERIFY(network.feedback.warnings.join('\n').contains("sysctl:arp_ignore"));
    QCOMPARE(network.values.value("sysctl:arp_ignore").toInt(), 1);
    QVERIFY(!network.apply({}).isEmpty()); // 显式全部恢复仍不能覆盖外部修改。
}

void ReceiverNetworkTransactionTest::cleanupFailureKeepsNewConfiguration()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"link:eth1", false}};
    QVERIFY(network.apply(cardPlan("eth0")).isEmpty());
    network.failAt = network.writes + 4; // 新卡 UP、地址和路由迁移成功后，旧卡清理写后失败。
    QVERIFY(network.apply(cardPlan("eth1")).isEmpty());
    QVERIFY(!network.feedback.warnings.isEmpty());
    QCOMPARE(network.values.value("route:172.16.0.1").toObject().value("dev").toString(), QString("eth1"));
    QVERIFY(network.values.value("link:eth0").toBool());
    QCOMPARE(network.state.value("phase").toString(), QString("committed"));
    network.failAt = -1;
    QVERIFY(network.apply(cardPlan("eth1")).isEmpty());
    QVERIFY(network.feedback.warnings.isEmpty());
    QVERIFY(!network.values.value("link:eth0").toBool());
}

void ReceiverNetworkTransactionTest::interruptedCleanupDoesNotBlock()
{
    FakeNetwork network;
    network.values = {{"link:eth0", false}, {"link:eth1", false}};
    QVERIFY(network.apply(cardPlan("eth0")).isEmpty());
    network.crashAt = network.writes + 4;
    bool crashed = false;
    try { network.apply(cardPlan("eth1")); } catch (const std::runtime_error &) { crashed = true; }
    QVERIFY(crashed);
    QCOMPARE(network.state.value("purpose").toString(), QString("cleanup"));
    network.crashAt = -1;
    network.readErrors["link:eth0"] = "old device removed during cleanup";
    QVERIFY(network.apply(cardPlan("eth1")).isEmpty());
    QVERIFY(!network.feedback.warnings.isEmpty());
    QCOMPARE(network.values.value("address:172.16.0.255").toObject().value("dev").toString(), QString("eth1"));
}

void ReceiverNetworkTransactionTest::unmanagedAddressMoveNeedsFreshApproval()
{
    FakeNetwork network;
    const auto plan = addressPlan();
    auto current = plan.first().value.toObject();
    current.insert("dev", "eth1");
    current.insert("label", "eth1");
    network.values["address:172.16.0.255"] = current;
    const auto original = network.values;
    QVERIFY(!network.apply(plan).isEmpty());
    QCOMPARE(network.feedback.confirmations.size(), 1);
    QCOMPARE(network.writes, 0); // 未确认/取消时无网络写入。
    auto backend = network.backend();
    backend.approvedMoves = network.feedback.confirmations;
    current.insert("dev", "eth2");
    current.insert("label", "eth2");
    network.values["address:172.16.0.255"] = current;
    QVERIFY(!ManagedNetworkTransaction::apply(plan, network.state, backend, &network.feedback).isEmpty());
    QCOMPARE(network.writes, 0); // 确认后又变化的资源必须重新确认，不能沿用授权。
    network.values = original;
    QVERIFY(ManagedNetworkTransaction::apply(plan, network.state, backend, &network.feedback).isEmpty());
    QCOMPARE(network.values.value("address:172.16.0.255"), plan.first().value);
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, original); // 确认迁移后仍记录并恢复用户原来所在的网卡。
}

void ReceiverNetworkTransactionTest::primaryAddressCannotBeMovedByApproval()
{
    FakeNetwork network;
    const auto plan = addressPlan();
    auto primary = plan.first().value.toObject();
    primary.insert("dev", "eth1");
    primary.insert("label", "eth1");
    primary.insert("prefixlen", 24);
    network.values["address:172.16.0.255"] = primary;
    auto backend = network.backend();
    backend.approvedMoves.append(QJsonObject{{"kind", "address"}, {"key", "172.16.0.255"},
        {"before", primary}, {"after", plan.first().value}});
    QVERIFY(!ManagedNetworkTransaction::apply(plan, network.state, backend, &network.feedback).isEmpty());
    QVERIFY(network.feedback.confirmations.isEmpty());
    QCOMPARE(network.writes, 0);
}

void ReceiverNetworkTransactionTest::finalReadbackStillBlocksStartup()
{
    FakeNetwork network;
    auto backend = network.backend();
    int verifies = 0;
    backend.verify = [&] { return ++verifies == 1 ? QString() : QString("current return path is unusable"); };
    const QString error = ManagedNetworkTransaction::apply(addressPlan(), network.state, backend, &network.feedback);
    QVERIFY(error.contains("current return path is unusable"));
    QCOMPARE(verifies, 2);
}

void ReceiverNetworkTransactionTest::feedbackRoundTrip()
{
    ManagedNetworkFeedback value;
    value.warnings = QStringList{QStringLiteral("旧网口已消失")};
    value.confirmations.append(QJsonObject{{"kind", "address"}, {"key", "172.16.0.255"}});
    value.timeSync = QJsonObject{{"success", true}, {"offsetMs", 2}};
    const auto decoded = ManagedNetworkFeedback::fromJson(value.toJson());
    QCOMPARE(decoded.warnings, value.warnings);
    QCOMPARE(decoded.confirmations, value.confirmations);
    QCOMPARE(decoded.timeSync, value.timeSync);
}

void ReceiverNetworkTransactionTest::continuousTimeSyncProtocol()
{
    ManagedNetworkFeedback value;
    value.warnings = QStringList{QStringLiteral("旧资源暂缓清理")};
    value.timeSync = QJsonObject{{QStringLiteral("success"), true},
                                 {QStringLiteral("offsetMs"), 3.5},
                                 {QStringLiteral("continuous"), true}};

    QString event;
    ManagedNetworkFeedback decoded;
    const QByteArray ready = ContinuousSntpHelper::encodeEvent(
        QStringLiteral("ready"), value);
    QVERIFY(ready.endsWith('\n'));
    QVERIFY(ContinuousSntpHelper::decodeEvent(ready, &event, &decoded));
    QCOMPARE(event, QStringLiteral("ready"));
    QCOMPARE(decoded.warnings, value.warnings);
    QCOMPARE(decoded.timeSync, value.timeSync);

    const QByteArray update = ContinuousSntpHelper::encodeEvent(
        QStringLiteral("timesync"), value);
    QVERIFY(ContinuousSntpHelper::decodeEvent(update, &event, &decoded));
    QCOMPARE(event, QStringLiteral("timesync"));

    // 只接受固定事件类型和完整对象，防止任意 stdout 被当成已就绪结果。
    QVERIFY(!ContinuousSntpHelper::decodeEvent(
        QByteArrayLiteral("{\"event\":\"ready\"}"), &event, &decoded));
    QVERIFY(!ContinuousSntpHelper::decodeEvent(
        QByteArrayLiteral("{\"event\":\"ready\",\"feedback\":{}}"),
        &event, &decoded));
    QVERIFY(!ContinuousSntpHelper::decodeEvent(
        QByteArrayLiteral("{\"event\":\"unknown\",\"feedback\":{}}"),
        &event, &decoded));
    QVERIFY(!ContinuousSntpHelper::decodeEvent(
        QByteArray(1024 * 1024 + 1, 'x'), &event, &decoded));
    QVERIFY(!ContinuousSntpHelper::decodeEvent(ready, nullptr, &decoded));
}

void ReceiverNetworkTransactionTest::optionalCleanupKeepsDependencyOrder()
{
    FakeNetwork network;
    network.emulateLinkDown = true;
    network.values = {{"link:eth0", false}, {"link:eth1", false}};
    QVERIFY(network.apply(cardPlan("eth0")).isEmpty());
    auto next = cardPlan("eth1");
    next[1].key = "172.16.0.200";
    auto address = next[1].value.toObject();
    address.insert("local", next[1].key);
    next[1].value = address;
    next[2].key = "172.16.0.2";
    QVERIFY(network.apply(next).isEmpty());
    QVERIFY(network.feedback.warnings.isEmpty());
    QVERIFY(!network.values.contains("route:172.16.0.1"));
    QVERIFY(!network.values.contains("address:172.16.0.255"));
    QVERIFY(!network.values.value("link:eth0").toBool());
}

QTEST_GUILESS_MAIN(ReceiverNetworkTransactionTest)
#include "receivernetworktransactiontest.moc"
