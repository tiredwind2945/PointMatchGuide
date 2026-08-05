#include "channelconfigcontroller.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "networkconfigcontroller.h"
#include "dbmanager.h"
#include "include/network_helper.h"

#include <QMessageBox>
#include <QSqlDatabase>
#include <QComboBox>
#include <QLineEdit>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QAbstractItemView>
#include <QHeaderView>
#include <QFile>
#include <QHostAddress>
#include <QSignalBlocker>
#include <QDebug>

ChannelConfigController::ChannelConfigController(Ui::MainWindow *ui, MainWindow *window,
                                                 NetworkConfigController *network)
    : ui(ui)
    , m_window(window)
    , m_network(network)
{
}
// IED 空选择哨兵：与“未配置（默认全选）”区分，避免全不选保存后重开变回全选
static const QString NO_IED_SELECTED_SENTINEL = QStringLiteral("__NO_IED_SELECTED__");

// 计算 IPv4 网络号（ip & mask），用于校验本机 IP 是否属于所选网卡的网段
static quint32 calcNetworkAddr(const QString &ip, const QString &mask)
{
    bool ipOk = false, maskOk = false;
    const quint32 ipVal   = QHostAddress(ip).toIPv4Address(&ipOk);
    const quint32 maskVal = QHostAddress(mask).toIPv4Address(&maskOk);
    return (ipOk && maskOk) ? (ipVal & maskVal) : 0;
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

void ChannelConfigController::saveCurrentChannelBackendConfig(int projectId, int channelIndex)
{
    // 通道从未配置 → 不落库，避免空值覆盖已保存配置
    const QString netcard  = ui->cmb_backend_netcard->currentText().trimmed();
    const QString ip       = ui->le_backend_ip->text().trimmed();
    const QString mask     = ui->le_backend_mask->text().trimmed();
    const QString gateway  = ui->le_backend_gateway->text().trimmed();
    const QString remoteIp = ui->le_backend_remoteip->text().trimmed();
    const int remotePort   = ui->le_backend_remoteport->text().trimmed().toInt();
    const int timeout      = ui->le_backend_timeout->text().trimmed().toInt();
    if (ip.isEmpty() && mask.isEmpty() && remoteIp.isEmpty()
        && remotePort <= 0 && timeout <= 0)
        return;
    if (!isValidInput(ui->le_backend_ip) || !isValidInput(ui->le_backend_mask)
        || !isValidInput(ui->le_backend_gateway) || !isValidInput(ui->le_backend_remoteip)
        || !isValidInput(ui->le_backend_remoteport) || !isValidInput(ui->le_backend_timeout))
        return;

    ChannelBackendConfig cfg;
    cfg.netcard    = netcard;
    cfg.ip         = ip;
    cfg.mask       = mask;
    cfg.gateway    = gateway;
    cfg.remoteIp   = remoteIp;
    cfg.remotePort = remotePort > 0 ? remotePort : 2404;
    cfg.timeout    = (timeout > 0) ? timeout : 10;
    DBManager::instance().saveChannelBackendConfig(projectId, channelIndex + 1, cfg);
}

void ChannelConfigController::loadChannelBackendConfigToUI(int projectId, int channelIndex)
{
    ChannelBackendConfig cfg = DBManager::instance().loadChannelBackendConfig(projectId, channelIndex + 1);

    // 设置网卡（先断开信号避免触发刷新）
    m_network->selectNetcard(ui->cmb_backend_netcard, cfg.netcard);

    ui->le_backend_ip->setText(cfg.ip);
    ui->le_backend_mask->setText(cfg.mask);
    ui->le_backend_gateway->setText(cfg.gateway);
    ui->le_backend_remoteip->setText(cfg.remoteIp);
    ui->le_backend_remoteport->setText(QString::number(cfg.remotePort));
    ui->le_backend_timeout->setText(QString::number(cfg.timeout));

    // 通道无本机配置数据 → 自动回填所选网卡的真实参数
    if (!m_network->hasBackendLocalNetData())
        m_network->fillNetcardInfo(ui->cmb_backend_netcard->currentText(),
                        ui->le_backend_ip, ui->le_backend_mask, ui->le_backend_gateway);

    if (!cfg.netcard.isEmpty())
        m_network->refreshChannelStatus(1, cfg.netcard);
    else if (!m_network->backendConnected())
        m_network->updateChannelConnStatus(1, "未连接");
}

void ChannelConfigController::saveCurrentChannel61850Config(int projectId, int channelIndex)
{
    // 本机网卡/IP 由协议配置按 A/B 网管理，通道只保存远动侧配置
    const QString remoteIp  = ui->le_61850_remote_ip->text().trimmed();
    const int remotePort    = ui->le_61850_remote_port->text().trimmed().toInt();
    const int timeoutMs     = ui->le_61850_timeout->text().trimmed().toInt();
    // 通道从未配置 → 不落库，避免空值覆盖已保存配置
    if (remoteIp.isEmpty() && remotePort <= 0 && timeoutMs <= 0)
        return;
    if (!isValidInput(ui->le_61850_remote_ip) || !isValidInput(ui->le_61850_remote_port)
        || !isValidInput(ui->le_61850_timeout))
        return;

    Channel61850Config cfg;
    cfg.channelNo     = channelIndex + 1;
    cfg.remoteIp      = remoteIp;
    cfg.remotePort    = remotePort > 0 ? remotePort : 102;
    cfg.timeoutMs     = timeoutMs > 0 ? timeoutMs : 5000;
    DBManager::instance().saveChannel61850Config(projectId, cfg.channelNo, cfg);
}

void ChannelConfigController::loadChannel61850ConfigToUI(int projectId, int channelIndex)
{
    Channel61850Config ch = DBManager::instance().loadChannel61850Config(projectId, channelIndex + 1);
    // 本机网卡/IP 由协议配置按 A/B 网提供，这里只恢复远动侧配置
    ui->le_61850_remote_ip->setText(ch.remoteIp);
    ui->le_61850_remote_port->setText(QString::number(ch.remotePort));
    ui->le_61850_timeout->setText(QString::number(ch.timeoutMs));

    // 刷新网卡状态
    QString netcard = ui->cmb_61850_netcard->currentText();
    if (!netcard.isEmpty())
        m_network->refreshChannelStatus(2, netcard);
    else if (!m_network->is61850Connected())
        m_network->updateChannelConnStatus(2, "未连接");
}

void ChannelConfigController::loadProtocol61850ConfigToUI(int projectId)
{
    Protocol61850Config cfg = DBManager::instance().loadProtocol61850Config(projectId);

    // 协议级配置（版本/端口/GOOSE/SV）保存到成员变量，供高级配置弹窗读取
    m_61850Version       = cfg.version;
    m_61850MmsPort       = cfg.mmsPort;
    m_61850GooseEnabled  = cfg.gooseEnabled;
    m_61850SvEnabled     = cfg.svEnabled;

    // 恢复上次保存的 A/B 网选择（阻止信号，避免表格重建前触发刷新）
    {
        QSignalBlocker blockerA(ui->rdo_netconfig_61850_A);
        QSignalBlocker blockerB(ui->rdo_netconfig_61850_B);
        // 只有一张网卡时 B 网不可用，保存的 B 网配置退回 A 网
        const bool useB = (cfg.netType == "B")
            && (WISCOM::NETWORK::getNetworkCardsWithIp().size() >= 2);
        // 退回 A 网时把 DB 中的 net_type 一并纠正，保证仿真等下游按 A 网取值
        if (cfg.netType == "B" && !useB) {
            cfg.netType = "A";
            DBManager::instance().saveProtocol61850Config(projectId, cfg);
        }
        ui->rdo_netconfig_61850_A->setChecked(!useB);
        ui->rdo_netconfig_61850_B->setChecked(useB);
    }

    // 填充 A/B 网各自的本机网卡与本机 IP 配置，并应用当前网络的字段
    const NetConfigPair slotA{ cfg.netcard, cfg.localIp, cfg.localMask, cfg.localGateway };
    const NetConfigPair slotB{ cfg.netcardB, cfg.localIpB, cfg.localMaskB, cfg.localGatewayB };
    m_network->setNetSlots(slotA, slotB);
    m_network->applyNetSlotToUi(ui->rdo_netconfig_61850_B->isChecked());
    // 无本机配置数据 → 自动回填当前所选网卡的真实参数
    if (!m_network->has61850LocalNetData())
        m_network->fillNetcardInfo(ui->cmb_61850_netcard->currentText(),
                        ui->le_61850_ip, ui->le_61850_mask, ui->le_61850_gateway);
    m_network->refreshChannelStatus(2, ui->cmb_61850_netcard->currentText());


    // SCD 文件路径
    if (!cfg.scdFile.isEmpty() && QFile::exists(cfg.scdFile))
        ui->le_netconfig_scdfile->setText(cfg.scdFile);
    else if (!m_window->scdFile().isEmpty())
        ui->le_netconfig_scdfile->setText(m_window->scdFile());
    else
        ui->le_netconfig_scdfile->clear();

    // IED 表格（提示标签与行过滤由 refreshIedIpColumn 按当前网络统一处理）
    // 轻量读取 IED 名称与 A/B 网 IP（不加载点表）
    const QVector<QVariantMap> iedRows = DBManager::instance().loadIeds();
    const bool isB = ui->rdo_netconfig_61850_B->isChecked();
    const int iedCount = iedRows.size();

    ui->tableWidget_ied->blockSignals(true);
    ui->tableWidget_ied->setRowCount(iedCount);
    ui->tableWidget_ied->setColumnCount(3);
    // 点击任意单元格即选中整行
    ui->tableWidget_ied->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tableWidget_ied->setSelectionMode(QAbstractItemView::SingleSelection);
    ui->tableWidget_ied->setHorizontalHeaderLabels({"选择", "IED名称", "IP地址"});
    ui->tableWidget_ied->verticalHeader()->hide();
    ui->tableWidget_ied->horizontalHeader()->hide();
    for (int i = 0; i < iedCount; ++i) {
        const QString iedName = iedRows[i]["name"].toString();
        const QString ip      = isB ? iedRows[i]["ip_b"].toString() : iedRows[i]["ip"].toString();
        // 勾选列
        auto *chkItem = new QTableWidgetItem();
        chkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        bool checked;
        if (cfg.selectedIeds.isEmpty())
            checked = true;   // 无配置 → 默认全选
        else if (cfg.selectedIeds.size() == 1 && cfg.selectedIeds.first() == NO_IED_SELECTED_SENTINEL)
            checked = false;  // 显式全不选（空选择哨兵）
        else
            checked = cfg.selectedIeds.contains(iedName);
        chkItem->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        ui->tableWidget_ied->setItem(i, 0, chkItem);
        // IED 名称
        ui->tableWidget_ied->setItem(i, 1, new QTableWidgetItem(iedName));
        // IP 地址（按当前选中的 A/B 网显示）
        ui->tableWidget_ied->setItem(i, 2, new QTableWidgetItem(ip));
    }
    ui->tableWidget_ied->blockSignals(false);
    ui->tableWidget_ied->horizontalHeader()->setStretchLastSection(true);
    ui->tableWidget_ied->resizeColumnsToContents();

    for(int col = 0; col < ui->tableWidget_ied->columnCount(); ++col) {
        int width = ui->tableWidget_ied->columnWidth(col);
        ui->tableWidget_ied->setColumnWidth(col, width + 18); // 增加额外空间，避免内容被截断
    }
    
    // 按当前选中网络刷新 IP 列并过滤行
    m_network->refreshIedIpColumn();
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

QString ChannelConfigController::saveSection61850(int projectId, int channelIndex)
{
    if (!validateInput(ui->le_61850_ip, "本机IP地址")) return "本机IP地址未填写或非法";
    if (!validateInput(ui->le_61850_mask, "子网掩码")) return "子网掩码未填写或非法";
    if (!validateInput(ui->le_61850_remote_ip, "远动IP地址")) return "远动IP地址未填写或非法";
    if (!validateInput(ui->le_61850_remote_port, "远动端口号")) return "远动端口号未填写或非法";
    if (!validateInput(ui->le_61850_timeout, "超时时间")) return "超时时间未填写或非法";

    // 双网冗余要求 A/B 网各用一张网卡：仅在 B 网激活保存时校验两者网卡不能相同
    if (ui->rdo_netconfig_61850_B->isChecked()) {
        const QString aCard = m_network->netSlotA().netcard;
        const QString bCard = ui->cmb_61850_netcard->currentText();
        if (!aCard.isEmpty() && !bCard.isEmpty() && aCard == bCard) {
            QMessageBox::warning(m_window, "保存配置", "A 网与 B 网网卡不能相同，请为 B 网选择另一张网卡。");
            return "A/B 网网卡相同";
        }
    }

    // 本机 IP 应属于所选网卡的真实网段（网卡能获取到 IP 时校验）
    {
        const QString netcard = ui->cmb_61850_netcard->currentText();
        const WISCOM::NETWORK::NetcardInfo nci = WISCOM::NETWORK::getNetcardInfoByName(netcard);
        const QString ip   = ui->le_61850_ip->text().trimmed();
        const QString mask = ui->le_61850_mask->text().trimmed();
        if (nci.valid && calcNetworkAddr(ip, mask) != calcNetworkAddr(nci.ip, nci.netmask)) {
            QMessageBox::StandardButton ret = QMessageBox::warning(m_window, "保存配置",
                "本机 IP 不在所选网卡的真实网段内，继续保存将需要重新设置网卡 IP。\n\n是否仍要保存？",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return "本机 IP 与网卡网段不匹配";
        }
    }

    QSqlDatabase::database("project_conn").transaction();

    // 通道只保存远动侧配置（本机网卡/IP 由协议配置按 A/B 网管理）
    Channel61850Config cfg;
    cfg.channelNo     = channelIndex + 1;
    cfg.remoteIp      = ui->le_61850_remote_ip->text().trimmed();
    cfg.remotePort    = ui->le_61850_remote_port->text().trimmed().toInt();
    cfg.timeoutMs     = ui->le_61850_timeout->text().trimmed().toInt();
    if (!DBManager::instance().saveChannel61850Config(projectId, cfg.channelNo, cfg)) {
        QSqlDatabase::database("project_conn").rollback();
        return "数据库写入失败";
    }

    // 保存协议级配置（A/B 网卡+本机IP、SCD文件、IED选择、版本/端口/GOOSE/SV）
    Protocol61850Config protoCfg;
    // 先把当前界面值固化到当前网络槽位（未切换过的网络使用内存槽位既有值）
    m_network->captureNetSlotFromUi(ui->rdo_netconfig_61850_B->isChecked());
    protoCfg.netcard    = m_network->netSlotA().netcard;
    protoCfg.localIp    = m_network->netSlotA().ip;
    protoCfg.localMask  = m_network->netSlotA().mask;
    protoCfg.localGateway = m_network->netSlotA().gateway;
    protoCfg.netcardB   = m_network->netSlotB().netcard;
    protoCfg.localIpB   = m_network->netSlotB().ip;
    protoCfg.localMaskB = m_network->netSlotB().mask;
    protoCfg.localGatewayB = m_network->netSlotB().gateway;
    protoCfg.scdFile    = ui->le_netconfig_scdfile->text().trimmed();
    protoCfg.version    = m_61850Version;
    protoCfg.mmsPort    = m_61850MmsPort;
    protoCfg.gooseEnabled = m_61850GooseEnabled;
    protoCfg.svEnabled    = m_61850SvEnabled;
    protoCfg.netType      = ui->rdo_netconfig_61850_B->isChecked() ? "B" : "A";
    {
        // 勾选是跨 A/B 网共享的 IED 属性，保存全部行的勾选（含被过滤隐藏的行）
        QStringList selected;
        for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
            auto *chkItem = ui->tableWidget_ied->item(r, 0);
            auto *nameItem = ui->tableWidget_ied->item(r, 1);
            if (chkItem && chkItem->checkState() == Qt::Checked && nameItem)
                selected << nameItem->text();
        }
        protoCfg.selectedIeds = selected.isEmpty()
            ? QStringList{NO_IED_SELECTED_SENTINEL} : selected;
    }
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

    // 直接落库：让弹窗"确定"立即生效，避免"取消勾选 GOOSE 未保存"导致启动时仍走 GOOSE 提权
    if (!DBManager::instance().saveProtocol61850Config(projectId, protoCfg))
        return "协议配置写入失败";
    return {};
}

QString ChannelConfigController::saveSectionBackend(int projectId, int channelIndex)
{
    if (!validateInput(ui->le_backend_ip, "本机IP地址")) return "本机IP地址未填写或非法";
    if (!validateInput(ui->le_backend_mask, "子网掩码")) return "子网掩码未填写或非法";
    if (!validateInput(ui->le_backend_remoteip, "后台IP地址")) return "后台IP地址未填写或非法";
    if (!validateInput(ui->le_backend_remoteport, "后台端口号")) return "后台端口号未填写或非法";
    if (!validateInput(ui->le_backend_timeout, "超时时间")) return "超时时间未填写或非法";
    // 网关可空：非空时校验合法性
    if (!ui->le_backend_gateway->text().trimmed().isEmpty() && !ui->le_backend_gateway->hasAcceptableInput()) {
        ui->le_backend_gateway->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(m_window, "保存配置", "网关地址格式不合法！");
        ui->le_backend_gateway->setFocus();
        return "网关地址格式不合法";
    }

    ChannelBackendConfig cfg;
    cfg.netcard    = ui->cmb_backend_netcard->currentText();
    cfg.ip         = ui->le_backend_ip->text().trimmed();
    cfg.mask       = ui->le_backend_mask->text().trimmed();
    cfg.gateway    = ui->le_backend_gateway->text().trimmed();
    cfg.remoteIp   = ui->le_backend_remoteip->text().trimmed();
    cfg.remotePort = ui->le_backend_remoteport->text().trimmed().toInt();
    cfg.timeout    = ui->le_backend_timeout->text().trimmed().toInt();
    if (!DBManager::instance().saveChannelBackendConfig(projectId, channelIndex + 1, cfg))
        return "数据库写入失败";
    return {};
}
