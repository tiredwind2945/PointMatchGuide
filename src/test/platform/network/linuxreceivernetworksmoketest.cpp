#include "platform/network/linux/linuxreceivernetworkexecutor.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QProcess>
#include <QDebug>
#ifdef Q_OS_LINUX
#include <sched.h>
#include <sys/mount.h>
#include <unistd.h>
#endif

// 将临时归属记录（/run）和持久恢复记录（/var/lib）保存在测试自己的挂载中。
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
#ifndef Q_OS_LINUX
    return 77;
#else
    if (qEnvironmentVariable("PMG_RUN_LINUX_NETWORK_TEST") != "1" || geteuid() != 0)
        return 77;
    if (::unshare(CLONE_NEWNET | CLONE_NEWNS) != 0
        || ::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0
        || ::mount("tmpfs", "/run", "tmpfs", 0, "mode=755") != 0
        || ::mount("tmpfs", "/var/lib", "tmpfs", 0, "mode=755") != 0
        || ::mount("sysfs", "/sys", "sysfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, nullptr) != 0) {
        qErrnoWarning("无法隔离 network/mount namespace，测试未执行");
        return 1;
    }
    const auto command = [](const QStringList &args, QByteArray *output = nullptr) {
        QProcess process;
        process.start("ip", args);
        if (!process.waitForFinished(10000)) return false;
        if (output) *output = process.readAllStandardOutput();
        if (process.exitCode() != 0) qCritical().noquote() << process.readAllStandardError();
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    };
    for (int i = 0; i < 4; ++i)
        if (!command({"link", "add", QStringLiteral("eth%1").arg(i), "type", "dummy"})) return 1;

    // 已有 /16 主地址时，添加并清理 SCD 服务地址不得改变或删除主地址。
    if (!command({"link", "set", "dev", "eth0", "up"})
        || !command({"-4", "address", "add", "172.16.0.255/16", "dev", "eth0"})) return 1;
    ReceiverNetworkPlan existingPlan;
    existingPlan.legs = {{"A", "eth0", "255.255.0.0",
        {"172.16.0.255", "172.16.1.2", "172.16.1.3"}, {{"172.16.2.1", "eth0"}}}};
    // 模拟实际站点的 58 个不同服务地址，无需依赖外部工程文件。
    for (int i = 1; i <= 60; ++i)
        if (i <= 48 || i >= 53)
            existingPlan.legs.first().addresses.append(QStringLiteral("172.16.10.%1").arg(i));
    const auto checkAddresses = [&](int expectedCount) {
        QByteArray data;
        if (!command({"-j", "-4", "address", "show", "dev", "eth0"}, &data)) return false;
        const auto links = QJsonDocument::fromJson(data).array();
        if (links.size() != 1) return false;
        const auto addresses = links.first().toObject().value("addr_info").toArray();
        if (addresses.size() != expectedCount) return false;
        for (const auto &value : addresses) {
            const auto address = value.toObject();
            if (address.value("local") == "172.16.0.255")
                return address.value("prefixlen") == 16;
        }
        return false;
    };
    QString existingError = LinuxReceiverNetworkExecutor::apply(existingPlan, false);
    if (!existingError.isEmpty() || !checkAddresses(59)) {
        qCritical().noquote() << "应用后已有主地址不一致：" << existingError; return 1;
    }
    existingError = LinuxReceiverNetworkExecutor::apply(existingPlan, true);
    if (!existingError.isEmpty() || !checkAddresses(1)) {
        qCritical().noquote() << "清理后已有主地址不一致：" << existingError; return 1;
    }
    if (!command({"-4", "address", "del", "172.16.0.255/16", "dev", "eth0"})
        || !command({"link", "set", "dev", "eth0", "down"})) return 1;
    if (app.arguments().contains(QStringLiteral("--existing-address"))) return 0;

    // 先验证 A/B 交换机方案确实以一个事务应用两条腿，并能完整恢复。
    ReceiverNetworkPlan dualPlan;
    dualPlan.legs = {
        {"A", "eth0", "255.255.255.0", {"172.16.0.100", "172.16.0.101"},
         {{"172.16.0.1", "eth0"}}},
        {"B", "eth1", "255.255.255.0", {"172.17.0.100", "172.17.0.101"},
         {{"172.17.0.1", "eth1"}}}};
    QString error = LinuxReceiverNetworkExecutor::apply(dualPlan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    error = LinuxReceiverNetworkExecutor::apply(dualPlan, true);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }

    ReceiverNetworkPlan plan;
    plan.directLink = true;
    plan.legs.append({"A", "eth0", "255.255.255.0",
        {"172.16.0.100", "172.16.0.101"},
        {{"172.16.0.1", "eth0"}, {"172.16.0.2", "eth1"}, {"172.16.0.3", "eth2"}}});
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    // 实际搬迁服务地址和回程网卡，再恢复所有本工具创建的资源。
    const auto directPlan = plan;
    plan.directLink = false;
    plan.legs.first().carrier = "eth3";
    for (auto &peer : plan.legs.first().peers) peer.interfaceName = "eth3";
    // eth0 失去最后一个 IPv4 时，内核会同时撤销单路径、使用其源地址的路由，
    // 或禁用多路径的下一跳。受管回程和外部路由都应在迁移被拒后原样保留。
    const auto protectsExternalRoute = [&](const QStringList &route, const QString &destination) {
        if (!command(QStringList{"-4", "route", "add"} + route)) return false;
        const QStringList list{"-N", "-j", "-4", "route", "show", "table", "all"};
        const QStringList addresses{"-j", "-4", "address", "show"};
        QByteArray before, after, addressesBefore, addressesAfter;
        if (!command(list, &before) || !command(addresses, &addressesBefore)) return false;
        const auto refusal = LinuxReceiverNetworkExecutor::apply(plan, false);
        if (!refusal.contains("非受管路由") || !refusal.contains(destination)
            || !command(list, &after) || before != after
            || !command(addresses, &addressesAfter) || addressesBefore != addressesAfter) {
            qCritical().noquote() << "未保留迁移前的地址和路由：" << refusal;
            return false;
        }
        return command(QStringList{"-4", "route", "del"} + route);
    };
    if (!protectsExternalRoute({"203.0.113.7/32", "dev", "eth0", "proto", "static"}, "203.0.113.7")
        || !protectsExternalRoute({"203.0.113.7/32", "dev", "eth0", "proto", "242"}, "203.0.113.7")
        || !protectsExternalRoute({"172.16.0.1/32", "table", "100", "dev", "eth0", "proto", "242"}, "172.16.0.1")
        || !protectsExternalRoute({"203.0.113.8/32", "nexthop", "dev", "eth0", "nexthop", "dev", "eth1"}, "203.0.113.8")
        || !protectsExternalRoute({"203.0.113.9/32", "dev", "eth1", "src", "172.16.0.101"}, "203.0.113.9"))
        return 1;
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    error = LinuxReceiverNetworkExecutor::apply(plan, true);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    QByteArray output;

    // 旧卡保留另一个本机地址。引用迁出地址的路由须阻止迁移，其余路由应继续可用。
    const QStringList retainedRoute{"203.0.113.10/32", "dev", "eth0", "src", "192.0.2.10", "proto", "static"};
    if (!command({"link", "set", "dev", "eth0", "up"})
        || !command({"-4", "address", "add", "192.0.2.10/32", "dev", "eth0", "noprefixroute"})
        || !command(QStringList{"-4", "route", "add"} + retainedRoute)) return 1;
    error = LinuxReceiverNetworkExecutor::apply(directPlan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    if (!protectsExternalRoute({"203.0.113.11/32", "dev", "eth1", "src", "172.16.0.101", "proto", "static"},
                               "203.0.113.11")) return 1;
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    if (!command({"-j", "-4", "address", "show", "dev", "eth3"}, &output)
        || !output.contains("172.16.0.100") || !output.contains("172.16.0.101")) return 1;
    if (!command(QStringList{"-4", "route", "del"} + retainedRoute)
        || !command({"-4", "address", "del", "192.0.2.10/32", "dev", "eth0"})) return 1;
    error = LinuxReceiverNetworkExecutor::apply(plan, true);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    if (!command({"-j", "-4", "route", "show", "table", "main"}, &output)
        || !QJsonDocument::fromJson(output).array().isEmpty()) return 1;
    if (!command({"-j", "-4", "address", "show"}, &output)) return 1;
    for (const auto &link : QJsonDocument::fromJson(output).array())
        if (!link.toObject().value("addr_info").toArray().isEmpty()) return 1;

    // 接着验证真实内核中的资源丢失修复、属性变化借用及异卡同 IP 拒绝。
    // 所有命令仍仅作用于上面隔离出的 dummy 网卡。
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    if (!command({"-4", "address", "del", "172.16.0.101/32", "dev", "eth3"})
        || !command({"-4", "route", "del", "172.16.0.3/32", "dev", "eth3", "proto", "242"})) return 1;
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    if (!command({"-4", "address", "del", "172.16.0.101/32", "dev", "eth3"})
        || !command({"-4", "address", "add", "172.16.0.101/16", "dev", "eth3", "noprefixroute"})) return 1;
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    if (!command({"-4", "address", "add", "172.16.0.101/32", "dev", "eth2", "noprefixroute"})) return 1;
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.contains(QStringLiteral("当前资源与目标配置冲突"))) return 1;
    if (!command({"-4", "address", "del", "172.16.0.101/32", "dev", "eth2"})) return 1;
    error = LinuxReceiverNetworkExecutor::apply(plan, true);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    if (!command({"-j", "-4", "address", "show"}, &output)) return 1;
    int retained = 0;
    for (const auto &link : QJsonDocument::fromJson(output).array()) {
        for (const auto &entry : link.toObject().value("addr_info").toArray()) {
            const auto address = entry.toObject();
            if (link.toObject().value("ifname") != "eth3"
                || address.value("local") != "172.16.0.101" || address.value("prefixlen") != 16) return 1;
            ++retained;
        }
    }
    if (retained != 1) return 1; // 借用地址不能随旧归属一起被删除。
    error = LinuxReceiverNetworkExecutor::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    // 模拟 USB 网卡移除：旧地址/路由随设备消失，旧接口记录不能卡住新网卡启动。
    if (!command({"link", "del", "eth3"})) return 1;
    plan.legs.first().carrier = "eth0";
    for (auto &peer : plan.legs.first().peers) peer.interfaceName = "eth0";
    ManagedNetworkFeedback feedback;
    error = LinuxReceiverNetworkExecutor::apply(plan, false, &feedback);
    if (!error.isEmpty() || feedback.warnings.isEmpty()) { qCritical().noquote() << error; return 1; }
    return 0;
#endif
}
