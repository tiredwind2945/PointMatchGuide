#include "channelconfigcontroller.h"
#include "networkconfigcontroller.h"
#include "ui/context/projectuicontext.h"
#include "ui/components/network/iec61850networkconfigwidget.h"
#include "ui/pages/network/iec61850receiverconfigwidget.h"
#include "store/facade/dbmanager.h"
#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/common/iec61850dualnetworkpolicy.h"
#include "platform/network/common/iec61850timesyncconfig.h"

QString ChannelConfigController::saveReceiverNetworkConfig(int projectId)
{
    auto *network = m_view.w_61850_network_config;
    auto *editor = m_view.w_61850_receiver_config;
    if (m_61850MmsPort < 1 || m_61850MmsPort > 65535)
        return QStringLiteral("MMS 端口应为 1～65535。");
    if (!editor->isEnabled())
        return QStringLiteral("接收方配置不可编辑，请检查工程配置。");
    // 先固化当前正在编辑的一侧，再以 A/B 完整快照构建同一事务方案。
    m_network->captureNetSlotFromUi(network->useBNetwork());
    const NetConfigPair slotA = m_network->netSlotA();
    const NetConfigPair slotB = m_network->netSlotB();
    editor->setNetworkContext(network->useBNetwork(), network->dualNetworkEnabled(),
                              slotA.netcard, slotB.netcard);
    const QString inputError = editor->validateConfiguration();
    if (!inputError.isEmpty())
        return inputError;
    const auto receivers = editor->configuration();
    const auto timeSync = editor->timeSyncConfiguration();
    ReceiverNetworkPlan plan;
    const QString error = ReceiverNetworkPlanPolicy::build(receivers,
        {slotA.netcard, slotA.ip, slotA.mask, {}},
        {slotB.netcard, slotB.ip, slotB.mask, {}}, network->useBNetwork(),
        network->dualNetworkEnabled(), network->iedRows(), &plan);
    if (!error.isEmpty()) {
        network->expandDetails();
        return error;
    }
    const QString timeSyncError = Iec61850TimeSyncConfigPolicy::appendToPlan(timeSync, &plan);
    if (!timeSyncError.isEmpty())
        return timeSyncError;
    // 接收方配置只派生左侧 A/B 网卡，不允许右侧反向覆盖。
    auto config = DBManager::instance().loadProtocol61850Config(projectId);
    const bool useB = network->useBNetwork();
    config.netType = useB ? "B" : "A";
    config.dualNetworkEnabled = network->dualNetworkEnabled();
    config.netcard = slotA.netcard;
    config.localIp = slotA.ip.trimmed();
    config.localMask = slotA.mask.trimmed();
    config.localGateway.clear();
    config.netcardB = slotB.netcard;
    config.localIpB = slotB.ip.trimmed();
    config.localMaskB = slotB.mask.trimmed();
    config.localGatewayB.clear();
    config.selectedIeds = config.dualNetworkEnabled
        ? network->selectedIedNames() : network->selectedVisibleIedNames();
    config.scdFile = m_projectContext->scdFile();
    config.version = m_61850Version;
    config.mmsPort = m_61850MmsPort;
    config.gooseEnabled = m_61850GooseEnabled;
    config.svEnabled = m_61850SvEnabled;
    config.timeSync = Iec61850TimeSyncConfigPolicy::modeName(timeSync.enabled);
    config.sntpServer = timeSync.serverIp;
    // 持久化用户选择的对时网卡，供源地址绑定与异步一致性核对。
    config.sntpInterface = timeSync.interfaceName;
    config.receiverNetworkJson = Iec61850ReceiverConfigPolicy::encode(receivers);
    config.remoteDeviceClientIp.clear();
    config.monitoringBackendClientIp.clear();
    config.remoteDeviceInterface.clear();
    config.monitoringBackendInterface.clear();
    for (const auto &receiver : receivers.receivers) {
        if (!receiver.enabled)
            continue;
        const QString summaryIp = (!config.dualNetworkEnabled && useB)
            ? receiver.ipB : receiver.ip;
        if (receiver.role == "remote" && config.remoteDeviceClientIp.isEmpty()) {
            config.remoteDeviceClientIp = summaryIp;
            config.remoteDeviceInterface = receiver.directInterface;
        } else if (receiver.role == "backend" && config.monitoringBackendClientIp.isEmpty()) {
            config.monitoringBackendClientIp = summaryIp;
            config.monitoringBackendInterface = receiver.directInterface;
        }
    }
    if (!DBManager::instance().saveProtocol61850Config(projectId, config))
        return QStringLiteral("协议配置写入失败，未应用网络。");
    m_61850ReceiverNetworkJson = config.receiverNetworkJson;
    m_61850RemoteDeviceClientIp = config.remoteDeviceClientIp;
    m_61850MonitoringBackendClientIp = config.monitoringBackendClientIp;
    m_61850RemoteDeviceInterface = config.remoteDeviceInterface;
    m_61850MonitoringBackendInterface = config.monitoringBackendInterface;
    return {};
}
