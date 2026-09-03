#include "platform/network/common/networkconfigurationexecutor.h"

#include <QProcess>

namespace NetworkConfigurationExecutor {

NetworkPlatformInfo currentPlatform()
{
    return {QStringLiteral("windows"), {}, QStringLiteral("Windows"), true};
}

NetworkConfigurationResult applyStatic(const NetworkConfigurationRequest &request)
{
    const QString validationError = validate(request);
    if (!validationError.isEmpty())
        return {false, validationError};

    QStringList arguments = {
        QStringLiteral("interface"), QStringLiteral("ip"),
        QStringLiteral("set"), QStringLiteral("address"),
        QStringLiteral("name=") + request.interfaceName.trimmed(),
        QStringLiteral("source=static"),
        QStringLiteral("addr=") + request.ip.trimmed(),
        QStringLiteral("mask=") + request.netmask.trimmed()};
    arguments.append(request.gateway.trimmed().isEmpty()
        ? QStringLiteral("gateway=none")
        : QStringLiteral("gateway=") + request.gateway.trimmed());

    QProcess process;
    process.start(QStringLiteral("netsh"), arguments);
    if (!process.waitForFinished(20000))
        return {false, QStringLiteral("netsh 执行超时")};
    if (process.exitCode() == 0)
        return {true, {}};

    QString error = QString::fromLocal8Bit(
        process.readAllStandardError()).trimmed();
    if (error.isEmpty()) {
        error = QString::fromLocal8Bit(
            process.readAllStandardOutput()).trimmed();
    }
    return {false, error.isEmpty() ? QStringLiteral("netsh 设置失败") : error};
}

} // namespace NetworkConfigurationExecutor
