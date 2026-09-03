#include "linuxdirectlinkrouteexecutor.h"

#include "platform/network/linux/linuxdirectlinkroutetransaction.h"

#include <QLockFile>
#include <QProcess>

QString LinuxDirectLinkRouteExecutor::apply(const LinuxDirectLinkRouteConfig &config)
{
#ifdef Q_OS_LINUX
    // 锁跨提权进程共享，防止连续点击保存导致快照和回滚相互覆盖。
    QLockFile lock(QStringLiteral("/run/lock/pointmatchguide-direct-link-routes.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        return QStringLiteral("其他双直连路由操作正在执行，或无法获取网络配置锁；本次未修改网络。");
    return LinuxDirectLinkRouteTransaction::apply(config,
        [](const QString &program, const QStringList &arguments, const QByteArray &input) {
            QProcess process;
            process.start(program, arguments);
            if (!process.waitForStarted(10000))
                return DirectLinkCommandResult{false, {}, process.errorString()};
            if (!input.isEmpty() && process.write(input) != input.size()) {
                process.kill();
                process.waitForFinished(1000);
                return DirectLinkCommandResult{false, {}, QStringLiteral("路由快照写入子进程失败")};
            }
            process.closeWriteChannel();
            if (!process.waitForFinished(10000)) {
                // 必须结束超时子进程，避免它在回滚开始后又继续修改网络。
                process.kill();
                process.waitForFinished(1000);
                return DirectLinkCommandResult{false, {}, QStringLiteral("命令执行超时或异常终止")};
            }
            const bool success = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
            return DirectLinkCommandResult{success, process.readAllStandardOutput(),
                                            QString::fromUtf8(process.readAllStandardError()).trimmed()};
        });
#else
    Q_UNUSED(config);
    return QStringLiteral("双直连路由仅支持 Linux");
#endif
}
