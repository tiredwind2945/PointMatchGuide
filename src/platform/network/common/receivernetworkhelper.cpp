#include "receivernetworkhelper.h"
#include "receivernetworkplan.h"
#include "networkdhcpconfiguration.h"
#include "networkstaticconfiguration.h"
#include "iec61850timesyncconfig.h"
#include "platform/network/linux/linuxreceivernetworkexecutor.h"
#include "platform/timesync/iec61850timesyncservice.h"
#include "platform/timesync/continuoussntprunner.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include <QFile>
#include <QJsonDocument>
#include <QDebug>
#include <cstdio>

namespace {
bool advanceCombined(const QString &stage)
{
    const auto event = QJsonDocument(QJsonObject{{"event", "combinedStage"}, {"stage", stage}})
                           .toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(event.constData(), 1, size_t(event.size()), stdout);
    std::fflush(stdout);
    char command[32] = {};
    return std::fgets(command, sizeof(command), stdin) && QByteArray(command).trimmed() == "continue";
}
}

QString ReceiverNetworkHelper::runCombinedPrelude(bool needs104, bool needsSync, const CombinedPrelude &operations)
{
    if ((needs104 && !operations.apply104) || (needsSync && !operations.synchronize) || !operations.advance)
        return QStringLiteral("联合网络操作不可用。");
    if (needs104) {
        const auto error = operations.apply104();
        if (!error.isEmpty()) return error;
        if (!operations.advance(QStringLiteral("104"))) return QStringLiteral("网络操作已取消。");
    }
    if (needsSync) {
        const auto error = operations.synchronize();
        if (!error.isEmpty()) return error;
        if (!operations.advance(QStringLiteral("timesync"))) return QStringLiteral("网络操作已取消。");
    }
    return {};
}

int runReceiverNetworkHelper(const QString &requestPath)
{
    QFile request(requestPath);
    if (!request.open(QIODevice::ReadOnly) || request.size() > 1024 * 1024)
        return 1;
    const auto object = QJsonDocument::fromJson(request.readAll()).object();
    if ((object.contains("combined") && !object.value("combined").isBool())
        || (object.contains("combined104Only") && !object.value("combined104Only").isBool())
        || (object.value("combined").toBool() && object.value("combined104Only").toBool())
        || (object.value("combined104Only").toBool() && (object.contains("plan") || object.contains("socket")
            || object.contains("restore") || object.contains("timeSync") || object.contains("independentTimeSync")))
        || (object.value("combined").toBool() && object.contains("standaloneTimeSync"))) {
        qWarning().noquote() << QStringLiteral("联合网络请求类型不合法。"); return 1;
    }
    if (object.value("combined104Only").toBool()) {
        const auto rows = object.value("static104Batch");
        Iec61850TimeSyncConfig sync;
        if (!rows.isArray() || rows.toArray().isEmpty() || rows.toArray().size() > 4
            || !object.value("standaloneTimeSync").isObject()
            || !Iec61850TimeSyncConfigPolicy::decode(object.value("standaloneTimeSync").toObject(), &sync)
            || !sync.enabled || !Iec61850TimeSyncConfigPolicy::validateInput(sync, true, {}).isEmpty()) {
            qWarning().noquote() << QStringLiteral("104 网络与对时请求不合法。"); return 1;
        }
        QVector<NetworkStaticConfiguration::Settings> settings;
        for (const auto &row : rows.toArray()) {
            NetworkStaticConfiguration::Settings item;
            if (!row.isObject() || !NetworkStaticConfiguration::decode(row.toObject(), &item)) {
                qWarning().noquote() << QStringLiteral("104 批量网络请求不合法。"); return 1;
            }
            settings.append(item);
        }
        ManagedNetworkFeedback feedback;
        const ReceiverNetworkHelper::CombinedPrelude operations{
            [&] { return LinuxReceiverNetworkExecutor::applyStatic104(settings); },
            [&] { return Iec61850TimeSyncService::synchronizeSystemClock(sync, {}, &feedback); },
            advanceCombined};
        const auto error = ReceiverNetworkHelper::runCombinedPrelude(true, true, operations);
        if (!error.isEmpty()) { qWarning().noquote() << error; return 1; }
        const auto ready = ContinuousSntpRunner::encodeEvent(QStringLiteral("ready"), feedback);
        std::fwrite(ready.constData(), 1, size_t(ready.size()), stdout); std::fflush(stdout);
        return ContinuousSntpRunner::run(sync, {});
    }
    const bool combined = object.value("combined").toBool();
    if (object.contains("static104Batch") && !combined) {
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
        const auto error = LinuxReceiverNetworkExecutor::applyStatic104({settings});
        if (!error.isEmpty()) qWarning().noquote() << error;
        return error.isEmpty() ? 0 : 1;
    }
    ReceiverNetworkPlan plan;
    Iec61850TimeSyncConfig timeSync;
    Iec61850TimeSyncConfig independentTimeSync;
    QVector<NetworkStaticConfiguration::Settings> combined104;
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
    if (combined) {
        const auto rows = object.value("static104Batch");
        if (restore || !rows.isArray() || rows.toArray().size() > 4
            || !object.value("independentTimeSync").isObject()
            || !Iec61850TimeSyncConfigPolicy::decode(object.value("independentTimeSync").toObject(), &independentTimeSync)
            || !Iec61850TimeSyncConfigPolicy::validateInput(independentTimeSync, true, {}).isEmpty()
            || (timeSync.enabled && independentTimeSync.enabled)
            || (rows.toArray().isEmpty() && !independentTimeSync.enabled)
            || (!object.value("socket").toString().isEmpty()
                && (object.value("port").toInt() < 1 || object.value("port").toInt() >= 1024))) {
            qWarning().noquote() << QStringLiteral("联合网络请求不合法。");
            return 1;
        }
        for (const auto &row : rows.toArray()) {
            NetworkStaticConfiguration::Settings item;
            if (!row.isObject() || !NetworkStaticConfiguration::decode(row.toObject(), &item)) {
                qWarning().noquote() << QStringLiteral("104 批量网络请求不合法。");
                return 1;
            }
            combined104.append(item);
        }
    }
    ManagedNetworkFeedback feedback;
    QJsonObject independentSyncFeedback;
    if (combined) {
        const ReceiverNetworkHelper::CombinedPrelude operations{
            [&] { return LinuxReceiverNetworkExecutor::applyStatic104(combined104); },
            [&] {
                const auto error = Iec61850TimeSyncService::synchronizeSystemClock(independentTimeSync, {}, &feedback);
                if (!error.isEmpty()) return error;
                independentSyncFeedback = feedback.timeSync;
                return QString();
            }, advanceCombined};
        const auto error = ReceiverNetworkHelper::runCombinedPrelude(!combined104.isEmpty(), independentTimeSync.enabled, operations);
        if (!error.isEmpty()) { qWarning().noquote() << error; return 1; }
    }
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
    if (independentTimeSync.enabled) feedback.timeSync = independentSyncFeedback;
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
    if (!error.isEmpty() || restore || (!timeSync.enabled && !independentTimeSync.enabled)) {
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
    return independentTimeSync.enabled ? ContinuousSntpRunner::run(independentTimeSync, {})
                                       : ContinuousSntpRunner::run(timeSync, plan);
}
