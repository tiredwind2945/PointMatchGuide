#include "platform/network/linux/linuxdirectlinkroutetransaction.h"

#include <QCoreApplication>
#include <QDebug>
#include <QHash>
#include <QSet>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

/// 模拟内核状态，故障可以发生在修改已经生效之后，验证不确定结果也能回滚。
struct FakeNetwork
{
    QHash<QString, QByteArray> routes{{"192.168.1.10/32", "via 192.168.1.1 metric 12"},
                                     {"192.168.1.11/32", "blackhole metric 8"},
                                     {"10.0.0.0/8", "untouched"}};
    QHash<QString, int> settings{{"net.ipv4.conf.all.arp_ignore", 2},
                                 {"net.ipv4.conf.all.arp_announce", 0},
                                 {"net.ipv4.conf.all.arp_filter", 0}};
    QHash<QByteArray, QPair<QString, QByteArray>> snapshots;
    QSet<QByteArray> absentRoutes;
    int calls = 0;
    int writes = 0;
    int failPreflight = -1;
    int failWrite = -1;
    bool rollingBack = false;
    bool failRestore = false;
    bool emptySnapshot = false;
    bool badSysctl = false;
    QStringList rollbackCommands;

    DirectLinkCommandResult run(const QString &program, const QStringList &args,
                                 const QByteArray &input)
    {
        if (calls++ == failPreflight)
            return {false, {}, "snapshot unavailable"};
        if (program == "ip" && args.value(0) == "link")
            return {true, {}, {}};
        if (program == "ip" && args.value(2) == "save") {
            const QString prefix = args.last();
            if (emptySnapshot)
                return {true, {}, {}};
            const QByteArray snapshot = prefix.toUtf8() + QByteArray(1, '\0') + routes.value(prefix);
            snapshots.insert(snapshot, {prefix, routes.value(prefix)});
            if (!routes.contains(prefix))
                absentRoutes.insert(snapshot);
            return {true, snapshot, {}};
        }
        if (program == "sysctl" && args.value(0) == "-n")
            return {true, badSysctl ? QByteArray("invalid") : QByteArray::number(settings.value(args.at(1))), {}};
        if (rollingBack) {
            rollbackCommands.append(program + " " + args.join(" "));
            if (program == "ip" && args.value(2) == "flush") {
                routes.remove(args.last());
            } else if (program == "ip" && args.value(2) == "restore") {
                if (failRestore)
                    return {false, {}, "injected restore failure"};
                if (!snapshots.contains(input))
                    return {false, {}, "snapshot bytes changed"};
                const auto previous = snapshots.value(input);
                if (!absentRoutes.contains(input))
                    routes.insert(previous.first, previous.second);
            } else if (program == "sysctl") {
                const QStringList assignment = args.at(1).split('=');
                settings[assignment.at(0)] = assignment.at(1).toInt();
            } else {
                return {false, {}, "unexpected undo command"};
            }
            return {true, {}, {}};
        }
        if (program == "ip" && args.value(2) == "replace")
            routes[args.at(3)] = "dev " + args.at(5).toUtf8();
        else if (program == "sysctl" && args.value(0) == "-w") {
            const QStringList assignment = args.at(1).split('=');
            settings[assignment.at(0)] = assignment.at(1).toInt();
        } else
            return {false, {}, "unexpected apply command"};
        if (writes++ == failWrite) {
            rollingBack = true;
            return {false, {}, "injected timeout after write"};
        }
        return {true, {}, {}};
    }
};

QString apply(FakeNetwork &network, const LinuxDirectLinkRouteConfig &config)
{
    return LinuxDirectLinkRouteTransaction::apply(config,
        [&](const QString &program, const QStringList &args, const QByteArray &input) {
            return network.run(program, args, input);
        });
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const LinuxDirectLinkRouteConfig config{"192.168.1.10", "eth0", "192.168.1.11", "eth1"};
    bool ok = true;
    {
        FakeNetwork network;
        ok &= check(apply(network, config).isEmpty(), "valid route transaction must succeed");
        ok &= check(network.routes.value("192.168.1.10/32") == "dev eth0"
                        && network.routes.value("192.168.1.11/32") == "dev eth1"
                        && network.settings.value("net.ipv4.conf.all.arp_ignore") == 0
                        && network.settings.value("net.ipv4.conf.all.arp_announce") == 2
                        && network.settings.value("net.ipv4.conf.all.arp_filter") == 1
                        && network.routes.value("10.0.0.0/8") == "untouched",
                    "successful transaction applies the return-route ARP policy only");
    }
    // 两条路由、三个 ARP sysctl 的每个失败位置都必须恢复，包括之前没有精确路由的情况。
    for (bool existingRoutes : {false, true}) {
        for (int step = 0; step < 5; ++step) {
            FakeNetwork network;
            if (!existingRoutes) {
                network.routes.remove("192.168.1.10/32");
                network.routes.remove("192.168.1.11/32");
            }
            const auto originalRoutes = network.routes;
            const auto originalSettings = network.settings;
            network.failWrite = step;
            const QString error = apply(network, config);
            ok &= check(!error.isEmpty() && error.contains(QStringLiteral("已回滚")),
                        "failed apply must report successful rollback");
            ok &= check(network.routes == originalRoutes && network.settings == originalSettings,
                        "all preexisting route attributes and ARP values must be restored");
            ok &= check(network.writes == step + 1, "no later apply step after failure");
        }
    }
    for (int step = 0; step < 7; ++step) {
        FakeNetwork network;
        const auto originalRoutes = network.routes;
        network.failPreflight = step;
        ok &= check(!apply(network, config).isEmpty() && network.writes == 0
                        && network.routes == originalRoutes,
                    "preflight failure must not mutate network");
    }
    {
        FakeNetwork network;
        network.failWrite = 4;
        network.failRestore = true;
        const QString error = apply(network, config);
        ok &= check(error.contains(QStringLiteral("回滚未完全成功"))
                        && error.contains("injected restore failure")
                        && error.contains("injected timeout after write"),
                    "rollback failure must preserve original and recovery errors");
        ok &= check(network.rollbackCommands.size() == 7,
                    "one undo failure must not skip other undo steps");
    }
    for (bool badArp : {false, true}) {
        FakeNetwork network;
        network.emptySnapshot = !badArp;
        network.badSysctl = badArp;
        ok &= check(!apply(network, config).isEmpty() && network.writes == 0,
                    "unusable snapshots must prevent any writes");
    }
    {
        FakeNetwork network;
        auto invalid = config;
        invalid.monitoringBackendIp = invalid.remoteDeviceIp;
        ok &= check(!apply(network, invalid).isEmpty() && network.calls == 0,
                    "invalid config must not execute system commands");
        ok &= check(!LinuxDirectLinkRouteTransaction::apply(config, {}).isEmpty(),
                    "missing executor must return an error");
    }
    return ok ? 0 : 1;
}
