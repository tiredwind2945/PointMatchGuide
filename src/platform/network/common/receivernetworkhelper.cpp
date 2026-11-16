#include "receivernetworkhelper.h"
#include "receivernetworkplan.h"
#include "networkdhcpconfiguration.h"
#include "networkstaticconfiguration.h"
#include "managednetworkrecovery.h"
#include "iec61850timesyncconfig.h"
#include "platform/network/linux/linuxreceivernetworkexecutor.h"
#include "platform/timesync/iec61850timesyncservice.h"
#include "platform/timesync/continuoussntprunner.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include <QFile>
#include <QJsonDocument>
#include <QDebug>
#include <QLockFile>
#ifdef Q_OS_LINUX
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <cstdio>

int runReceiverNetworkHelper(const QString &requestPath)
{
    QFile request(requestPath);
    if (!request.open(QIODevice::ReadOnly) || request.size() > 1024 * 1024)
        return 1;
    const auto object = QJsonDocument::fromJson(request.readAll()).object();
    if (object.contains("static104Batch")) {
        const auto rows = object.value("static104Batch");
        if (!rows.isArray() || rows.toArray().isEmpty() || rows.toArray().size() > 4) {
            qWarning().noquote() << QStringLiteral("104 批量网络请求不合法。");
            return 1;
        }
        QVector<NetworkStaticConfiguration::Settings> settings;
        for (const auto &row : rows.toArray()) {
            NetworkStaticConfiguration::Settings item;
            if (!row.isObject() || !NetworkStaticConfiguration::decode(row.toObject(), &item)) {
                qWarning().noquote() << QStringLiteral("104 批量网络请求不合法。");
                return 1;
            }
            settings.append(item);
        }
        const auto error = LinuxReceiverNetworkExecutor::applyStatic104(settings);
        if (!error.isEmpty()) qWarning().noquote() << error;
        return error.isEmpty() ? 0 : 1;
    }
    if (object.contains("standaloneTimeSync")) {
        Iec61850TimeSyncConfig sync;
        ReceiverNetworkPlan plan;
        if (!object.value("standaloneTimeSync").isObject()
            || !Iec61850TimeSyncConfigPolicy::decode(object.value("standaloneTimeSync").toObject(), &sync)
            || !sync.enabled || !Iec61850TimeSyncConfigPolicy::validateInput(sync, true, {}).isEmpty()
            || Iec61850TimeSyncConfigPolicy::sourceAddress(sync, plan).isEmpty()) {
            qWarning().noquote() << QStringLiteral("对时配置无效，或所选网卡没有与对时地址同网段的 IPv4 地址。");
            return 1;
        }
        ManagedNetworkFeedback feedback;
        const auto error = Iec61850TimeSyncService::synchronizeSystemClock(sync, plan, &feedback);
        if (!error.isEmpty()) {
            qWarning().noquote() << error;
            const auto result = QJsonDocument(feedback.toJson()).toJson(QJsonDocument::Compact);
            std::fwrite(result.constData(), 1, size_t(result.size()), stdout);
            return 1;
        }
        const auto ready = ContinuousSntpRunner::encodeEvent(QStringLiteral("ready"), feedback);
        std::fwrite(ready.constData(), 1, size_t(ready.size()), stdout);
        std::fflush(stdout);
        return ContinuousSntpRunner::run(sync, plan);
    }
    if (object.contains("static104")) {
        NetworkStaticConfiguration::Settings settings;
        if (!object.value("static104").isObject()
            || !NetworkStaticConfiguration::decode(object.value("static104").toObject(), &settings)) {
            qWarning().noquote() << QStringLiteral("104 静态网络请求不合法。");
            return 1;
        }
#ifdef Q_OS_LINUX
        const QByteArray directory("/run/pointmatchguide-network");
        if (::geteuid() != 0 || (::mkdir(directory.constData(), 0700) != 0 && errno != EEXIST)) {
            qWarning().noquote() << QStringLiteral("无法创建管理员网络锁，未修改网络。");
            return 1;
        }
        struct stat metadata{};
        if (::lstat(directory.constData(), &metadata) != 0 || !S_ISDIR(metadata.st_mode)
            || metadata.st_uid != 0 || (metadata.st_mode & 0077) != 0) {
            qWarning().noquote() << QStringLiteral("网络归属目录权限不安全，未修改网络。");
            return 1;
        }
        QLockFile lock(QString::fromUtf8(directory) + "/apply.lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) {
            qWarning().noquote() << QStringLiteral("其他网络操作正在执行，未修改网络。");
            return 1;
        }
#else
        qWarning().noquote() << QStringLiteral("当前系统不支持此网络助手。");
        return 1;
#endif
        const auto recoveryError = ManagedNetworkRecovery::validate104Card(settings.netcard);
        if (!recoveryError.isEmpty()) {
            qWarning().noquote() << recoveryError;
            return 1;
        }
        const auto result = NetworkStaticConfiguration::apply(settings);
        QString error = result.error;
        if (result.success) error = NetworkStaticConfiguration::verify(settings, NetworkInterfaceQuery::find(settings.netcard));
        if (!error.isEmpty()) qWarning().noquote() << QStringLiteral("104 网络配置未确认成功，系统配置可能已更改：") + error;
        return result.success && error.isEmpty() ? 0 : 1;
    }
    ReceiverNetworkPlan plan;
    Iec61850TimeSyncConfig timeSync;
    const bool restore = object.value("restore").toBool();
    const QString dhcpInterface = object.value("dhcpInterface").toString();
    if (!object.value("restore").isBool()
        || (object.contains("dhcpInterface") && !object.value("dhcpInterface").isString())
        || (!dhcpInterface.isEmpty() && (!restore || !NetworkDhcpConfiguration::validateInterface(dhcpInterface).isEmpty()))
        || (object.contains("timeSync")
            && (!object.value("timeSync").isObject()
                || !Iec61850TimeSyncConfigPolicy::decode(
                    object.value("timeSync").toObject(), &timeSync)))
        || (!restore
            && (!ReceiverNetworkPlanPolicy::decode(
                    object.value("plan").toObject(), &plan)
                || !Iec61850TimeSyncConfigPolicy::validatePlanMembership(
                    timeSync, plan).isEmpty()))) {
        qWarning() << "接收方网络请求不合法";
        return 1;
    }
    ManagedNetworkFeedback feedback;
    const auto finishStartup = [&]() -> QString {
        auto error = Iec61850TimeSyncService::synchronizeSystemClock(timeSync, plan, &feedback);
        if (!error.isEmpty()) return QStringLiteral("对时失败，未启动 61850 服务：") + error;
        if (!object.value("socket").toString().isEmpty()) {
            const int port = object.value("port").toInt();
            if (port < 1 || port >= 1024) return QStringLiteral("特权端口参数不合法。");
            if (!PrivilegedSocketTransfer::bindAndSend("0.0.0.0", quint16(port), object.value("socket").toString(), &error))
                return QStringLiteral("端口预绑定失败：") + error;
        }
        return {};
    };
    const bool rebuild = !restore && plan.rebuildInterfaces;
    QString error = LinuxReceiverNetworkExecutor::apply(plan, restore, &feedback,
        rebuild ? std::function<QString()>(finishStartup) : std::function<QString()>());
    if (error.isEmpty() && !dhcpInterface.isEmpty()) {
        error = feedback.warnings.isEmpty()
            ? NetworkDhcpConfiguration::apply(dhcpInterface).error
            : QStringLiteral("临时网络资源未完整清理，未恢复 DHCP：") + feedback.warnings.join('\n');
    }
    const bool networkApplied = error.isEmpty() && !restore;
    if (error.isEmpty() && !restore && !rebuild) error = finishStartup();
    // 独立模拟器没有持续对时诉求；若端口交接等后置步骤失败，立即恢复
    // 本次受控地址，不能留下“A 已生效、服务未启动”的半完成现场状态。
    if (!error.isEmpty() && networkApplied && !rebuild
        && object.value("rollbackOnPostApplyFailure").toBool()) {
        ManagedNetworkFeedback rollbackFeedback;
        const QString rollback = LinuxReceiverNetworkExecutor::apply(
            ReceiverNetworkPlan{}, true, &rollbackFeedback);
        if (rollback.isEmpty())
            error += QStringLiteral("\n已回滚本次网络改动。");
        else
            error += QStringLiteral("\n网络恢复失败，请停止操作并检查恢复记录：")
                + rollback;
    }
    if (!error.isEmpty())
        qWarning().noquote() << error;
    if (!error.isEmpty() || restore || !timeSync.enabled) {
        const auto feedbackJson = QJsonDocument(feedback.toJson()).toJson(QJsonDocument::Compact);
        std::fwrite(feedbackJson.constData(), 1, size_t(feedbackJson.size()), stdout);
        return error.isEmpty() ? 0 : 1;
    }
    // 首次对时和端口交接都已完成，可以让 UI 启动服务；随后保持本次
    // pkexec 权限，在独立事件循环中周期校时，不能再让网络进度框等进程退出。
    const QByteArray ready = ContinuousSntpRunner::encodeEvent(
        QStringLiteral("ready"), feedback);
    std::fwrite(ready.constData(), 1, size_t(ready.size()), stdout);
    std::fflush(stdout);
    return ContinuousSntpRunner::run(timeSync, plan);
}
