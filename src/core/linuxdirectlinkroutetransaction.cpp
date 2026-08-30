#include "linuxdirectlinkroutetransaction.h"

#include <QVector>

namespace {

struct Command
{
    QString program;
    QStringList arguments;
    QByteArray input;
};

struct Change
{
    Command apply;
    QVector<Command> undo;
};

QString failure(const Command &command, const DirectLinkCommandResult &result)
{
    return command.program + QLatin1Char(' ') + command.arguments.join(QLatin1Char(' '))
        + QStringLiteral("：") + (result.error.isEmpty() ? QStringLiteral("执行失败") : result.error);
}

} // namespace

QString LinuxDirectLinkRouteTransaction::apply(
    const LinuxDirectLinkRouteConfig &config, const Executor &execute)
{
    const QString error = LinuxDirectLinkRoutePolicy::validate(config);
    if (!error.isEmpty())
        return error;
    if (!execute)
        return QStringLiteral("路由命令执行器不可用");
    const auto run = [&execute](const Command &command) {
        return execute(command.program, command.arguments, command.input);
    };
    const QStringList interfaces{config.remoteDeviceInterface.trimmed(),
                                 config.monitoringBackendInterface.trimmed()};
    const QStringList ips{config.remoteDeviceIp.trimmed(), config.monitoringBackendIp.trimmed()};
    QVector<Change> changes;
    // 全部预检和快照完成后才允许写入。仅处理 main 表内两个精确 /32 前缀。
    for (int i = 0; i < ips.size(); ++i) {
        const Command link{"ip", {"link", "show", "dev", interfaces.at(i)}, {}};
        const auto linkResult = run(link);
        if (!linkResult.success)
            return QStringLiteral("预检失败，未修改网络：") + failure(link, linkResult);
        const QString prefix = ips.at(i) + QStringLiteral("/32");
        const Command snapshot{"ip", {"-4", "route", "save", "table", "main", "exact", prefix}, {}};
        const auto original = run(snapshot);
        // 即使没有匹配路由，ip route save 也输出二进制头；空输出不能用于回滚。
        if (!original.success || original.output.isEmpty())
            return QStringLiteral("路由备份失败，未修改网络：") + failure(snapshot, original);
        Change change;
        change.apply = {"ip", {"-4", "route", "replace", prefix, "dev", interfaces.at(i),
                                "table", "main"}, {}};
        // restore 不覆盖现存路由，因此先清理该精确前缀，再恢复完整二进制快照。
        change.undo = {{"ip", {"-4", "route", "flush", "table", "main", "exact", prefix}, {}},
                       {"ip", {"-4", "route", "restore"}, original.output}};
        changes.append(change);
    }
    const QStringList keys{"net.ipv4.conf.all.arp_ignore", "net.ipv4.conf.all.arp_announce"};
    const QStringList values{"1", "2"};
    for (int i = 0; i < keys.size(); ++i) {
        const Command snapshot{"sysctl", {"-n", keys.at(i)}, {}};
        const auto original = run(snapshot);
        bool valid = false;
        const int value = original.output.trimmed().toInt(&valid);
        if (!original.success || !valid || value < 0 || value > (i == 0 ? 8 : 2))
            return QStringLiteral("ARP 参数备份失败，未修改网络：") + failure(snapshot, original);
        Change sysctlChange;
        sysctlChange.apply = {"sysctl", {"-w", keys.at(i) + "=" + values.at(i)}, {}};
        sysctlChange.undo = {{"sysctl", {"-w", keys.at(i) + "=" + QString::number(value)}, {}}};
        changes.append(sysctlChange);
    }

    for (int i = 0; i < changes.size(); ++i) {
        const auto result = run(changes.at(i).apply);
        if (result.success)
            continue;
        QStringList rollbackErrors;
        // 失败命令也可能已改变内核状态（例如超时），一并恢复；逆序撤销所有已尝试步骤。
        for (int j = i; j >= 0; --j) {
            for (const Command &undo : changes.at(j).undo) {
                const auto undone = run(undo);
                if (!undone.success)
                    rollbackErrors.append(failure(undo, undone));
            }
        }
        const QString originalError = QStringLiteral("应用失败：") + failure(changes.at(i).apply, result);
        return rollbackErrors.isEmpty()
            ? originalError + QStringLiteral("\n已回滚本次修改，恢复原有路由及 ARP 参数。")
            : originalError + QStringLiteral("\n回滚未完全成功，请检查网络状态：\n")
                + rollbackErrors.join(QLatin1Char('\n'));
    }
    return {};
}
