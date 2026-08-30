#include "app/linuxreceivernetworkhelper.h"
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

// 显式 opt-in 的 Linux 内核冒烟：网络和 /run 均隔离，不能触碰部署机真实网卡或恢复记录。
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
        || ::mount("tmpfs", "/run", "tmpfs", 0, "mode=755") != 0) {
        qCritical() << "无法隔离 network/mount namespace，测试未执行";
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
    ReceiverNetworkPlan plan;
    plan.directLink = true;
    plan.carrier = "eth0";
    plan.mask = "255.255.255.0";
    plan.addresses = QStringList{"172.16.0.100", "172.16.0.101"};
    plan.peers = {{"172.16.0.1", "eth0"}, {"172.16.0.2", "eth1"}, {"172.16.0.3", "eth2"}};
    QString error = LinuxReceiverNetworkHelper::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    // 实际搬迁服务地址和回程网卡，再恢复所有本工具创建的资源。
    plan.directLink = false;
    plan.carrier = "eth3";
    for (auto &peer : plan.peers) peer.interfaceName = "eth3";
    error = LinuxReceiverNetworkHelper::apply(plan, false);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    error = LinuxReceiverNetworkHelper::apply(plan, true);
    if (!error.isEmpty()) { qCritical().noquote() << error; return 1; }
    QByteArray output;
    if (!command({"-j", "-4", "route", "show", "table", "main"}, &output)
        || !QJsonDocument::fromJson(output).array().isEmpty()) return 1;
    if (!command({"-j", "-4", "address", "show"}, &output)) return 1;
    for (const auto &link : QJsonDocument::fromJson(output).array())
        if (!link.toObject().value("addr_info").toArray().isEmpty()) return 1;
    return 0;
#endif
}
