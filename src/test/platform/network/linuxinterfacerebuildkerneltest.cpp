#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/linux/linuxinterfacerebuild.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextStream>
#include <QtTest>
#ifdef Q_OS_LINUX
#include <unistd.h>
#endif

namespace {
using Result = LinuxInterfaceRebuild::Result;
struct NamespaceNetwork {
    LinuxInterfaceRebuild::Runner system = LinuxInterfaceRebuild::systemRunner();
    QMap<QString, QString> profile{{"ipv4.method", "auto"}, {"ipv4.addresses", ""},
        {"ipv4.gateway", ""}, {"ipv4.routes", ""}, {"ipv4.routing-rules", ""},
        {"ipv4.route-table", "0"}, {"ipv4.route-metric", "-1"}, {"ipv4.never-default", "no"},
        {"ipv6.method", "auto"}, {"ipv6.may-fail", "yes"}};
    bool failRouteCheck = false;
    bool active = true, deviceAutoconnect = true;
    QString card = "pmgtest0";
    QString oldAddress = "192.0.2.20/24";
    QString oldDestination = "198.51.100.0/24";
    QString oldGateway = "192.0.2.1";
    QString uuid = "11111111-2222-3333-4444-555555555555";
    QString activePath = "/org/freedesktop/NetworkManager/ActiveConnection/1";
    QStringList activeRules;
    ~NamespaceNetwork()
    {
        for (const auto &rule : activeRules) ip(QStringList{"-4", "rule", "del"} + rule.split(' '));
        ip({"link", "delete", card});
    }
    Result ip(const QStringList &args, const QByteArray &input = {}) { return system("ip", args, input); }
    QString setUp()
    {
        for (const QStringList &args : {QStringList{"link", "add", card, "type", "dummy"},
             QStringList{"link", "set", card, "up"},
             QStringList{"-4", "address", "add", oldAddress, "dev", card},
             QStringList{"-4", "route", "add", oldDestination, "via", oldGateway, "dev", card}}) {
            const auto result = ip(args);
            if (!result.ok) return result.error;
        }
        return {};
    }
    LinuxInterfaceRebuild::Runner runner()
    {
        return [this](const QString &program, const QStringList &args, const QByteArray &input) -> Result {
            if (program != "nmcli") {
                if (program == "ip" && args.contains("route") && args.contains("get") && failRouteCheck) {
                    failRouteCheck = false; return {false, {}, QStringLiteral("injected route failure")};
                }
                return system(program, args, input);
            }
            if (args.contains("GENERAL.CON-UUID")) return {true, active ? uuid.toUtf8() : QByteArray("--"), {}};
            if (args.contains("UUID,TYPE")) return {true, uuid.toUtf8() + ":802-3-ethernet\n", {}};
            if (args.contains("connection.interface-name,802-3-ethernet.mac-address,connection.id"))
                return {true, profile.value("connection.interface-name").toUtf8() + "\n\nSystem profile\n", {}};
            if (args.contains("GENERAL.TYPE")) return {true, "ethernet", {}};
            if (args.contains("GENERAL.STATE")) return {true, active ? "100 (connected)" : "30 (disconnected)", {}};
            if (args.contains("UUID,DEVICE")) return {true, active ? uuid.toUtf8() + ':' + card.toUtf8() + '\n' : QByteArray{}, {}};
            if (args.contains("GENERAL.CON-UUID,GENERAL.CON-PATH"))
                return {true, active ? uuid.toUtf8() + '\n' + activePath.toUtf8() + '\n' : QByteArray("\n\n"), {}};
            if (args.contains("GENERAL.AUTOCONNECT")) return {true, deviceAutoconnect ? "yes" : "no", {}};
            if (args.value(0) == "device" && args.value(1) == "set" && args.contains("autoconnect")) {
                deviceAutoconnect = args.last() == "yes";
                return {true, {}, {}};
            }
            if (args.value(0) == "-g") return {true, profile.value(args.value(1)).toUtf8(), {}};
            if (args.value(0) == "connection" && args.value(1) == "modify") {
                for (int i = 4; i + 1 < args.size(); i += 2) profile[args.at(i)] = args.at(i + 1);
                return {true, {}, {}};
            }
            const bool disconnect = args.contains("device") && args.contains("disconnect");
            if (args.contains("up") || args.contains("down") || disconnect) {
                for (const auto &rule : activeRules) {
                    const auto result = ip(QStringList{"-4", "rule", "del"} + rule.split(' '));
                    if (!result.ok) return result;
                }
                activeRules.clear();
            }
            if (args.contains("down") || disconnect) {
                active = false;
                if (disconnect) deviceAutoconnect = false;
                return {true, {}, {}};
            }
            if (args.contains("up")) {
                active = true;
                deviceAutoconnect = true;
                if (profile.value("ipv4.method") == "auto") {
                    auto result = ip({"-4", "address", "add", oldAddress, "dev", card});
                    if (!result.ok) return result;
                    return ip({"-4", "route", "add", oldDestination, "via", oldGateway, "dev", card});
                }
                for (const auto &address : profile.value("ipv4.addresses").split(',', Qt::SkipEmptyParts)) {
                    const auto result = ip({"-4", "address", "add", address, "dev", card});
                    if (!result.ok) return result;
                }
                for (const auto &route : profile.value("ipv4.routes").split(',', Qt::SkipEmptyParts)) {
                    QStringList routeArgs{"-4", "route", "add", route.section(' ', 0, 0), "dev", card, "proto", "static"};
                    const auto attribute = route.section(' ', 1, 1);
                    if (attribute.startsWith("table=")) routeArgs << "table" << attribute.mid(6);
                    const auto result = ip(routeArgs);
                    if (!result.ok) return result;
                }
                for (const auto &rule : profile.value("ipv4.routing-rules").split(',', Qt::SkipEmptyParts)) {
                    const auto result = ip(QStringList{"-4", "rule", "add"} + rule.split(' '));
                    if (!result.ok) return result;
                    activeRules.append(rule);
                }
                return {true, {}, {}};
            }
            return {false, {}, QStringLiteral("不支持的模拟 NetworkManager 命令")};
        };
    }
    NetworkInterfaceRebuild::Target target() const
    {
        return {card, {{"ip", "192.0.2.100"}, {"mask", "255.255.255.0"},
            {"addresses", QJsonArray{"192.0.2.100", "192.0.2.101"}},
            {"sources", QJsonArray{"192.0.2.100", "192.0.2.101"}},
            {"peers", QJsonArray{"192.0.2.1"}}, {"direct", false}}};
    }
};

// The test itself already runs in an isolated network namespace. These holders
// put each side of the two direct cables in its own further namespace.
struct ReceiverLink {
    QProcess holder;
    QString name, ip;
    explicit ReceiverLink(const QString &name, const QString &ip) : name(name), ip(ip) {}
    ~ReceiverLink() {
        holder.closeWriteChannel();
        if (holder.state() != QProcess::NotRunning && !holder.waitForFinished(2000)) {
            holder.kill();
            holder.waitForFinished(2000);
        }
    }
    bool setUp()
    {
        holder.start("unshare", {"--net", "sh", "-c", "printf 'ready\\n'; exec cat"});
        if (!holder.waitForReadyRead(3000) || holder.readLine().trimmed() != "ready") return false;
        const auto pid = QString::number(holder.processId());
        const auto peer = name + "rx";
        const auto run = LinuxInterfaceRebuild::systemRunner();
        return run("ip", {"link", "add", name, "type", "veth", "peer", "name", peer}, {}).ok
            && run("ip", {"link", "set", peer, "netns", pid}, {}).ok
            && run("ip", {"link", "set", name, "up"}, {}).ok
            && QProcess::execute("nsenter", {"-t", pid, "-n", "ip", "link", "set", peer, "up"}) == 0
            && QProcess::execute("nsenter", {"-t", pid, "-n", "ip", "address", "add", ip + "/24", "dev", peer}) == 0;
    }
    void startProbe(quint16 port, QProcess *process) const
    {
        process->start("nsenter", {"-t", QString::number(holder.processId()), "-n",
            QCoreApplication::applicationFilePath(), "--tcp-probe", QString::number(port)});
    }
    void startUplinkServer(QProcess *process) const
    {
        process->start("nsenter", {"-t", QString::number(holder.processId()), "-n",
            QCoreApplication::applicationFilePath(), "--uplink-server", ip});
    }
};
}
class LinuxInterfaceRebuildKernelTest : public QObject {
    Q_OBJECT
private slots:
    void directReplacementLeavesFailureStateOnlyOnSelectedCard()
    {
        ReceiverLink link("pmgtest0", "192.0.2.1");
        QVERIFY(link.setUp());
        NamespaceNetwork downlink, uplink;
        uplink.card = "pmg104";
        uplink.oldAddress = "203.0.113.20/24";
        uplink.oldGateway = "203.0.113.1";
        uplink.oldDestination = "198.18.0.0/24";
        QVERIFY(downlink.ip({"-4", "address", "add", downlink.oldAddress, "dev", downlink.card}).ok);
        QVERIFY(downlink.ip({"-4", "route", "add", downlink.oldDestination, "via", downlink.oldGateway, "dev", downlink.card}).ok);
        auto error = uplink.setUp(); QVERIFY2(error.isEmpty(), qPrintable(error));
        downlink.profile.insert("connection.interface-name", downlink.card);
        auto desired = downlink.target();
        desired.configuration.insert("direct", true);
        desired.configuration.insert("directIedOnly", true);
        desired.configuration.insert("mask", "255.255.255.255");
        downlink.failRouteCheck = true;
        error = LinuxInterfaceRebuild::replaceIpv4({desired}, downlink.runner());
        QVERIFY2(error.contains("injected route failure"), qPrintable(error));
        QVERIFY(downlink.active && !downlink.deviceAutoconnect);
        const auto changed = downlink.ip({"-j", "-4", "address", "show", "dev", downlink.card});
        QVERIFY(changed.ok && changed.output.contains("\"local\":\"192.0.2.100\""));
        QVERIFY(!changed.output.contains("\"local\":\"192.0.2.20\""));
        const auto routes = downlink.ip({"-j", "-4", "route", "show", "table", "all", "dev", downlink.card});
        QVERIFY(routes.ok && !routes.output.contains(downlink.oldDestination.toUtf8()));
        error = LinuxInterfaceRebuild::replaceIpv4({desired}, downlink.runner());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto original = uplink.ip({"-j", "-4", "address", "show", "dev", uplink.card});
        QVERIFY(original.ok && original.output.contains("\"local\":\"203.0.113.20\""));
    }
    void applyAndRollback()
    {
        NamespaceNetwork network;
        const auto setup = network.setUp(); QVERIFY2(setup.isEmpty(), qPrintable(setup));
        auto backend = LinuxInterfaceRebuild::backend(network.runner());
        QJsonObject journal;
        backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
        network.failRouteCheck = true;
        const auto failure = NetworkInterfaceRebuild::apply({network.target()}, journal, backend);
        QVERIFY2(failure.contains("已恢复原网络配置"), qPrintable(failure));
        QVERIFY(journal.isEmpty());
        QCOMPARE(network.profile.value("ipv4.method"), QString("auto"));
        const auto success = NetworkInterfaceRebuild::apply({network.target()}, journal, backend);
        QVERIFY2(success.isEmpty(), qPrintable(success));
        QVERIFY(journal.isEmpty());
    }
    void sharedCardPreservesBothLocalPrefixes()
    {
        NamespaceNetwork network;
        auto error = network.setUp();
        QVERIFY2(error.isEmpty(), qPrintable(error));

        ReceiverNetworkPlan plan;
        plan.rebuildInterfaces = true;
        plan.legs = {{"A", network.card, "255.255.255.0", {"192.0.2.100", "192.0.2.101"},
                      {{"192.0.2.1", network.card}}},
                     {"B", network.card, "255.255.255.128", {"198.51.100.100", "198.51.100.101"},
                      {{"198.51.100.1", network.card}}}};
        QVector<NetworkInterfaceRebuild::Target> targets;
        error = NetworkInterfaceRebuild::targetsForPlan(plan, &targets);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(targets.size(), 1);
        auto backend = LinuxInterfaceRebuild::backend(network.runner());
        QJsonObject journal;
        backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
        error = NetworkInterfaceRebuild::apply(targets, journal, backend);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(journal.isEmpty());

        const auto addresses = network.ip({"-j", "-4", "address", "show", "dev", network.card});
        QVERIFY2(addresses.ok, qPrintable(addresses.error));
        const auto devices = QJsonDocument::fromJson(addresses.output).array();
        QCOMPARE(devices.size(), 1);
        const auto rows = devices.first().toObject().value("addr_info").toArray();
        QMap<QString, int> prefixes;
        for (const auto &entry : rows) {
            const auto row = entry.toObject();
            prefixes.insert(row.value("local").toString(), row.value("prefixlen").toInt(-1));
        }
        const QMap<QString, int> expected{{"192.0.2.100", 24}, {"192.0.2.101", 32},
                                          {"198.51.100.100", 25}, {"198.51.100.101", 32}};
        QCOMPARE(prefixes, expected);
    }
    void independentDirectCards()
    {
        NamespaceNetwork first, second;
        first.oldDestination = "203.0.113.0/24";
        second.card = "pmgtest1"; second.oldAddress = "198.51.100.20/24";
        second.oldDestination = "203.0.114.0/24"; second.oldGateway = "198.51.100.1";
        second.uuid = "11111111-2222-3333-4444-555555555556";
        auto error = first.setUp(); QVERIFY2(error.isEmpty(), qPrintable(error));
        error = second.setUp(); QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto firstRun = first.runner(), secondRun = second.runner();
        auto runner = [&](const QString &program, const QStringList &args, const QByteArray &input) -> Result {
            if (program != "nmcli") return first.system(program, args, input);
            return args.contains(second.card) || args.contains(second.uuid)
                ? secondRun(program, args, input) : firstRun(program, args, input);
        };
        auto firstTarget = first.target(); firstTarget.configuration.insert("direct", true);
        NetworkInterfaceRebuild::Target secondTarget{second.card,
            {{"ip", "198.51.100.100"}, {"mask", "255.255.255.0"},
             {"addresses", QJsonArray{"198.51.100.100"}},
             {"sources", QJsonArray{"192.0.2.100", "192.0.2.101"}},
             {"peers", QJsonArray{"198.51.100.1"}}, {"direct", true}}};
        auto backend = LinuxInterfaceRebuild::backend(runner);
        QJsonObject journal;
        backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
        error = NetworkInterfaceRebuild::apply({firstTarget, secondTarget}, journal, backend);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(journal.isEmpty());
    }
    void bothReceiversReachOneIedWithoutLocalCardAddresses()
    {
        const QString uplinkIp = "192.0.2.27";
        ReceiverLink firstLink("pmgtest0", "192.0.2.21"), secondLink("pmgtest1", "192.0.2.22");
        ReceiverLink uplink("pmg104", secondLink.ip);
        QVERIFY(firstLink.setUp()); QVERIFY(secondLink.setUp()); QVERIFY(uplink.setUp());
        NamespaceNetwork first, second;
        second.card = secondLink.name;
        second.uuid = "11111111-2222-3333-4444-555555555556";
        second.activePath = "/org/freedesktop/NetworkManager/ActiveConnection/2";
        second.deviceAutoconnect = false;
        first.profile["ipv4.method"] = second.profile["ipv4.method"] = "disabled";
        const auto firstRun = first.runner(), secondRun = second.runner();
        bool failLookup = false;
        auto runner = [&](const QString &program, const QStringList &args, const QByteArray &input) -> Result {
            if (program == "ip" && args.contains("route") && args.contains("get") && failLookup) {
                failLookup = false;
                return {false, {}, QStringLiteral("injected route failure")};
            }
            if (program != "nmcli") return first.system(program, args, input);
            if (args.contains("UUID,DEVICE"))
                return {true, firstRun(program, args, input).output + secondRun(program, args, input).output, {}};
            return args.contains(second.card) || args.contains(second.uuid) || args.contains(second.activePath)
                ? secondRun(program, args, input) : firstRun(program, args, input);
        };
        auto config = Iec61850ReceiverConfigPolicy::defaults();
        config.directLink = true;
        config.receivers[0].directInterface = first.card; config.receivers[0].ip = firstLink.ip;
        config.receivers[1].directInterface = second.card; config.receivers[1].ip = secondLink.ip;
        ReceiverNetworkPlan plan;
        auto error = ReceiverNetworkPlanPolicy::buildDirectIedOnly(config, false,
            {{"ied", "192.0.2.100", {}, true}, {"ied2", "192.0.2.101", {}, true}}, &plan);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVector<NetworkInterfaceRebuild::Target> targets;
        error = NetworkInterfaceRebuild::targetsForPlan(plan, &targets);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(targets.first().configuration.value("iedNamesByAddress").toObject().value("192.0.2.100").toString(),
                 QString("ied"));
        QVERIFY(!targets.last().configuration.contains("iedNamesByAddress"));
        // Reproduce the old route covering 104 despite its locally bound source.
        QVERIFY(first.ip({"-4", "address", "add", uplinkIp + "/24", "dev", uplink.name}).ok);
        QVERIFY(first.ip({"-4", "route", "add", uplink.ip + "/32", "dev", uplink.name, "metric", "112"}).ok);
        QVERIFY(first.ip({"-4", "route", "add", secondLink.ip + "/32", "dev", second.card, "proto", "static"}).ok);
        const auto outboundDevice = [&](const QString &source, const QString &destination) {
            const auto result = first.ip({"-j", "-4", "route", "get", destination, "from", source});
            return QJsonDocument::fromJson(result.output).array().at(0).toObject().value("dev").toString();
        };
        QCOMPARE(outboundDevice(uplinkIp, uplink.ip), second.card);
        error = LinuxInterfaceRebuild::assignDirectRoutingTable(&targets, runner);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        auto backend = LinuxInterfaceRebuild::backend(runner);
        QJsonObject journal;
        int persistCalls = 0;
        backend.persist = [&](const QJsonObject &state) { ++persistCalls; journal = state; return QString(); };
        error = NetworkInterfaceRebuild::apply(targets, journal, backend);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(journal.isEmpty());
        QVERIFY(first.deviceAutoconnect && !second.deviceAutoconnect);
        QCOMPARE(outboundDevice(uplinkIp, uplink.ip), uplink.name);
        QCOMPARE(outboundDevice("192.0.2.100", secondLink.ip), second.card);
        QCOMPARE(outboundDevice("192.0.2.101", secondLink.ip), second.card);
        QCOMPARE(outboundDevice("192.0.2.100", firstLink.ip), first.card);
        QProcess uplinkServer;
        uplink.startUplinkServer(&uplinkServer);
        QVERIFY(uplinkServer.waitForReadyRead(3000));
        const auto port = uplinkServer.readLine().trimmed().toUShort();
        QVERIFY(port > 0);
        QTcpSocket client104;
        QVERIFY(client104.bind(QHostAddress(uplinkIp)));
        client104.connectToHost(QHostAddress(uplink.ip), port);
        QVERIFY2(client104.waitForConnected(3000), qPrintable(client104.errorString()));
        QVERIFY(client104.bytesAvailable() || client104.waitForReadyRead(3000));
        QCOMPARE(client104.readAll(), QByteArray("104"));
        QVERIFY(uplinkServer.waitForFinished(3000));
        QCOMPARE(uplinkServer.exitCode(), 0);
        const auto carrier = first.ip({"-j", "-4", "address", "show", "dev", first.card});
        const auto other = second.ip({"-j", "-4", "address", "show", "dev", second.card});
        QVERIFY(carrier.ok && carrier.output.contains("\"local\":\"192.0.2.100\""));
        QVERIFY(other.ok && !other.output.contains("\"family\":\"inet\""));
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress("192.0.2.100")));
        for (const auto *link : {&secondLink, &firstLink}) {
            QProcess receiver;
            link->startProbe(server.serverPort(), &receiver);
            QVERIFY(receiver.waitForStarted());
            QVERIFY(server.waitForNewConnection(3000));
            auto *peer = server.nextPendingConnection();
            QVERIFY(peer);
            QCOMPARE(peer->peerAddress(), QHostAddress(link->ip));
            QCOMPARE(peer->write("IED", 3), 3);
            QVERIFY(peer->waitForBytesWritten(2000) || peer->bytesToWrite() == 0);
            QVERIFY(receiver.waitForFinished(4000));
            QCOMPARE(receiver.exitCode(), 0);
        }
        const auto oldRules = first.ip({"-N", "-j", "-4", "rule", "show"});
        QVERIFY(oldRules.ok);
        error = LinuxInterfaceRebuild::assignDirectRoutingTable(&targets, runner);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        failLookup = true;
        error = NetworkInterfaceRebuild::apply(targets, journal, backend);
        QVERIFY2(error.contains("已恢复原网络配置"), qPrintable(error));
        QVERIFY(journal.isEmpty());
        QVERIFY(first.deviceAutoconnect && !second.deviceAutoconnect);
        QCOMPARE(first.ip({"-N", "-j", "-4", "rule", "show"}).output, oldRules.output);
        QCOMPARE(outboundDevice(uplinkIp, uplink.ip), uplink.name);
        QCOMPARE(outboundDevice("192.0.2.100", secondLink.ip), second.card);
        QCOMPARE(QProcess::execute("nsenter", {"-t", QString::number(secondLink.holder.processId()), "-n",
            "ip", "link", "set", secondLink.name + "rx", "down"}), 0);
        QTRY_VERIFY(second.ip({"-j", "link", "show", "dev", second.card}).output.contains("NO-CARRIER"));
        const int before = persistCalls;
        error = NetworkInterfaceRebuild::apply(targets, journal, backend);
        QVERIFY2(error.startsWith("网卡 pmgtest1：未检测到物理链路"), qPrintable(error));
        QCOMPARE(persistCalls, before);
    }
    void migratesAddressBetweenSelectedCardsAndRollsBack()
    {
        NamespaceNetwork first, second;
        first.oldDestination = "203.0.113.0/24";
        second.card = "pmgtest1"; second.oldAddress = "192.0.2.101/24";
        second.oldDestination = "203.0.114.0/24";
        second.uuid = "11111111-2222-3333-4444-555555555556";
        auto error = first.setUp(); QVERIFY2(error.isEmpty(), qPrintable(error));
        error = second.setUp(); QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto firstRun = first.runner(), secondRun = second.runner();
        bool failVerify = true;
        auto runner = [&](const QString &program, const QStringList &args, const QByteArray &input) -> Result {
            if (program == "ip" && args.contains("route") && args.contains("get") && failVerify) {
                failVerify = false; return {false, {}, QStringLiteral("injected route failure")};
            }
            if (program != "nmcli") return first.system(program, args, input);
            return args.contains(second.card) || args.contains(second.uuid)
                ? secondRun(program, args, input) : firstRun(program, args, input);
        };
        auto firstTarget = first.target(); firstTarget.configuration.insert("direct", true);
        NetworkInterfaceRebuild::Target secondTarget{second.card,
            {{"ip", "198.51.100.100"}, {"mask", "255.255.255.0"},
             {"addresses", QJsonArray{"198.51.100.100"}},
             {"sources", QJsonArray{"192.0.2.100", "192.0.2.101"}},
             {"peers", QJsonArray{"198.51.100.1"}}, {"direct", true}}};
        auto backend = LinuxInterfaceRebuild::backend(runner);
        const QVector<NetworkInterfaceRebuild::Target> targets{firstTarget, secondTarget};
        QVERIFY2(LinuxInterfaceRebuild::validateAddressOwnership(targets, runner).isEmpty(), "selected-card address must be movable");
        QJsonObject journal;
        backend.persist = [&journal](const QJsonObject &state) { journal = state; return QString(); };
        error = NetworkInterfaceRebuild::apply(targets, journal, backend);
        QVERIFY2(error.contains("已恢复原网络配置"), qPrintable(error));
        QVERIFY(journal.isEmpty());
        const auto old = second.ip({"-j", "-4", "address", "show", "dev", second.card});
        QVERIFY(old.ok); QVERIFY(old.output.contains("192.0.2.101"));
        error = NetworkInterfaceRebuild::apply(targets, journal, backend);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto moved = first.ip({"-j", "-4", "address", "show", "dev", first.card});
        QVERIFY(moved.ok); QVERIFY(moved.output.contains("192.0.2.101"));
        const auto cleared = second.ip({"-j", "-4", "address", "show", "dev", second.card});
        QVERIFY(cleared.ok); QVERIFY(!cleared.output.contains("192.0.2.101"));
    }
};
int main(int argc, char **argv)
{
#ifdef Q_OS_LINUX
    // 调用方从父进程捕获命名空间标识；unshare 后必须与父标识不同。
    if (qEnvironmentVariable("PMG_ISOLATED_NETWORK_TEST") != "1") return 77;
    char own[128]{};
    const auto ownLength = ::readlink("/proc/self/ns/net", own, sizeof(own));
    const auto parent = qgetenv("PMG_PARENT_NETNS");
    if (ownLength <= 0 || !parent.startsWith("net:[") || !parent.endsWith(']')
        || QByteArray(own, int(ownLength)) == parent) return 77;
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 3 && args[1] == "--uplink-server") {
        QTcpServer server;
        if (!server.listen(QHostAddress(args[2]))) return 1;
        QTextStream(stdout) << server.serverPort() << Qt::endl;
        if (!server.waitForNewConnection(4000)) return 1;
        auto *peer = server.nextPendingConnection();
        if (!peer || peer->write("104", 3) != 3) return 1;
        return peer->waitForBytesWritten(2000) || peer->bytesToWrite() == 0 ? 0 : 1;
    }
    if (args.size() == 3 && args[1] == "--tcp-probe") {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress("192.0.2.100"), args[2].toUShort());
        if (!socket.waitForConnected(2000) || (!socket.bytesAvailable() && !socket.waitForReadyRead(2000))) return 1;
        return socket.readAll() == "IED" ? 0 : 1;
    }
    LinuxInterfaceRebuildKernelTest test;
    return QTest::qExec(&test, argc, argv);
#else
    Q_UNUSED(argc); Q_UNUSED(argv); return 77;
#endif
}
#include "linuxinterfacerebuildkerneltest.moc"
