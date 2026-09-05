#include "platform/network/windows/windowsnetworkbroker.h"
#include "platform/network/windows/windowsreceivernetworkexecutor.h"
#include "platform/network/windows/windowsnetworkrows.h"
#include "platform/timesync/iec61850timesyncservice.h"
#include "platform/network/windows/windowsnetworkresourcepolicy.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryFile>
#include <QProcess>
#include <QtTest>
#include <stdexcept>

namespace {
const QString card1("{11111111-1111-1111-1111-111111111111}");
const QString card2("{22222222-2222-2222-2222-222222222222}");
const QString card3("{33333333-3333-3333-3333-333333333333}");
const QMap<QString, QString> cards{{"eth0", card1}, {"eth1", card2}, {"eth2", card3}};
ReceiverNetworkPlan plan(bool direct)
{
    ReceiverNetworkPlan value;
    value.directLink = direct;
    ReceiverNetworkLeg networkLeg{"A", "eth0", "255.255.255.0",
        {"172.16.0.100", "172.16.0.101"}, {}};
    for (int i = 0; i < 3; ++i)
        networkLeg.peers.append({QStringLiteral("172.16.0.%1").arg(i + 1),
            direct ? QStringLiteral("eth%1").arg(i) : "eth0"});
    value.legs.append(networkLeg);
    return value;
}
struct FakeNetwork {
    QMap<QString, QJsonValue> values;
    QJsonObject state;
    int writes = 0, failAt = -1, crashAt = -1;
    bool verifyFails = false;
    ManagedNetworkFeedback feedback;
    FakeNetwork()
    {
        for (const auto &id : cards) {
            values["link:" + id] = true;
            values["hostmode:" + id + "/send"] = false;
            values["hostmode:" + id + "/receive"] = false;
        }
    }
    QString apply(const QVector<ManagedNetworkResource> &desired)
    {
        ManagedNetworkTransaction::Backend backend;
        backend.read = [this](const QString &kind, const QString &key, QJsonValue *out) {
            *out = values.value(kind + ':' + key, QJsonValue(QJsonValue::Null));
            return QString();
        };
        backend.write = [this](const QString &kind, const QString &key, const QJsonValue &value) {
            if (value.isNull()) values.remove(kind + ':' + key);
            else values[kind + ':' + key] = value;
            ++writes;
            if (writes == crashAt) throw std::runtime_error("interrupted");
            return writes == failAt ? QString("failed after write") : QString();
        };
        backend.persist = [this](const QJsonObject &object) { state = object; return QString(); };
        backend.verify = [this] { return verifyFails ? QString("DAD or route mismatch") : QString(); };
        return ManagedNetworkTransaction::apply(desired, state, backend, &feedback);
    }
};
QVector<ManagedNetworkResource> resources(bool direct)
{
    QVector<ManagedNetworkResource> result;
    const QString error = WindowsNetworkResourcePolicy::build(plan(direct), cards, &result);
    if (!error.isEmpty()) qFatal("%s", qPrintable(error));
    return result;
}
}

class WindowsReceiverNetworkTest : public QObject {
    Q_OBJECT
private slots:
    void directAndSwitchResources();
    void invalidIdentityAndAliases();
    void receiverCountBoundaries();
    void switchRestoreAndBorrow();
    void failureAtEveryWrite();
    void interruptedAndExternalChange();
    void verifyFailure();
    void nativeReadOnlySmoke();
    void nativeRows();
    void brokerRejectsInvalidRequest();
    void brokerChildProcessSmoke();
    void repairAndBorrowNativeAddressSnapshots();
    void brokerDeliversFeedback();
    void timeSyncNoResponseDiagnosis();
    void serviceOnlyResources();
};

void WindowsReceiverNetworkTest::timeSyncNoResponseDiagnosis()
{
    QJsonObject outcome{{"success", false},
                        {"server", "172.16.0.1"},
                        {"localAddress", "172.16.0.254"},
                        {"error", QStringLiteral("SNTP 请求超时")},
                        {"trace", QJsonArray{QJsonObject{{"direction", "TX"}}}}};
    const QString diagnosis =
        Iec61850TimeSyncHelper::noResponseDiagnosis(outcome);
    QVERIFY(diagnosis.contains(QStringLiteral("客户端绑定 IP")));
    QVERIFY(diagnosis.contains(QStringLiteral("172.16.0.254")));
    QVERIFY(diagnosis.contains(QStringLiteral("无法仅凭静默丢包唯一判定")));

    outcome.insert("trace", QJsonArray{
        QJsonObject{{"direction", "TX"}},
        QJsonObject{{"direction", "RX"}}});
    QVERIFY(Iec61850TimeSyncHelper::noResponseDiagnosis(outcome).isEmpty());
    outcome.insert("success", true);
    QVERIFY(Iec61850TimeSyncHelper::noResponseDiagnosis(outcome).isEmpty());
}

void WindowsReceiverNetworkTest::serviceOnlyResources()
{
    ReceiverNetworkPlan service;
    service.serviceOnly = true;
    service.legs = {{"A", "eth0", "255.255.255.0",
                     {"172.16.0.254", "172.16.0.101"}, {}},
                    {"B", "eth1", "255.255.255.0",
                     {"172.17.0.254", "172.17.0.101"}, {}}};
    QVector<ManagedNetworkResource> result;
    QVERIFY(WindowsNetworkResourcePolicy::build(service, cards, &result).isEmpty());
    QCOMPARE(result.size(), 6); // 两个 link + 四个服务地址，不生成接收方路由。
    QCOMPARE(result.at(0).kind, QStringLiteral("link"));
    QCOMPARE(result.at(2).kind, QStringLiteral("address"));
}

void WindowsReceiverNetworkTest::repairAndBorrowNativeAddressSnapshots()
{
    FakeNetwork network;
    const auto original = network.values;
    const auto desired = resources(true);
    QVERIFY(network.apply(desired).isEmpty());
    // 使用 Windows 策略生成的真实字段形状，覆盖不再预先替换目标快照的调用链。
    auto existing = WindowsNetworkResourcePolicy::address("172.16.0.100", card1);
    existing.insert("prefixlen", 24);
    existing.insert("skipSource", false);
    existing.insert("manual", false);
    network.values["address:172.16.0.100"] = existing;
    network.values.remove("address:172.16.0.101");
    network.values.remove("route:172.16.0.2");
    const int writes = network.writes;
    QVERIFY(network.apply(desired).isEmpty());
    QCOMPARE(network.writes, writes + 2);
    QCOMPARE(network.values.value("address:172.16.0.100"), QJsonValue(existing));
    QVERIFY(network.apply({}).isEmpty());
    auto expected = original;
    expected.insert("address:172.16.0.100", existing);
    QCOMPARE(network.values, expected);
}

void WindowsReceiverNetworkTest::directAndSwitchResources()
{
    const auto direct = resources(true), shared = resources(false);
    QCOMPARE(direct.size(), 14); // 三个 link、六个收发参数、两个地址、三条路由。
    QCOMPARE(shared.size(), 6);
    QMap<QString, QJsonValue> values;
    for (const auto &resource : direct) values.insert(resource.kind + ':' + resource.key, resource.value);
    QCOMPARE(values.value("address:172.16.0.101").toObject().value("dev").toString(), card1);
    QCOMPARE(values.value("route:172.16.0.2").toObject().value("dev").toString(), card2);
    QCOMPARE(values.value("route:172.16.0.3").toObject().value("dev").toString(), card3);
    for (const auto &resource : shared) {
        QVERIFY(resource.kind != "hostmode");
        if (resource.kind == "route") QCOMPARE(resource.value.toObject().value("dev").toString(), card1);
    }

    auto dual = plan(false);
    dual.legs.append({"B", "eth1", "255.255.255.0",
        {"172.17.0.100", "172.17.0.101"},
        {{"172.17.0.1", "eth1"}, {"172.17.0.2", "eth1"},
         {"172.17.0.3", "eth1"}}});
    QVector<ManagedNetworkResource> dualResources;
    QVERIFY(WindowsNetworkResourcePolicy::build(dual, cards, &dualResources).isEmpty());
    QCOMPARE(dualResources.size(), 12); // 两个 link、四个地址、六条精确回程路由。
    QMap<QString, QJsonValue> dualValues;
    for (const auto &resource : dualResources)
        dualValues.insert(resource.kind + ':' + resource.key, resource.value);
    QCOMPARE(dualValues.value("address:172.17.0.101").toObject().value("dev").toString(), card2);
    QCOMPARE(dualValues.value("route:172.17.0.2").toObject().value("dev").toString(), card2);
}

void WindowsReceiverNetworkTest::invalidIdentityAndAliases()
{
    QVector<ManagedNetworkResource> result;
    auto mapping = cards;
    mapping["eth1"] = card1;
    QVERIFY(!WindowsNetworkResourcePolicy::build(plan(true), mapping, &result).isEmpty());
    mapping["eth1"] = "not-a-guid";
    QVERIFY(!WindowsNetworkResourcePolicy::build(plan(true), mapping, &result).isEmpty());
    mapping.remove("eth1");
    QVERIFY(!WindowsNetworkResourcePolicy::build(plan(true), mapping, &result).isEmpty());
    QVERIFY(!WindowsNetworkResourcePolicy::build(plan(false), cards, nullptr).isEmpty());
    auto config = plan(false);
    config.legs.first().carrier = QStringLiteral("以太网 2");
    for (auto &peer : config.legs.first().peers)
        peer.interfaceName = config.legs.first().carrier;
#ifdef Q_OS_WIN
    QVERIFY(WindowsNetworkResourcePolicy::build(
        config, {{config.legs.first().carrier, card1}}, &result).isEmpty());
    ReceiverNetworkPlan decoded;
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(config), &decoded));
#else
    QVERIFY(!ReceiverNetworkPlanPolicy::validate(config).isEmpty());
#endif
    for (const auto &bad : QStringList{"bad\nname", "bad;command", "../path", "bad\\path", ""}) {
        config.legs.first().carrier = bad;
        for (auto &peer : config.legs.first().peers) peer.interfaceName = bad;
        QVERIFY(!ReceiverNetworkPlanPolicy::validate(config).isEmpty());
    }
    for (const auto &ip : QStringList{"127.0.0.1", "224.0.0.1", "172.16.0.001", "172.16.1", " 172.16.0.100"}) {
        config = plan(false);
        config.legs.first().addresses[0] = ip;
        QVERIFY(!ReceiverNetworkPlanPolicy::validate(config).isEmpty());
    }
}

void WindowsReceiverNetworkTest::nativeRows()
{
#ifdef Q_OS_WIN
    NET_LUID id{};
    id.Value = 1234;
    const auto route = WindowsNetworkRows::route("172.16.0.1", id);
    QCOMPARE(route.SitePrefixLength, UCHAR(32));
    QCOMPARE(route.DestinationPrefix.PrefixLength, UCHAR(32));
    QCOMPARE(route.InterfaceLuid.Value, id.Value);
    QCOMPARE(route.Loopback, BOOLEAN(FALSE));
    QCOMPARE(route.AutoconfigureAddress, BOOLEAN(FALSE));
    QCOMPARE(route.Publish, BOOLEAN(FALSE));
    QCOMPARE(route.NextHop.Ipv4.sin_addr.s_addr, ULONG(0));
    QCOMPARE(route.Protocol, MIB_IPPROTO_NETMGMT);
    QCOMPARE(route.ValidLifetime, ULONG(INFINITE));
    const auto address = WindowsNetworkRows::address("172.16.0.101", id);
    QCOMPARE(address.OnLinkPrefixLength, UCHAR(32));
    QCOMPARE(address.SkipAsSource, BOOLEAN(TRUE));
    QCOMPARE(address.PrefixOrigin, IpPrefixOriginManual);
    QCOMPARE(address.SuffixOrigin, IpSuffixOriginManual);
    QCOMPARE(address.ValidLifetime, ULONG(INFINITE));
#else
    QSKIP("Windows SDK 行构造检查仅在 Windows 上执行");
#endif
}

void WindowsReceiverNetworkTest::switchRestoreAndBorrow()
{
    FakeNetwork network;
    // 借用已存在的同卡辅助地址，不在恢复时删除；无额外协议标记接管。
    network.values["address:172.16.0.100"] = WindowsNetworkResourcePolicy::address("172.16.0.100", card1);
    const auto original = network.values;
    QVERIFY(network.apply(resources(true)).isEmpty());
    const int count = network.writes;
    QVERIFY(network.apply(resources(true)).isEmpty());
    QCOMPARE(network.writes, count);
    QVERIFY(network.apply(resources(false)).isEmpty());
    QVERIFY(!network.values.value("hostmode:" + card2 + "/receive").toBool());
    QCOMPARE(network.values.value("route:172.16.0.3").toObject().value("dev").toString(), card1);
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, original);
    QVERIFY(network.apply(resources(true)).isEmpty());
    auto reduced = plan(true);
    reduced.legs.first().peers.removeLast();
    QVector<ManagedNetworkResource> next;
    QVERIFY(WindowsNetworkResourcePolicy::build(reduced, cards, &next).isEmpty());
    QVERIFY(network.apply(next).isEmpty());
    QVERIFY(!network.values.contains("route:172.16.0.3"));
    QVERIFY(!network.values.value("hostmode:" + card3 + "/send").toBool());
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, original);
}

void WindowsReceiverNetworkTest::receiverCountBoundaries()
{
    for (const int count : {0, 1, 32, 33}) {
        auto value = plan(true);
        value.legs.first().peers.clear();
        QMap<QString, QString> mapping;
        for (int i = 0; i < count; ++i) {
            const QString name = QStringLiteral("eth%1").arg(i);
            value.legs.first().peers.append({QStringLiteral("172.16.0.%1").arg(i + 1), name});
            mapping.insert(name, QStringLiteral("{00000000-0000-0000-0000-%1}").arg(i + 1, 12, 16, QLatin1Char('0')));
        }
        QVector<ManagedNetworkResource> output;
        const QString error = WindowsNetworkResourcePolicy::build(value, mapping, &output);
        QCOMPARE(error.isEmpty(), count == 1 || count == 32);
        if (error.isEmpty()) QCOMPARE(output.size(), count * 4 + 2);
    }
}

void WindowsReceiverNetworkTest::failureAtEveryWrite()
{
    FakeNetwork count;
    QVERIFY(count.apply(resources(true)).isEmpty());
    for (int failure = 1; failure <= count.writes; ++failure) {
        FakeNetwork network;
        const auto original = network.values;
        network.failAt = failure;
        QVERIFY2(network.apply(resources(true)).contains("已回滚"), qPrintable(QString::number(failure)));
        QCOMPARE(network.values, original);
    }
    // 目标应用失败恢复上个方案；可选清理失败则保留新方案、警告并保留旧归属。
    for (int failure = 1; failure <= 8; ++failure) {
        FakeNetwork network;
        QVERIFY(network.apply(resources(true)).isEmpty());
        const auto previous = network.values;
        network.failAt = network.writes + failure;
        const QString error = network.apply(resources(false));
        if (failure <= 2) { // 两条当前接收方路由需要改为共享网卡。
            QVERIFY(error.contains("已回滚"));
            QCOMPARE(network.values, previous);
        } else {
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QVERIFY(!network.feedback.warnings.isEmpty());
            QCOMPARE(network.values.value("route:172.16.0.2").toObject().value("dev").toString(), card1);
            QVERIFY(network.values.value("hostmode:" + card2 + "/receive").toBool());
            network.failAt = -1;
            QVERIFY(network.apply(resources(false)).isEmpty());
            QVERIFY(network.feedback.warnings.isEmpty());
            QVERIFY(!network.values.value("hostmode:" + card2 + "/receive").toBool());
        }
    }
}

void WindowsReceiverNetworkTest::interruptedAndExternalChange()
{
    FakeNetwork network;
    const auto original = network.values;
    network.crashAt = 2;
    try { network.apply(resources(true)); } catch (const std::runtime_error &) {}
    QCOMPARE(network.state.value("phase").toString(), QString("pending"));
    network.crashAt = -1;
    QVERIFY(network.apply({}).isEmpty());
    QCOMPARE(network.values, original);
    QVERIFY(network.apply(resources(true)).isEmpty());
    network.values["route:172.16.0.1"] = QJsonObject{{"dev", "externally changed"}};
    const auto external = network.values;
    QVERIFY(!network.apply({}).isEmpty());
    QCOMPARE(network.values, external);
    FakeNetwork conflict;
    conflict.values["address:172.16.0.101"] = WindowsNetworkResourcePolicy::address("172.16.0.101", card2);
    QVERIFY(!conflict.apply(resources(true)).isEmpty());
    QCOMPARE(conflict.writes, 0);
}

void WindowsReceiverNetworkTest::verifyFailure()
{
    FakeNetwork network;
    const auto original = network.values;
    network.verifyFails = true;
    QVERIFY(network.apply(resources(true)).contains("已回滚"));
    QCOMPARE(network.values, original);
}

void WindowsReceiverNetworkTest::nativeReadOnlySmoke()
{
#ifdef Q_OS_WIN
    QMap<QString, QString> interfaces;
    const QString error = WindowsReceiverNetworkExecutor::inspect(&interfaces);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    for (const auto &id : interfaces) QVERIFY(WindowsNetworkResourcePolicy::validId(id));
    QVERIFY(!WindowsReceiverNetworkExecutor::inspect(nullptr).isEmpty());
#else
    QSKIP("Windows 原生只读探测仅在 Windows 上执行");
#endif
}

void WindowsReceiverNetworkTest::brokerRejectsInvalidRequest()
{
    QCOMPARE(WindowsNetworkBroker::dispatch({"app", "unrelated"}), -1);
#ifdef Q_OS_WIN
    // 非法请求在 UAC 之前失败；不触发提权，不修改宿主机网络/注册表。
    QCOMPARE(WindowsNetworkBroker::dispatch({"app", "--elevate-receiver-network"}), 1);
    QCOMPARE(WindowsNetworkBroker::dispatch({"app", "--apply-windows-receiver-network", "bad", "1"}), 1);
    QTemporaryFile file;
    QVERIFY(file.open());
    file.write("{\"restore\": false, \"plan\": {}}");
    file.flush();
    QCOMPARE(WindowsNetworkBroker::dispatch({"app", "--elevate-receiver-network", file.fileName()}), 1);

    QTemporaryFile mismatchedTimeSync;
    QVERIFY(mismatchedTimeSync.open());
    mismatchedTimeSync.write(QJsonDocument(QJsonObject{
        {"restore", false},
        {"plan", ReceiverNetworkPlanPolicy::encode(plan(true))},
        {"timeSync", Iec61850TimeSyncConfigPolicy::encode(
             {true, "172.16.0.50", "eth2"})}}).toJson());
    mismatchedTimeSync.flush();
    // 对时装置必须先进入受控回程方案，不能利用同一次提权访问方案外地址。
    QCOMPARE(WindowsNetworkBroker::dispatch(
        {"app", "--elevate-receiver-network", mismatchedTimeSync.fileName()}), 1);
#endif
}

void WindowsReceiverNetworkTest::brokerChildProcessSmoke()
{
#ifdef Q_OS_WIN
    QTemporaryFile request;
    QVERIFY(request.open());
    request.write(QJsonDocument(QJsonObject{{"restore", false},
        {"plan", ReceiverNetworkPlanPolicy::encode(plan(true))}}).toJson());
    request.flush();
    // 运行真实助手进程和管道认证/响应流程，但不提权，子进程只使用假应用回调。
    QCOMPARE(WindowsNetworkBroker::run(request.fileName(), "--test-receiver-success", false), 0);
    QCOMPARE(WindowsNetworkBroker::run(request.fileName(), "--test-receiver-failure", false), 1);
    for (const auto &entry : QVector<QPair<QJsonObject, int>>{
        {{{"restore", true}, {"dhcpInterface", "Ethernet test"}}, 0},
        {{{"restore", true}, {"dhcpInterface", "wrong card"}}, 1},
        {{{"restore", false}, {"dhcpInterface", "Ethernet test"}}, 1},
        {{{"restore", true}, {"dhcpInterface", 42}}, 1},
        {{{"restore", true}, {"dhcpInterface", "eth\n0"}}, 1}}) {
        QTemporaryFile dhcp;
        QVERIFY(dhcp.open());
        dhcp.write(QJsonDocument(entry.first).toJson());
        dhcp.flush();
        QCOMPARE(WindowsNetworkBroker::run(dhcp.fileName(), "--test-receiver-success", false), entry.second);
    }
#else
    QSKIP("Windows 助手通信冒烟仅在 Windows 上执行");
#endif
}

void WindowsReceiverNetworkTest::brokerDeliversFeedback()
{
#ifdef Q_OS_WIN
    QTemporaryFile request;
    QVERIFY(request.open());
    request.write(QJsonDocument(QJsonObject{{"restore", false},
        {"plan", ReceiverNetworkPlanPolicy::encode(plan(true))}}).toJson());
    request.flush();
    for (const bool confirmation : {false, true}) {
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {"--test-run-broker-feedback", request.fileName(),
            confirmation ? "--test-receiver-confirmation" : "--test-receiver-warning"});
        QVERIFY(child.waitForFinished(15000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), confirmation ? 1 : 0);
        const auto feedback = ManagedNetworkFeedback::fromJson(QJsonDocument::fromJson(child.readAllStandardOutput()).object());
        QCOMPARE(feedback.confirmations.isEmpty(), !confirmation);
        QCOMPARE(feedback.warnings.isEmpty(), confirmation);
    }
#else
    QSKIP("Windows 管道反馈测试只在 Windows 上执行");
#endif
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 4 && args.at(1) == "--test-run-broker-feedback")
        return WindowsNetworkBroker::run(args.at(2), args.at(3), false);
    if (args.size() == 4 && (args.at(1) == "--test-receiver-success" || args.at(1) == "--test-receiver-failure"
        || args.at(1) == "--test-receiver-warning" || args.at(1) == "--test-receiver-confirmation")) {
        return WindowsNetworkBroker::serve(args.at(2), args.at(3),
            [args](const ReceiverNetworkPlan &value,
                   const Iec61850TimeSyncConfig &, bool restore, const QString &dhcpInterface,
                   ManagedNetworkFeedback *feedback) {
            if (args.at(1) == "--test-receiver-warning") feedback->warnings.append("old card missing");
            if (args.at(1) == "--test-receiver-confirmation") {
                feedback->confirmations.append(QJsonObject{{"kind", "address"}, {"key", "172.16.0.101"}});
                return QString("confirmation required");
            }
            if (!dhcpInterface.isEmpty()) return dhcpInterface == "Ethernet test" ? QString() : QString("wrong DHCP target");
            if (restore || value.legs.first().peers.size() != 3
                || args.at(1) == "--test-receiver-failure")
                return QStringLiteral("injected helper failure");
            return QString(); // 禁止在测试助手中调用任何网络写入函数。
            });
    }
    WindowsReceiverNetworkTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "windowsreceivernetworktest.moc"
