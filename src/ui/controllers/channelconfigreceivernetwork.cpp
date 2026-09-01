#include "channelconfigcontroller.h"
#include "networkconfigcontroller.h"
#include "ui_mainwindow.h"
#include "mainwindow.h"
#include "core/dbmanager.h"
#include "core/receivernetworkplan.h"
#include "core/iec61850dualnetworkpolicy.h"
#include "core/iec61850timesyncconfig.h"

QString ChannelConfigController::saveReceiverNetworkConfig(int projectId)
{
    auto *network = ui->w_61850_network_config;
    auto *editor = ui->w_61850_receiver_config;
    if (m_61850MmsPort < 1 || m_61850MmsPort > 65535)
        return QStringLiteral("MMS 端口应为 1～65535。");
    if (!editor->isEnabled())
        return QStringLiteral("接收方配置不可编辑，请检查工程配置。");
    const auto fields = network->fields();
    // 保存入口再同步一次，覆盖外部批量回填时阻塞控件信号的情形。
    editor->setCarrierInterface(fields.netcard);
    const QString inputError = editor->validateConfiguration();
    if (!inputError.isEmpty())
        return inputError;
    const auto receivers = editor->configuration();
    const auto timeSync = editor->timeSyncConfiguration();
    ReceiverNetworkPlan plan;
    const QString error = ReceiverNetworkPlanPolicy::build(receivers, fields, network->useBNetwork(),
        network->dualNetworkEnabled(), network->iedRows(), &plan);
    if (!error.isEmpty())
        return error;
    const QString timeSyncError = Iec61850TimeSyncConfigPolicy::appendToPlan(timeSync, &plan);
    if (!timeSyncError.isEmpty())
        return timeSyncError;
    // 两种接入方式都以左侧网卡承载 IED IP；右侧不能反向覆盖左侧选择。
    auto config = DBManager::instance().loadProtocol61850Config(projectId);
    const bool useB = network->useBNetwork();
    config.netType = useB ? "B" : "A";
    config.dualNetworkEnabled = false;
    (useB ? config.netcardB : config.netcard) = fields.netcard;
    (useB ? config.localIpB : config.localIp) = fields.ip.trimmed();
    (useB ? config.localMaskB : config.localMask) = fields.mask.trimmed();
    // 接收方方案不使用默认网关，不保存系统回填的无关网关作为待应用参数。
    (useB ? config.localGatewayB : config.localGateway).clear();
    config.selectedIeds = network->selectedVisibleIedNames();
    config.scdFile = m_window->scdFile();
    config.version = m_61850Version;
    config.mmsPort = m_61850MmsPort;
    config.gooseEnabled = m_61850GooseEnabled;
    config.svEnabled = m_61850SvEnabled;
    config.timeSync = Iec61850TimeSyncConfigPolicy::modeName(timeSync.enabled);
    config.sntpServer = timeSync.serverIp;
    config.sntpInterface = timeSync.interfaceName;
    config.receiverNetworkJson = Iec61850ReceiverConfigPolicy::encode(receivers);
    config.remoteDeviceClientIp.clear();
    config.monitoringBackendClientIp.clear();
    config.remoteDeviceInterface.clear();
    config.monitoringBackendInterface.clear();
    for (const auto &receiver : receivers.receivers) {
        if (!receiver.enabled)
            continue;
        if (receiver.role == "remote" && config.remoteDeviceClientIp.isEmpty()) {
            config.remoteDeviceClientIp = receiver.ip;
            config.remoteDeviceInterface = receiver.directInterface;
        } else if (receiver.role == "backend" && config.monitoringBackendClientIp.isEmpty()) {
            config.monitoringBackendClientIp = receiver.ip;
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
    m_network->captureNetSlotFromUi(useB);
    return {};
}
