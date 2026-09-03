#include "networkconfigcontroller.h"
#include "receivernetworkapplycontroller.h"
#include "store/facade/dbmanager.h"
#include "platform/network/common/iec61850dualnetworkpolicy.h"
#include "platform/network/common/iec61850timesyncconfig.h"
#include "platform/network/common/receivernetworkplan.h"
#include "platform/privilege/privilegedsockettransfer.h"

bool NetworkConfigController::isReceiverNetworkBusy() const
{
    return m_receiverNetworkApplyController->isBusy();
}

void NetworkConfigController::applyReceiverNetwork(bool startServer, bool restoreOnly,
    const std::function<void(bool, qintptr, const QString &)> &completion)
{
    const int projectId = DBManager::instance().currentProjectId();
    const QString projectPath = DBManager::instance().currentProjectDir();
    const auto config = DBManager::instance().loadProtocol61850Config(projectId);
    ReceiverNetworkPlan plan;
    Iec61850TimeSyncConfig timeSync{
        Iec61850TimeSyncConfigPolicy::isEnabledMode(config.timeSync),
        config.sntpServer, config.sntpInterface};
    if (!restoreOnly) {
        Iec61850ReceiverConfig receivers;
        if (!Iec61850ReceiverConfigPolicy::decode(config.receiverNetworkJson, &receivers)) {
            completion(false, -1, QStringLiteral("请先保存有效的接收方配置。"));
            return;
        }
        QVector<Iec61850IedAddressRow> rows;
        for (const auto &row : DBManager::instance().loadIeds()) {
            const QString name = row.value("name").toString();
            rows.append({name, row.value("ip").toString(), row.value("ip_b").toString(), config.selectedIeds.contains(name)});
        }
        const bool useB = config.netType == "B";
        const Iec61850NetworkSettings settingsA{
            config.netcard, config.localIp, config.localMask, {}};
        const Iec61850NetworkSettings settingsB{
            config.netcardB, config.localIpB, config.localMaskB, {}};
        const QString error = ReceiverNetworkPlanPolicy::build(receivers,
            settingsA, settingsB, useB, config.dualNetworkEnabled, rows, &plan);
        if (!error.isEmpty()) {
            completion(false, -1, error);
            return;
        }
        const QString timeSyncError = Iec61850TimeSyncConfigPolicy::appendToPlan(
            timeSync, &plan);
        if (!timeSyncError.isEmpty()) {
            completion(false, -1, timeSyncError);
            return;
        }
    }
    m_receiverNetworkApplyController->apply(
        plan, timeSync, quint16(config.mmsPort), startServer, restoreOnly,
        [this, projectId, projectPath, config, completion](bool success, qintptr socket, const QString &detail) {
            // 异步过程中工程不可切换；仍保留防线，避免把旧工程监听句柄交给新工程。
            if (success && (!DBManager::instance().isProjectOpen()
                || projectId != DBManager::instance().currentProjectId()
                || projectPath != DBManager::instance().currentProjectDir())) {
                if (socket >= 0)
                    PrivilegedSocketTransfer::closeReceiver(socket, {});
                completion(false, -1, QStringLiteral("工程已变化；网络已应用但未启动服务。"));
                return;
            }
            if (success) {
                const auto current = DBManager::instance().loadProtocol61850Config(projectId);
                if (current.receiverNetworkJson != config.receiverNetworkJson || current.netcard != config.netcard
                    || current.netcardB != config.netcardB || current.localIp != config.localIp
                    || current.localIpB != config.localIpB || current.localMask != config.localMask
                    || current.localMaskB != config.localMaskB || current.netType != config.netType
                    || current.dualNetworkEnabled != config.dualNetworkEnabled || current.mmsPort != config.mmsPort
                    || current.timeSync != config.timeSync || current.sntpServer != config.sntpServer
                    || current.sntpInterface != config.sntpInterface
                    || current.selectedIeds != config.selectedIeds || current.scdFile != config.scdFile) {
                    if (socket >= 0)
                        PrivilegedSocketTransfer::closeReceiver(socket, {});
                    completion(false, -1, QStringLiteral("应用期间配置发生变化；旧方案已应用，请重新应用当前配置后启动。"));
                    return;
                }
            }
            completion(success, socket, detail);
        }, projectPath);
}
