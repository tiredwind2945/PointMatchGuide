#include "channelconfigcontroller.h"

#include "ui/context/projectuicontext.h"
#include "networkconfigcontroller.h"
#include "store/facade/dbmanager.h"
#include "platform/network/common/iec61850dualnetworkpolicy.h"
#include "platform/network/common/iec61850networkvalidation.h"
#include "platform/network/common/iec61850timesyncconfig.h"
#include "ui/components/network/iec61850networkconfigwidget.h"
#include "ui/pages/network/iec61850receiverconfigwidget.h"
#include "platform/network/common/networkinterfacequery.h"
#include "ui/helpers/simuuihelper.h"

#include <QMessageBox>
#include <QSqlDatabase>
#include <QComboBox>
#include <QLineEdit>
#include <QHostAddress>
#include <QStringList>
#include <QTimer>
#include <QSignalBlocker>
#include <QDebug>

ChannelConfigController::ChannelConfigController(const ChannelConfigView &view,
                                                 QWidget *window,
                                                 ProjectUiContext *projectContext,
                                                 NetworkConfigController *network)
    : m_view(view)
    , m_window(window)
    , m_projectContext(projectContext)
    , m_network(network)
{
    Q_ASSERT(m_projectContext);
    auto *editor = m_view.w_61850_receiver_config;
    editor->setInterfaces(NetworkInterfaceQuery::physicalInterfaceNames());
    auto *iedNetwork = m_view.w_61850_network_config;
    // 主工程统一走接收方回程路由方案，不修改默认网关；独立工具仍展示网关。
    iedNetwork->setGatewayVisible(false);
    const auto syncReceiverNetworkContext = [this, iedNetwork, editor]() {
        NetConfigPair networkA = m_network->netSlotA();
        NetConfigPair networkB = m_network->netSlotB();
        (iedNetwork->useBNetwork() ? networkB : networkA).netcard =
            iedNetwork->fields().netcard;
        editor->setNetworkContext(iedNetwork->useBNetwork(),
            iedNetwork->dualNetworkEnabled(), networkA.netcard, networkB.netcard);
    };
    connect(iedNetwork, &Iec61850NetworkConfigWidget::networkCardSelectionChanged,
            this, [syncReceiverNetworkContext](const QString &) {
        syncReceiverNetworkContext();
    });
    connect(iedNetwork, &Iec61850NetworkConfigWidget::networkSideChanged,
            this, [syncReceiverNetworkContext](bool) { syncReceiverNetworkContext(); });
    connect(iedNetwork, &Iec61850NetworkConfigWidget::dualNetworkChanged,
            this, [syncReceiverNetworkContext](bool) { syncReceiverNetworkContext(); });
    syncReceiverNetworkContext();
    connect(m_view.w_61850_network_config,
            &Iec61850NetworkConfigWidget::refreshNetworkCardsRequested,
            this, [this]() {
        this->m_view.w_61850_receiver_config->setInterfaces(
            NetworkInterfaceQuery::physicalInterfaceNames());
    });
}
// 计算 IPv4 网络号（ip & mask），用于校验本机 IP 是否属于所选网卡的网段
static quint32 calcNetworkAddr(const QString &ip, const QString &mask)
{
    bool ipOk = false, maskOk = false;
    const quint32 ipVal   = QHostAddress(ip).toIPv4Address(&ipOk);
    const quint32 maskVal = QHostAddress(mask).toIPv4Address(&maskOk);
    return (ipOk && maskOk) ? (ipVal & maskVal) : 0;
}

/// Client 角色按 MMS 对端源 IP 识别。地址是可选项；未配置或未匹配的连接仍可
/// 接收报告，但界面会显示为“未识别”。填写时必须为合法且不重复的 IPv4 地址。
static QString validateClientReportConfig(const Protocol61850Config &config)
{
    return Iec61850NetworkValidation::validateClientReceivers(
        config.remoteDeviceClientIp, config.monitoringBackendClientIp);
}

QString ChannelConfigController::refreshClientReceiverValidation()
{
    auto *network = m_view.w_61850_network_config;
    m_network->captureNetSlotFromUi(network->useBNetwork());
    m_view.w_61850_receiver_config->setNetworkContext(network->useBNetwork(),
        network->dualNetworkEnabled(), m_network->netSlotA().netcard,
        m_network->netSlotB().netcard);
    return m_view.w_61850_receiver_config->validateConfiguration();
}

void ChannelConfigController::loadIec104ConfigToUi(int projectId)
{
    const Iec104Config cfg = DBManager::instance().loadIec104Config(projectId);

    // 设置网卡（先断开信号避免触发刷新）
    const bool savedNetcardAvailable =
        m_network->selectNetcard(m_view.cmb_104_netcard, cfg.netcard);

    // 保存的网卡在当前机器不存在时，不得把它的地址静默挂到另一张网卡上。
    // 远端协议参数仍可回填，本机网络必须由用户重新选择确认。
    m_view.le_104_ip->setText(savedNetcardAvailable ? cfg.ip : QString());
    m_view.le_104_mask->setText(savedNetcardAvailable ? cfg.mask : QString());
    m_view.le_104_gateway->setText(savedNetcardAvailable ? cfg.gateway : QString());
    m_view.le_104_remote_ip->setText(cfg.remoteIp);
    m_view.le_104_remote_port->setText(QString::number(cfg.remotePort));
    m_view.le_104_asdu->setText(QString::number(cfg.asdu));
    m_view.le_104_timeout->setText(QString::number(cfg.timeout));
    m_view.cmb_104_sco_format->setCurrentIndex(cfg.scoFormat == 1 ? 1 : 0);

    // 通道无本机配置数据 → 自动回填所选网卡的真实参数
    if (!m_network->has104LocalNetData())
        m_network->fillNetcardInfo(m_view.cmb_104_netcard->currentText(),
                        m_view.le_104_ip, m_view.le_104_mask, m_view.le_104_gateway);

    // 刷新网卡状态（不触发 slot_104_netcard_changed，避免覆盖已从DB加载的ip/mask/gateway）
    if (savedNetcardAvailable)
        m_network->refreshChannelStatus(0, cfg.netcard);
}

void ChannelConfigController::loadProtocol61850ConfigToUI(int projectId)
{
    auto *networkWidget = m_view.w_61850_network_config;
    Protocol61850Config cfg = DBManager::instance().loadProtocol61850Config(projectId);

    // 协议级配置（版本/端口/GOOSE/SV）保存到成员变量，供高级配置弹窗读取
    m_61850Version       = cfg.version;
    m_61850MmsPort       = cfg.mmsPort;
    m_61850GooseEnabled  = cfg.gooseEnabled;
    m_61850SvEnabled     = cfg.svEnabled;
    m_61850RemoteDeviceClientIp = cfg.remoteDeviceClientIp;
    m_61850MonitoringBackendClientIp = cfg.monitoringBackendClientIp;
    m_61850RemoteDeviceInterface = cfg.remoteDeviceInterface;
    m_61850MonitoringBackendInterface = cfg.monitoringBackendInterface;
    m_61850ReceiverNetworkJson = cfg.receiverNetworkJson;
    Iec61850ReceiverConfig receivers = Iec61850ReceiverConfigPolicy::defaults();
    const bool valid = cfg.receiverNetworkJson.isEmpty()
        || Iec61850ReceiverConfigPolicy::decode(cfg.receiverNetworkJson, &receivers);
    m_view.w_61850_receiver_config->setEnabled(valid);
    if (!valid) {
        QMessageBox::warning(m_window, QStringLiteral("接收方配置"),
            QStringLiteral("接收方配置格式损坏，已禁止编辑，避免覆盖原配置。"));
    }
    networkWidget->setDualNetworkEnabled(cfg.dualNetworkEnabled);

// 恢复上次保存的 A/B 网选择（阻止信号，避免表格重建前触发刷新）
    // B 网是双网配置的第二个编辑页；物理网卡数量和 A/B 网卡重复在保存时校验。
    // 保存的单网 B 配置视为旧数据，退回 A 网并落库修正。
    const bool useB = (cfg.netType == "B")
        && cfg.dualNetworkEnabled;
    if (cfg.netType == "B" && !useB) {
        cfg.netType = "A";
        DBManager::instance().saveProtocol61850Config(projectId, cfg);
    }
    networkWidget->setUseBNetwork(useB);

    // 填充 A/B 网各自的本机网卡与本机 IP 配置，并应用当前网络的字段
    const NetConfigPair slotA{ cfg.netcard, cfg.localIp, cfg.localMask, cfg.localGateway };
    const NetConfigPair slotB{ cfg.netcardB, cfg.localIpB, cfg.localMaskB, cfg.localGatewayB };
    m_network->setNetSlots(slotA, slotB);
    m_network->applyNetSlotToUi(networkWidget->useBNetwork());
    // 无本机配置数据 → 自动回填当前所选网卡的真实参数
    if (!m_network->has61850LocalNetData())
    {
        const NetConfigPair current =
            m_network->netcardConfig(networkWidget->fields().netcard);
        networkWidget->setFields(
            {current.netcard, current.ip, current.mask, current.gateway});
    }
    // IED 表格（提示标签与行过滤由 refreshIedIpColumn 按当前网络统一处理）
    // 轻量读取 IED 名称与 A/B 网 IP（不加载点表）
    const QVector<QVariantMap> iedRows = DBManager::instance().loadIeds();
    QVector<Iec61850IedAddressRow> widgetRows;
    widgetRows.reserve(iedRows.size());
    for (const QVariantMap &ied : iedRows) {
        const QString iedName = ied["name"].toString();
        bool checked;
        if (cfg.selectedIeds.isEmpty())
            checked = true;   // 无配置 → 默认全选
        else if (cfg.selectedIeds.size() == 1
                 && cfg.selectedIeds.first()
                    == Iec61850DualNetworkPolicy::noIedSelectedSentinel())
            checked = false;  // 显式全不选（空选择哨兵）
        else
            checked = cfg.selectedIeds.contains(iedName);
        widgetRows.append({iedName, ied["ip"].toString(),
                           ied["ip_b"].toString(), checked});
    }
    networkWidget->setIedRows(widgetRows);

    // 按当前选中网络刷新 IP 列并过滤行
    m_network->refreshIedIpColumn();
    // 左侧配置全部回填后再刷新右侧，避免上个工程或 JSON 内的网卡快照成为来源。
    auto *editor = m_view.w_61850_receiver_config;
    editor->setConfiguration(valid ? receivers : Iec61850ReceiverConfig{});
    editor->setNetworkContext(networkWidget->useBNetwork(), cfg.dualNetworkEnabled,
                              cfg.netcard, cfg.netcardB);
    editor->setTimeSyncConfiguration({
        Iec61850TimeSyncConfigPolicy::isEnabledMode(cfg.timeSync),
        cfg.sntpServer, cfg.sntpInterface});
}

bool ChannelConfigController::validateInput(QLineEdit *le, const QString &label)
{
    if (le->text().trimmed().isEmpty()) {
        le->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(m_window, "保存配置", QString("%1 不能为空！").arg(label));
        le->setFocus();
        return false;
    }
    if (!le->hasAcceptableInput()) {
        le->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(m_window, "保存配置", QString("%1 格式不合法！").arg(label));
        le->setFocus();
        return false;
    }
    return true;
}

QString ChannelConfigController::saveSection104(int projectId)
{
    if (m_view.cmb_104_netcard->currentText().trimmed().isEmpty()) {
        QMessageBox::warning(m_window, "保存配置", "请先选择网卡！");
        return "网卡未选择";
    }
    if (!validateInput(m_view.le_104_ip, "本机IP地址")) return "本机IP地址未填写或非法";
    if (!validateInput(m_view.le_104_mask, "子网掩码")) return "子网掩码未填写或非法";
    if (!validateInput(m_view.le_104_remote_ip, "远动IP地址")) return "远动IP地址未填写或非法";
    if (!validateInput(m_view.le_104_remote_port, "远动端口号")) return "远动端口号未填写或非法";
    if (!validateInput(m_view.le_104_asdu, "ASDU地址")) return "ASDU地址未填写或非法";
    if (!validateInput(m_view.le_104_timeout, "超时时间")) return "超时时间未填写或非法";
    // gateway非空时校验合法性
    if (!m_view.le_104_gateway->text().trimmed().isEmpty() && !m_view.le_104_gateway->hasAcceptableInput()) {
        m_view.le_104_gateway->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(m_window, "保存配置", "网关地址格式不合法！");
        m_view.le_104_gateway->setFocus();
        return "网关地址格式不合法";
    }

    Iec104Config cfg104;
    cfg104.netcard    = m_view.cmb_104_netcard->currentText();
    cfg104.ip         = m_view.le_104_ip->text().trimmed();
    cfg104.mask       = m_view.le_104_mask->text().trimmed();
    cfg104.gateway    = m_view.le_104_gateway->text().trimmed();
    cfg104.remoteIp   = m_view.le_104_remote_ip->text().trimmed();
    cfg104.remotePort = m_view.le_104_remote_port->text().trimmed().toInt();
    cfg104.asdu       = m_view.le_104_asdu->text().trimmed().toInt();
    cfg104.timeout    = m_view.le_104_timeout->text().trimmed().toInt();
    cfg104.scoFormat  = m_view.cmb_104_sco_format->currentIndex() == 1 ? 1 : 0;
    if (!DBManager::instance().saveIec104Config(projectId, cfg104))
        return "数据库写入失败";
    return {};
}

QString ChannelConfigController::saveSection61850(int projectId)
{
    // 两个保存入口独立：接收方草稿不能阻止 IED 网络配置保存。
    auto *networkWidget = m_view.w_61850_network_config;
    // 先固化当前编辑侧，再对真正要保存的完整 A/B 快照统一校验；否则停留在
    // A 网保存时，B 网中的非法掩码、网络地址等会被静默写库，直到启动才失败。
    m_network->captureNetSlotFromUi(networkWidget->useBNetwork());
    const NetConfigPair slotA = m_network->netSlotA();
    const NetConfigPair slotB = m_network->netSlotB();
    const Iec61850NetworkSettings networkA{
        slotA.netcard, slotA.ip, slotA.mask, slotA.gateway};
    const Iec61850NetworkSettings networkB{
        slotB.netcard, slotB.ip, slotB.mask, slotB.gateway};
    const bool dualNetwork = networkWidget->dualNetworkEnabled();
    const QString inputError = dualNetwork
        ? Iec61850NetworkValidation::validateDualNetwork(networkA, networkB)
        : Iec61850NetworkValidation::validate(
              networkWidget->useBNetwork() ? networkB : networkA);
    if (!inputError.isEmpty()) {
        QMessageBox::warning(m_window, "保存配置", inputError);
        return inputError;
    }

    // 双网时同时核对 A/B 两侧真实网段，一次提示完整差异，避免只检查当前页。
    QStringList mismatchedLegs;
    const auto checkRealSubnet = [&mismatchedLegs](
        const QString &leg, const Iec61850NetworkSettings &settings) {
        const NetworkInterfaceInfo nci =
            NetworkInterfaceQuery::find(settings.netcard);
        if (nci.valid && calcNetworkAddr(settings.ip, settings.mask)
                != calcNetworkAddr(nci.ip, nci.netmask)) {
            mismatchedLegs.append(QStringLiteral("%1网（%2）")
                                      .arg(leg, settings.netcard));
        }
    };
    if (dualNetwork) {
        checkRealSubnet(QStringLiteral("A"), networkA);
        checkRealSubnet(QStringLiteral("B"), networkB);
    } else {
        checkRealSubnet(networkWidget->useBNetwork() ? QStringLiteral("B")
                                                      : QStringLiteral("A"),
                        networkWidget->useBNetwork() ? networkB : networkA);
    }
    if (!mismatchedLegs.isEmpty()) {
        const QMessageBox::StandardButton ret = QMessageBox::warning(
            m_window, "保存配置",
            QStringLiteral("以下本机 IP 不在所选网卡的当前真实网段内：\n%1\n\n"
                           "继续保存将在启动时重新应用网络，是否仍要保存？")
                .arg(mismatchedLegs.join('\n')),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ret != QMessageBox::Yes)
            return "本机 IP 与网卡网段不匹配";
    }

    // 保存协议级配置（A/B 网卡、本机 IP、IED 选择和协议参数）。
    Protocol61850Config protoCfg = DBManager::instance().loadProtocol61850Config(projectId);
    protoCfg.netcard    = slotA.netcard;
    protoCfg.localIp    = slotA.ip;
    protoCfg.localMask  = slotA.mask;
    protoCfg.localGateway = slotA.gateway;
    protoCfg.netcardB   = slotB.netcard;
    protoCfg.localIpB   = slotB.ip;
    protoCfg.localMaskB = slotB.mask;
    protoCfg.localGatewayB = slotB.gateway;
    m_view.w_61850_receiver_config->setNetworkContext(networkWidget->useBNetwork(),
        networkWidget->dualNetworkEnabled(), protoCfg.netcard, protoCfg.netcardB);
    // SCD 由工程导入流程统一管理，网络配置页不再维护文件路径副本。
    protoCfg.scdFile    = m_projectContext->scdFile();
    protoCfg.version    = m_61850Version;
    protoCfg.mmsPort    = m_61850MmsPort;
    protoCfg.gooseEnabled = m_61850GooseEnabled;
    protoCfg.svEnabled    = m_61850SvEnabled;
    protoCfg.remoteDeviceClientIp = m_61850RemoteDeviceClientIp;
    protoCfg.monitoringBackendClientIp = m_61850MonitoringBackendClientIp;
    protoCfg.remoteDeviceInterface = m_61850RemoteDeviceInterface;
    protoCfg.monitoringBackendInterface = m_61850MonitoringBackendInterface;
    const QString clientConfigError = validateClientReportConfig(protoCfg);
    if (!clientConfigError.isEmpty()) {
        QMessageBox::warning(m_window, "61850保存配置", clientConfigError);
        return clientConfigError;
    }
    protoCfg.netType      = networkWidget->useBNetwork() ? "B" : "A";
    protoCfg.dualNetworkEnabled = networkWidget->dualNetworkEnabled();
    const QString dualNetworkError =
        Iec61850DualNetworkPolicy::validateConfig(protoCfg);
    if (!dualNetworkError.isEmpty())
        return dualNetworkError;
    {
        // 勾选是跨 A/B 网共享的 IED 属性，保存全部行的勾选（含被过滤隐藏的行）
        const QStringList selected = protoCfg.dualNetworkEnabled
            ? networkWidget->selectedIedNames()
            : networkWidget->selectedVisibleIedNames();
        protoCfg.selectedIeds = selected.isEmpty()
            ? QStringList{Iec61850DualNetworkPolicy::noIedSelectedSentinel()} : selected;
    }
    QSqlDatabase::database("project_conn").transaction();
    if (!DBManager::instance().saveProtocol61850Config(projectId, protoCfg)) {
        QSqlDatabase::database("project_conn").rollback();
        return "协议配置写入失败";
    }

    QSqlDatabase::database("project_conn").commit();
    return {};
}

QString ChannelConfigController::saveProtocol61850DialogSettings(int projectId)
{
    // 先读回已保存的协议配置，仅覆盖弹窗涉及的 4 个字段，其余（网卡/IP/SCD/IED）保持不变
    Protocol61850Config protoCfg = DBManager::instance().loadProtocol61850Config(projectId);
    protoCfg.receiverNetworkJson = m_61850ReceiverNetworkJson;
    protoCfg.version       = m_61850Version;
    protoCfg.mmsPort       = m_61850MmsPort;
    protoCfg.gooseEnabled  = m_61850GooseEnabled;
    protoCfg.svEnabled     = m_61850SvEnabled;
    protoCfg.remoteDeviceClientIp = m_61850RemoteDeviceClientIp;
    protoCfg.monitoringBackendClientIp = m_61850MonitoringBackendClientIp;
    protoCfg.remoteDeviceInterface = m_61850RemoteDeviceInterface;
    protoCfg.monitoringBackendInterface = m_61850MonitoringBackendInterface;
    const QString clientConfigError = validateClientReportConfig(protoCfg);
    if (!clientConfigError.isEmpty())
        return clientConfigError;
    // 直接落库：让弹窗"确定"立即生效，避免"取消勾选 GOOSE 未保存"导致启动时仍走 GOOSE 提权
    if (!DBManager::instance().saveProtocol61850Config(projectId, protoCfg))
        return "协议配置写入失败";
    return {};
}

QString ChannelConfigController::saveClientReceiverConfig(int projectId)
{
    const QString error = refreshClientReceiverValidation();
    if (!error.isEmpty())
        return error;
    const auto config = m_view.w_61850_receiver_config->configuration();
    const auto timeSync = m_view.w_61850_receiver_config->timeSyncConfiguration();
    auto saved = DBManager::instance().loadProtocol61850Config(projectId);
    saved.receiverNetworkJson = Iec61850ReceiverConfigPolicy::encode(config);
    saved.timeSync = Iec61850TimeSyncConfigPolicy::modeName(timeSync.enabled);
    saved.sntpServer = timeSync.serverIp;
    saved.sntpInterface = timeSync.interfaceName;
    // 保留既有协议字段的单角色摘要；全部接收方识别以列表为准。
    saved.remoteDeviceClientIp.clear();
    saved.monitoringBackendClientIp.clear();
    saved.remoteDeviceInterface.clear();
    saved.monitoringBackendInterface.clear();
    for (const auto &receiver : config.receivers) {
        if (!receiver.enabled)
            continue;
        const QString summaryIp = (saved.netType == QStringLiteral("B")
            && !saved.dualNetworkEnabled) ? receiver.ipB : receiver.ip;
        if (receiver.role == "remote" && saved.remoteDeviceClientIp.isEmpty()) {
            saved.remoteDeviceClientIp = summaryIp;
            saved.remoteDeviceInterface = receiver.directInterface;
        } else if (receiver.role == "backend" && saved.monitoringBackendClientIp.isEmpty()) {
            saved.monitoringBackendClientIp = summaryIp;
            saved.monitoringBackendInterface = receiver.directInterface;
        }
    }
    if (!DBManager::instance().saveProtocol61850Config(projectId, saved))
        return QStringLiteral("协议配置写入失败");
    // 数据库成功后才提交内存快照，避免失败的草稿被后续高级设置保存带入。
    m_61850ReceiverNetworkJson = saved.receiverNetworkJson;
    m_61850RemoteDeviceClientIp = saved.remoteDeviceClientIp;
    m_61850MonitoringBackendClientIp = saved.monitoringBackendClientIp;
    m_61850RemoteDeviceInterface = saved.remoteDeviceInterface;
    m_61850MonitoringBackendInterface = saved.monitoringBackendInterface;
    return {};
}
