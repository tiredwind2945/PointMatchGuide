#include "receivernetworkhelper.h"
#include "receivernetworkplan.h"
#include "networkdhcpconfiguration.h"
#include "iec61850timesyncconfig.h"
#include "platform/network/linux/linuxreceivernetworkexecutor.h"
#include "platform/timesync/iec61850timesyncservice.h"
#include "platform/timesync/continuoussntprunner.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include <QFile>
#include <QJsonDocument>
#include <QDebug>
#include <cstdio>

int runReceiverNetworkHelper(const QString &requestPath)
{
    QFile request(requestPath);
    if (!request.open(QIODevice::ReadOnly) || request.size() > 1024 * 1024)
        return 1;
    const auto object = QJsonDocument::fromJson(request.readAll()).object();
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
    QString error = LinuxReceiverNetworkExecutor::apply(plan, restore, &feedback);
    if (error.isEmpty() && !dhcpInterface.isEmpty()) {
        error = feedback.warnings.isEmpty()
            ? NetworkDhcpConfiguration::apply(dhcpInterface).error
            : QStringLiteral("临时网络资源未完整清理，未恢复 DHCP：") + feedback.warnings.join('\n');
    }
    const bool networkApplied = error.isEmpty() && !restore;
    if (error.isEmpty() && !restore) {
        const QString syncError = Iec61850TimeSyncService::synchronizeSystemClock(
            timeSync, plan, &feedback);
        if (!syncError.isEmpty()) {
            error = QStringLiteral("网络已应用，但%1；未启动 61850 服务。")
                        .arg(syncError);
        }
    }
    if (error.isEmpty() && !restore && !object.value("socket").toString().isEmpty()) {
        const int port = object.value("port").toInt();
        if (port < 1 || port >= 1024)
            error = QStringLiteral("网络已应用，但特权端口参数不合法。");
        else if (!PrivilegedSocketTransfer::bindAndSend("0.0.0.0", quint16(port), object.value("socket").toString(), &error))
            error.prepend(QStringLiteral("网络已应用，但端口预绑定失败："));
    }
    // 独立模拟器没有持续对时诉求；若端口交接等后置步骤失败，立即恢复
    // 本次受控地址，不能留下“A 已生效、服务未启动”的半完成现场状态。
    if (!error.isEmpty() && networkApplied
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
