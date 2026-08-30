#include "channelconfigcontroller.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "networkconfigcontroller.h"
#include "dbmanager.h"
#include "core/iec61850dualnetworkpolicy.h"
#include "core/iec61850networkvalidation.h"
#include "core/linuxdirectlinkroutepolicy.h"
#include "custom_widgets/iec61850networkconfigwidget.h"
#include "include/networkhelper.h"
#include "ui/simuuihelper.h"

#include <QMessageBox>
#include <QSqlDatabase>
#include <QComboBox>
#include <QLineEdit>
#include <QHostAddress>
#include <QStringList>
#include <QTimer>
#include <QSignalBlocker>
#include <QDebug>

ChannelConfigController::ChannelConfigController(Ui::MainWindow *ui, MainWindow *window,
                                                 NetworkConfigController *network)
    : ui(ui)
    , m_window(window)
    , m_network(network)
{
    // 保留用户原始输入并即时提示，避免校验器静默丢弃非法粘贴或接受中间态。
    for (QLineEdit *edit : {ui->le_61850_remote_device_client_ip,
                            ui->le_61850_monitoring_backend_client_ip}) {
        connect(edit, &QLineEdit::textChanged, this,
                [this]() { refreshClientReceiverValidation(); });
    }
    connect(ui->chk_61850_linux_direct_link, &QCheckBox::toggled, this,
            [this]() { refreshClientReceiverValidation(); });
    refreshClientReceiverValidation();
    const QStringList interfaces = WISCOM::NETWORK::getPhysicalNetworkCardsWithIp();
    ui->cmb_61850_monitoring_backend_interface->addItem(QString());
    ui->cmb_61850_monitoring_backend_interface->addItems(interfaces);
    connect(ui->w_61850_network_config,
            &Iec61850NetworkConfigWidget::refreshNetworkCardsRequested,
            this, [this]() {
        // 等网络控件完成重新枚举/网侧恢复，再同步接收端网卡显示。
        QTimer::singleShot(0, this, [this]() {
            auto *combo = this->ui->cmb_61850_monitoring_backend_interface;
            const QString previous = combo->currentText();
            const QSignalBlocker blocker(combo);
            combo->clear();
            combo->addItem(QString());
            combo->addItems(WISCOM::NETWORK::getPhysicalNetworkCards());
            combo->setCurrentIndex(qMax(0, combo->findText(previous)));
            refreshRemoteDeviceInterfaceDisplay();
        });
    });
    connect(ui->w_61850_network_config, &Iec61850NetworkConfigWidget::networkCardChanged,
            this, [this](const QString &) { refreshRemoteDeviceInterfaceDisplay(); });
    connect(ui->w_61850_network_config, &Iec61850NetworkConfigWidget::networkSideChanged,
            this, [this](bool) {
        // 切网时由 NetworkConfigController 先恢复目标侧输入，再刷新此展示。
        QTimer::singleShot(0, this, [this]() { refreshRemoteDeviceInterfaceDisplay(); });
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

bool ChannelConfigController::clientReceiverAddressesRequired() const
{
#ifdef Q_OS_LINUX
    return ui->chk_61850_linux_direct_link->isChecked();
#else
    return false;
#endif
}

QString ChannelConfigController::refreshClientReceiverValidation()
{
    auto *remote = ui->le_61850_remote_device_client_ip;
    auto *backend = ui->le_61850_monitoring_backend_client_ip;
    const bool required = clientReceiverAddressesRequired();
    QString remoteError = Iec61850NetworkValidation::validateClientAddress(
        remote->text(), QStringLiteral("远动机 Client 源 IP"), required);
    QString backendError = Iec61850NetworkValidation::validateClientAddress(
        backend->text(), QStringLiteral("监控后台 Client 源 IP"), required);
    const QString error = Iec61850NetworkValidation::validateClientReceivers(
        remote->text(), backend->text(), required);
    // 两个单值都合法时，组合错误表示重复地址，两个输入框同时标红。
    if (remoteError.isEmpty() && backendError.isEmpty() && !error.isEmpty()) {
        remoteError = error;
        backendError = error;
    }
    const auto showError = [](QLineEdit *edit, const QString &message) {
        edit->setStyleSheet(message.isEmpty() ? QString() : QStringLiteral("border: 1px solid red;"));
        edit->setToolTip(message);
    };
    showError(remote, remoteError);
    showError(backend, backendError);
    ui->lbl_61850_receiver_validation_error->setText(error);
    ui->lbl_61850_receiver_validation_error->setVisible(!error.isEmpty());
    return error;
}

void ChannelConfigController::saveCurrentChannel104Config(int projectId, int channelIndex)
{
    // 通道从未配置（关键字段全空）→ 不落库，避免空值覆盖已保存配置
    const QString netcard  = ui->cmb_104_netcard->currentText().trimmed();
    const QString ip       = ui->le_104_ip->text().trimmed();
    const QString mask     = ui->le_104_mask->text().trimmed();
    const QString gateway  = ui->le_104_gateway->text().trimmed();
    const QString remoteIp = ui->le_104_remote_ip->text().trimmed();
    const int remotePort   = ui->le_104_remote_port->text().trimmed().toInt();
    const int asdu         = ui->le_104_asdu->text().trimmed().toInt();
    const int timeout      = ui->le_104_timeout->text().trimmed().toInt();
    if (ip.isEmpty() && mask.isEmpty() && remoteIp.isEmpty()
        && remotePort <= 0 && asdu <= 0 && timeout <= 0)
        return;
    // 中间态非法值（如未输完的 IP、越界端口）不入库，保留上次有效配置
    if (!isValidInput(ui->le_104_ip) || !isValidInput(ui->le_104_mask)
        || !isValidInput(ui->le_104_gateway) || !isValidInput(ui->le_104_remote_ip)
        || !isValidInput(ui->le_104_remote_port) || !isValidInput(ui->le_104_asdu)
        || !isValidInput(ui->le_104_timeout))
        return;

    Channel104Config cfg;
    cfg.netcard    = netcard;
    cfg.ip         = ip;
    cfg.mask       = mask;
    cfg.gateway    = gateway;
    cfg.remoteIp   = remoteIp;
    cfg.remotePort = remotePort > 0 ? remotePort : 2404;
    cfg.asdu       = asdu > 0 ? asdu : 1;
    cfg.timeout    = (timeout > 0) ? timeout : 3000;
    cfg.scoFormat  = ui->cmb_104_sco_format->currentIndex() == 1 ? 1 : 0;
    DBManager::instance().saveChannel104Config(projectId, channelIndex + 1, cfg);
}

void ChannelConfigController::loadChannel104ConfigToUI(int projectId, int channelIndex)
{
    Channel104Config cfg = DBManager::instance().loadChannel104Config(projectId, channelIndex + 1);

    // 设置网卡（先断开信号避免触发刷新）
    m_network->selectNetcard(ui->cmb_104_netcard, cfg.netcard);

    ui->le_104_ip->setText(cfg.ip);
    ui->le_104_mask->setText(cfg.mask);
    ui->le_104_gateway->setText(cfg.gateway);
    ui->le_104_remote_ip->setText(cfg.remoteIp);
    ui->le_104_remote_port->setText(QString::number(cfg.remotePort));
    ui->le_104_asdu->setText(QString::number(cfg.asdu));
    ui->le_104_timeout->setText(QString::number(cfg.timeout));
    ui->cmb_104_sco_format->setCurrentIndex(cfg.scoFormat == 1 ? 1 : 0);

    // 通道无本机配置数据 → 自动回填所选网卡的真实参数
    if (!m_network->has104LocalNetData())
        m_network->fillNetcardInfo(ui->cmb_104_netcard->currentText(),
                        ui->le_104_ip, ui->le_104_mask, ui->le_104_gateway);

    // 刷新网卡状态（不触发 slot_104_netcard_changed，避免覆盖已从DB加载的ip/mask/gateway）
    if (!cfg.netcard.isEmpty())
        m_network->refreshChannelStatus(0, cfg.netcard);
}

void ChannelConfigController::loadProtocol61850ConfigToUI(int projectId)
{
    auto *networkWidget = ui->w_61850_network_config;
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
    ui->le_61850_remote_device_client_ip->setText(cfg.remoteDeviceClientIp);
    ui->le_61850_monitoring_backend_client_ip->setText(cfg.monitoringBackendClientIp);
    m_network->selectNetcard(ui->cmb_61850_monitoring_backend_interface,
                             cfg.monitoringBackendInterface);
    networkWidget->setDualNetworkEnabled(cfg.dualNetworkEnabled);

// 恢复上次保存的 A/B 网选择（阻止信号，避免表格重建前触发刷新）
    // 只有一张网卡或未启用双网时 B 网不可用：B 网只能作为双网的第二侧存在，
    // 保存的单网 B 配置视为旧数据，退回 A 网并落库修正。
    const bool useB = (cfg.netType == "B")
        && (WISCOM::NETWORK::getPhysicalNetworkCards().size() >= 2)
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
    refreshRemoteDeviceInterfaceDisplay();
}

void ChannelConfigController::refreshRemoteDeviceInterfaceDisplay()
{
    const QString interfaceName = ui->w_61850_network_config->fields().netcard.trimmed();
    m_61850RemoteDeviceInterface = interfaceName;
    ui->lbl_61850_remote_device_interface_value->setText(
        interfaceName.isEmpty() ? QStringLiteral("未选择") : interfaceName);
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

bool ChannelConfigController::isValidInput(QLineEdit *le) const
{
    // 空字段视为未填写（由"从未配置"守卫处理），非空时必须通过输入校验器
    return le->text().trimmed().isEmpty() || le->hasAcceptableInput();
}

QString ChannelConfigController::saveSection104(int projectId, int channelIndex)
{
    if (ui->cmb_104_netcard->currentText().trimmed().isEmpty()) {
        QMessageBox::warning(m_window, "保存配置", "请先选择网卡！");
        return "网卡未选择";
    }
    if (!validateInput(ui->le_104_ip, "本机IP地址")) return "本机IP地址未填写或非法";
    if (!validateInput(ui->le_104_mask, "子网掩码")) return "子网掩码未填写或非法";
    if (!validateInput(ui->le_104_remote_ip, "远动IP地址")) return "远动IP地址未填写或非法";
    if (!validateInput(ui->le_104_remote_port, "远动端口号")) return "远动端口号未填写或非法";
    if (!validateInput(ui->le_104_asdu, "ASDU地址")) return "ASDU地址未填写或非法";
    if (!validateInput(ui->le_104_timeout, "超时时间")) return "超时时间未填写或非法";
    // gateway非空时校验合法性
    if (!ui->le_104_gateway->text().trimmed().isEmpty() && !ui->le_104_gateway->hasAcceptableInput()) {
        ui->le_104_gateway->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(m_window, "保存配置", "网关地址格式不合法！");
        ui->le_104_gateway->setFocus();
        return "网关地址格式不合法";
    }

    Channel104Config cfg104;
    cfg104.netcard    = ui->cmb_104_netcard->currentText();
    cfg104.ip         = ui->le_104_ip->text().trimmed();
    cfg104.mask       = ui->le_104_mask->text().trimmed();
    cfg104.gateway    = ui->le_104_gateway->text().trimmed();
    cfg104.remoteIp   = ui->le_104_remote_ip->text().trimmed();
    cfg104.remotePort = ui->le_104_remote_port->text().trimmed().toInt();
    cfg104.asdu       = ui->le_104_asdu->text().trimmed().toInt();
    cfg104.timeout    = ui->le_104_timeout->text().trimmed().toInt();
    cfg104.scoFormat  = ui->cmb_104_sco_format->currentIndex() == 1 ? 1 : 0;
    if (!DBManager::instance().saveChannel104Config(projectId, channelIndex + 1, cfg104))
        return "数据库写入失败";
    return {};
}

QString ChannelConfigController::saveSection61850(int projectId)
{
    const QString clientReceiverError = syncClientReceiverConfigFromUi();
    if (!clientReceiverError.isEmpty()) {
        QMessageBox::warning(m_window, "61850保存配置", clientReceiverError);
        return clientReceiverError;
    }
    auto *networkWidget = ui->w_61850_network_config;
const Iec61850NetworkSettings fields = networkWidget->fields();
    const QString inputError = Iec61850NetworkValidation::validate(
        {fields.netcard, fields.ip, fields.mask, fields.gateway});
    if (!inputError.isEmpty()) {
        QMessageBox::warning(m_window, "保存配置", inputError);
        return inputError;
    }
    // 双网冗余要求 A/B 网各用一张网卡：仅在 B 网激活保存时校验两者网卡不能相同
    if (networkWidget->useBNetwork()) {
        const QString aCard = m_network->netSlotA().netcard;
        const QString bCard = fields.netcard;
        if (!aCard.isEmpty() && !bCard.isEmpty() && aCard == bCard) {
            QMessageBox::warning(m_window, "保存配置", "A 网与 B 网网卡不能相同，请为 B 网选择另一张网卡。");
            return "A/B 网网卡相同";
        }
    }

    // 本机 IP 应属于所选网卡的真实网段（网卡能获取到 IP 时校验）
    {
        const QString netcard = fields.netcard;
        const WISCOM::NETWORK::NetcardInfo nci = WISCOM::NETWORK::getNetcardInfoByName(netcard);
        const QString ip = fields.ip;
        const QString mask = fields.mask;
        if (nci.valid && calcNetworkAddr(ip, mask) != calcNetworkAddr(nci.ip, nci.netmask)) {
            QMessageBox::StandardButton ret = QMessageBox::warning(m_window, "保存配置",
                "本机 IP 不在所选网卡的真实网段内，继续保存将需要重新设置网卡 IP。\n\n是否仍要保存？",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return "本机 IP 与网卡网段不匹配";
        }
    }

    // 保存协议级配置（A/B 网卡、本机 IP、IED 选择和协议参数）。
    Protocol61850Config protoCfg = DBManager::instance().loadProtocol61850Config(projectId);
    // 先把当前界面值固化到当前网络槽位（未切换过的网络使用内存槽位既有值）
    m_network->captureNetSlotFromUi(networkWidget->useBNetwork());
    protoCfg.netcard    = m_network->netSlotA().netcard;
    protoCfg.localIp    = m_network->netSlotA().ip;
    protoCfg.localMask  = m_network->netSlotA().mask;
    protoCfg.localGateway = m_network->netSlotA().gateway;
    protoCfg.netcardB   = m_network->netSlotB().netcard;
    protoCfg.localIpB   = m_network->netSlotB().ip;
    protoCfg.localMaskB = m_network->netSlotB().mask;
    protoCfg.localGatewayB = m_network->netSlotB().gateway;
    // SCD 由工程导入流程统一管理，网络配置页不再维护文件路径副本。
    protoCfg.scdFile    = m_window->scdFile();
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

QString ChannelConfigController::syncClientReceiverConfigFromUi()
{
    // 校验必须先于成员更新，避免无效输入污染后续高级配置保存。
    const QString error = refreshClientReceiverValidation();
    if (!error.isEmpty())
        return error;
    m_61850RemoteDeviceClientIp = ui->le_61850_remote_device_client_ip->text().trimmed();
    m_61850MonitoringBackendClientIp =
        ui->le_61850_monitoring_backend_client_ip->text().trimmed();
    refreshRemoteDeviceInterfaceDisplay();
    m_61850MonitoringBackendInterface =
        ui->cmb_61850_monitoring_backend_interface->currentText().trimmed();

    Protocol61850Config config;
    config.remoteDeviceClientIp = m_61850RemoteDeviceClientIp;
    config.monitoringBackendClientIp = m_61850MonitoringBackendClientIp;
    return validateClientReportConfig(config);
}

QString ChannelConfigController::saveClientReceiverConfig(int projectId)
{
    const QString configError = syncClientReceiverConfigFromUi();
    if (!configError.isEmpty())
        return configError;
    if (clientReceiverAddressesRequired()) {
        // 路由输入全部通过才允许落库；实际执行失败仍由主窗口单独报告。
        const QString routeError = LinuxDirectLinkRoutePolicy::validate(
            {m_61850RemoteDeviceClientIp, m_61850RemoteDeviceInterface,
             m_61850MonitoringBackendClientIp, m_61850MonitoringBackendInterface});
        if (!routeError.isEmpty())
            return routeError;
    }
    return saveProtocol61850DialogSettings(projectId);
}
