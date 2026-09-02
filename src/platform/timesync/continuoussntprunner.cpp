#include "continuoussntprunner.h"

#include "iec61850timesyncservice.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSocketNotifier>
#include <QTimer>

#include <cstdio>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {
void publish(const QString &event, const ManagedNetworkFeedback &feedback)
{
    const QByteArray line = ContinuousSntpRunner::encodeEvent(event, feedback);
    std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
    std::fflush(stdout);
}
}

int ContinuousSntpRunner::run(const Iec61850TimeSyncConfig &config,
                              const ReceiverNetworkPlan &plan)
{
#ifndef Q_OS_LINUX
    Q_UNUSED(config);
    Q_UNUSED(plan);
    return 1;
#else
    if (!config.enabled)
        return 0;

    // 管道由启动本助手的普通用户进程独占；父进程退出会产生 EOF，避免留下 root 孤儿进程。
    QByteArray commandBuffer;
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated,
                     QCoreApplication::instance(), [&] {
        char bytes[256];
        const ssize_t count = ::read(STDIN_FILENO, bytes, sizeof(bytes));
        if (count <= 0) {
            QCoreApplication::quit();
            return;
        }
        commandBuffer.append(bytes, int(count));
        while (commandBuffer.contains('\n')) {
            const QByteArray command = commandBuffer.left(commandBuffer.indexOf('\n')).trimmed();
            commandBuffer.remove(0, commandBuffer.indexOf('\n') + 1);
            if (command == "stop") {
                QCoreApplication::quit();
                return;
            }
        }
    });

    QTimer timer;
    timer.setInterval(60 * 1000);
    QObject::connect(&timer, &QTimer::timeout,
                     QCoreApplication::instance(), [config, plan] {
        ManagedNetworkFeedback feedback;
        Iec61850TimeSyncService::synchronizeSystemClock(config, plan, &feedback);
        feedback.timeSync.insert(QStringLiteral("continuous"), true);
        feedback.timeSync.insert(QStringLiteral("completedAt"),
                                 QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
        publish(QStringLiteral("timesync"), feedback);
    });
    timer.start();
    return QCoreApplication::exec();
#endif
}
