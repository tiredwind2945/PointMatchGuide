#include "linuxdirectlinkroutecontroller.h"

#include "platform/privilege/privilegedprocesslauncher.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileDevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>

LinuxDirectLinkRouteController::LinuxDirectLinkRouteController(QObject *parent)
    : QObject(parent)
{
}

void LinuxDirectLinkRouteController::apply(const LinuxDirectLinkRouteConfig &config,
                                           Completion completion)
{
    const QString validationError = LinuxDirectLinkRoutePolicy::validate(config);
    if (!validationError.isEmpty()) {
        if (completion)
            completion(false, validationError);
        return;
    }
#ifdef Q_OS_WIN
    if (completion)
        completion(false, QStringLiteral("双直连同网段路由仅支持 Linux"));
    return;
#else
    QJsonObject object;
    object[QStringLiteral("remoteDeviceIp")] = config.remoteDeviceIp.trimmed();
    object[QStringLiteral("remoteDeviceInterface")] = config.remoteDeviceInterface.trimmed();
    object[QStringLiteral("monitoringBackendIp")] = config.monitoringBackendIp.trimmed();
    object[QStringLiteral("monitoringBackendInterface")] = config.monitoringBackendInterface.trimmed();
    const QString tempFile = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
        + QStringLiteral("/pmg_direct_link_")
        + QString::number(QRandomGenerator::global()->generate64(), 16) + QStringLiteral(".json");
    QFile file(tempFile);
    if (!file.open(QIODevice::WriteOnly)) {
        if (completion)
            completion(false, QStringLiteral("无法写入临时路由配置文件"));
        return;
    }
    file.write(QJsonDocument(object).toJson());
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.close();

    auto *process = new QProcess(this);
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [process, tempFile, completion](int exitCode, QProcess::ExitStatus status) {
        const QString error = PrivilegedProcessLauncher::tailOfText(
            QString::fromUtf8(process->readAllStandardError()), 800);
        process->deleteLater();
        QFile::remove(tempFile);
        const bool success = status == QProcess::NormalExit && exitCode == 0;
        if (completion) {
            completion(success, success ? QString() :
                (exitCode == 126 ? QStringLiteral("管理员认证已取消") :
                    (error.isEmpty() ? QStringLiteral("提权路由设置失败") : error)));
        }
    });
    connect(process, &QProcess::errorOccurred, this, [process, tempFile, completion](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        QFile::remove(tempFile);
        if (completion)
            completion(false, QStringLiteral("无法启动 pkexec"));
    });
    process->start(QStringLiteral("pkexec"),
        PrivilegedProcessLauncher::buildPkexecArguments(
        QCoreApplication::applicationFilePath(), QStringLiteral("--apply-direct-link-routes"), tempFile));
#endif
}
