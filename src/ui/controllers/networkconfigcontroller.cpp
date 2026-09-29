#include "networkconfigcontroller.h"

#include "logging/logcategories.h"
#include "platform/network/common/networkinterfacequery.h"
#include "ui/helpers/simuuihelper.h"
#include "store/facade/dbmanager.h"
#include "platform/network/common/iec61850dualnetworkpolicy.h"
#include "ui/components/network/iec61850networkconfigwidget.h"
#include "ui/pages/network/iec61850receiverconfigwidget.h"
#include "receivernetworkapplycontroller.h"

#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QMessageBox>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QIntValidator>
#include <QApplication>
#include <QClipboard>

#include <QHostAddress>
#include <QDebug>
#include <QSignalBlocker>

#include <memory>

NetworkConfigController::NetworkConfigController(const NetworkConfigView &view, QWidget *window)
    : m_view(view)
    , m_window(window)
    , m_receiverNetworkApplyController(std::make_unique<ReceiverNetworkApplyController>(window))
{
    // 页面不再保留独立的应用状态标签；过程留在通信日志，交互反馈沿用进度框和结果弹窗。
    connect(m_receiverNetworkApplyController.get(), &ReceiverNetworkApplyController::stateChanged,
        this, [this](const QString &state) {
            updateDhcpButtons();
            if (m_view.lbl_networkoperation_61850)
                m_view.lbl_networkoperation_61850->setText(QStringLiteral("最近网络操作：") + state);
            qCInfo(PointMatchGuide::Logging::communicationCategory).noquote()
                << QStringLiteral("接收方网络：") << state;
        });
    connect(m_receiverNetworkApplyController.get(),
            &ReceiverNetworkApplyController::timeSyncStatusChanged,
            m_view.w_61850_receiver_config,
            &Iec61850ReceiverConfigWidget::setTimeSyncStatus);
}

NetworkConfigController::~NetworkConfigController() = default;

void NetworkConfigController::setChannelActive(int channel, bool active)
{
    if (channel == 0) {
        m_channel104Active = active;
        updateApplyButtonStates();
    } else {
        m_channel61850Active = active;
    }
    updateDhcpButtons();
}

void NetworkConfigController::updateDhcpButtons()
{
    // 多个通道可能共用系统网卡；必须等通信全部停止后才能清理受管资源。
    const bool enabled = !m_channel104Active && !m_channel61850Active
        && !m_receiverNetworkApplyController->isBusy();
    if (network61850Widget())
        network61850Widget()->setDhcpRestoreEnabled(enabled);
}

void NetworkConfigController::restoreDhcp(const QString &netcard)
{
    const QString selected = netcard.trimmed();
    if (m_channel104Active || m_channel61850Active || isReceiverNetworkBusy()) {
        QMessageBox::warning(m_window, "恢复 DHCP", "请先停止通信服务及其他网络操作。");
        return;
    }
    if (selected.isEmpty() || !NetworkInterfaceQuery::find(selected).valid) {
        QMessageBox::warning(m_window, "恢复 DHCP", "所选网卡不存在，请刷新后重试。");
        return;
    }
    m_receiverNetworkApplyController->apply({}, {}, 102, false, true,
        [this, selected](bool success, qintptr, const QString &detail) {
            updateDhcpButtons();
            if (!success) {
                QMessageBox::warning(m_window, "恢复 DHCP", detail);
                return;
            }
            network61850Widget()->setNetworkCards(NetworkInterfaceQuery::physicalInterfaceNames());
            const NetConfigPair actual = netcardConfig(selected);
            if (m_61850NetA.netcard == selected) m_61850NetA = actual;
            if (m_61850NetB.netcard == selected) m_61850NetB = actual;
            if (network61850Widget()->fields().netcard == selected)
                on61850NetcardChanged(selected);
            QMessageBox::information(m_window, "恢复 DHCP",
                QStringLiteral("网卡“%1”已恢复 DHCP。地址获取取决于网络中的 DHCP 服务；可稍后切换网卡查看实际地址。\n工程中已保存的静态参数未自动修改。")
                    .arg(selected));
        }, {}, false, selected);
    updateDhcpButtons();
}

Iec61850NetworkConfigWidget *NetworkConfigController::network61850Widget() const
{
    return m_view.w_61850_network_config;
}

void NetworkConfigController::init()
{
    // 104 使用系统路由，页面只保留正式连接。
    updateApplyButtonStates();
    m_view.le_104_remote_ip->setPlaceholderText("填写远动机 IP");
    m_view.le_104_remote_port->setPlaceholderText("请输入端口号");
    m_view.le_104_asdu->setPlaceholderText("请输入ASDU地址");
    m_view.le_104_timeout->setPlaceholderText("请输入超时时间(ms)");

    // 104 远端 IPv4 和协议参数。
    QRegularExpression ipRegex(
            "^(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)$");
    QRegularExpressionValidator *ipValidator = new QRegularExpressionValidator(ipRegex, this);
    m_view.le_104_remote_ip->setValidator(ipValidator);
    for (auto *address : m_view.channelAddresses) {
        if (!address) continue;
        address->setValidator(ipValidator);
        connect(address, &QLineEdit::textChanged, address, [address] { address->setStyleSheet({}); });
    }
    
    QIntValidator *portValidator = new QIntValidator(1, 65535, this);
    m_view.le_104_remote_port->setValidator(portValidator);

    QIntValidator *intValidator = new QIntValidator(1, 65535, this);
    m_view.le_104_asdu->setValidator(intValidator);
    QIntValidator *timeoutValidator = new QIntValidator(100, 60000, this);
    m_view.le_104_timeout->setValidator(timeoutValidator);

    // 监听输入框变化，重置样式
    auto resetStyle = [this](QLineEdit* le) {
        QObject::connect(le, &QLineEdit::textChanged, this, [le]() {
            le->setStyleSheet("");
        });
    };
    QList<QLineEdit*> list_le = {
        m_view.le_104_remote_ip, m_view.le_104_remote_port,
        m_view.le_104_asdu, m_view.le_104_timeout
    };
    for(auto le : list_le) resetStyle(le);
    // 61850 绑定网卡下拉
    auto *network61850 = network61850Widget();
    network61850->setDhcpRestoreVisible(true);
    connect(network61850, &Iec61850NetworkConfigWidget::restoreDhcpRequested,
            this, &NetworkConfigController::restoreDhcp);
    connect(network61850, &Iec61850NetworkConfigWidget::networkCardSelectionChanged,
            this, [this] { updateDhcpButtons(); });
    network61850->setNetworkCards(
        NetworkInterfaceQuery::physicalInterfaceNames());
    network61850->setIedAddressToolsEnabled(true);
    connect(network61850, &Iec61850NetworkConfigWidget::refreshNetworkCardsRequested,
            this, [this, network61850]() {
        const QString previousCard = network61850->fields().netcard;
        const QStringList cards =
            NetworkInterfaceQuery::physicalInterfaceNames();
        network61850->setNetworkCards(cards);
        // 新增网口不覆盖用户输入；原列表为空时才回填首次发现的网卡。
        if (previousCard.isEmpty() && !network61850->fields().netcard.isEmpty())
            on61850NetcardChanged(network61850->fields().netcard);
    });
    connect(network61850, &Iec61850NetworkConfigWidget::networkCardChanged, this,
            [this](const QString &netcard) { on61850NetcardChanged(netcard); });
    const QString initial61850Card = network61850->fields().netcard;
    if (!initial61850Card.isEmpty())
        this->on61850NetcardChanged(initial61850Card);
    // 该标签只表达 61850 Server 生命周期，不展示网卡探测结果。
    updateConnStatus(m_view.lbl_connstatus_61850, "未启动");
    updateDhcpButtons();

    // 61850 A/B 网切换：交换网卡+本机IP配置并刷新 IED 表 IP 列
    connect(network61850, &Iec61850NetworkConfigWidget::networkSideChanged,
            this, [this](bool useB) {
        if (!useB) {
            switchNet61850Network(false);
            return;
        }
        switchNet61850Network(true);    // 切到 B 网
    });
    connect(network61850, &Iec61850NetworkConfigWidget::swapIedAddressesRequested,
            this, &NetworkConfigController::swapIedAbIp);
    connect(network61850, &Iec61850NetworkConfigWidget::copyIedAddressesRequested,
            this, &NetworkConfigController::copyIedTable);
    resetChannelStates();
}

NetConfigPair NetworkConfigController::netcardConfig(const QString &netcard) const
{
    const NetworkInterfaceInfo info = NetworkInterfaceQuery::find(netcard);
    if (!info.valid)
        return {netcard, {}, {}, {}};
    return {netcard, info.ip, info.netmask, info.gateway};
}

bool NetworkConfigController::has61850LocalNetData() const
{
    if (!DBManager::instance().isProjectOpen())
        return false;
    const int pid = DBManager::instance().currentProjectId();
    const Protocol61850Config cfg = DBManager::instance().loadProtocol61850Config(pid);
    return !cfg.netcard.isEmpty() || !cfg.localIp.isEmpty()
        || !cfg.localMask.isEmpty() || !cfg.localGateway.isEmpty()
        || !cfg.netcardB.isEmpty() || !cfg.localIpB.isEmpty()
        || !cfg.localMaskB.isEmpty() || !cfg.localGatewayB.isEmpty();
}

void NetworkConfigController::on61850NetcardChanged(const QString &netcard)
{
    // 网卡切换只刷新本机配置字段；服务状态由 Server 状态信号统一更新。
    const NetConfigPair config = netcardConfig(netcard);
    network61850Widget()->setFields(
        {config.netcard, config.ip, config.mask, config.gateway});
    updateApplyButtonStates();
}

void NetworkConfigController::updateConnStatus(QLabel *label, const QString &status)
{
    if (!label) return;
    // 状态信号可能重复到达；相同文本和样式无需再次触发布局与重绘。
    const QString text = status;
    const bool unchanged = label->text() == text;
    const QString style =
        (status == "已连接" || status == "已启动" || status == "测试通过"
         || status.startsWith("客户端已连接"))
            ? QStringLiteral("color: green; font-weight: bold;")
        : (status == "未连接" || status == "已停止" || status == "测试失败"
           || status.startsWith(QStringLiteral("网络中断")))
            ? QStringLiteral("color: red;")
            : QStringLiteral("color: orange;");
    if (unchanged && label->styleSheet() == style)
        return;

    label->setText(text);
    label->setStyleSheet(style);
}

void NetworkConfigController::updateApplyButtonStates()
{
    m_view.btn_netconfig_104->setEnabled(!m_channel104Active);
}

void NetworkConfigController::captureNet61850Fields(NetConfigPair &slot)
{
const Iec61850NetworkSettings fields = network61850Widget()->fields();
    slot.netcard = fields.netcard;
    slot.ip      = fields.ip;
    slot.mask    = fields.mask;
    slot.gateway = fields.gateway;
}

void NetworkConfigController::applyNet61850Fields(const NetConfigPair &slot)
{
    // 空槽位显示为空；指定网卡不存在时下拉框同样进入未选择状态。
    auto *network = network61850Widget();
    network->setFields({slot.netcard, slot.ip, slot.mask, slot.gateway});
    refresh61850NetworkOverview();
}

void NetworkConfigController::switchNet61850Network(bool toB)
{
    // 保存当前界面值到原网络槽位
    NetConfigPair &leave = toB ? m_61850NetA : m_61850NetB;
    captureNet61850Fields(leave);
    // 载入目标网络配置
    const NetConfigPair &target = toB ? m_61850NetB : m_61850NetA;
    applyNet61850Fields(target);
    // 目标槽位为空（该网从未配置）→ 自动回填所选网卡的真实参数
    // 不能用 has61850LocalNetData()：另一侧有配置时会导致本侧空字段不回填
    const bool targetEmpty = target.netcard.isEmpty() && target.ip.isEmpty()
        && target.mask.isEmpty() && target.gateway.isEmpty();
    if (targetEmpty) {
        const QString usedCard = toB ? m_61850NetA.netcard : m_61850NetB.netcard;
        const QString candidate = Iec61850DualNetworkPolicy::firstUnusedNetworkCard(
            NetworkInterfaceQuery::physicalInterfaceNames(), usedCard);
        const NetConfigPair config = netcardConfig(candidate);
        network61850Widget()->setFields(
            {config.netcard, config.ip, config.mask, config.gateway});
        // 自动选择属于目标槽位，立即固化，接收方网络上下文才能看到正确 A/B 网卡。
        captureNet61850Fields(toB ? m_61850NetB : m_61850NetA);
    }
    refresh61850NetworkOverview();
    // 刷新 IED 表 IP 列与行过滤
    refreshIedIpColumn();
    m_view.w_61850_receiver_config->setNetworkContext(toB,
        network61850Widget()->dualNetworkEnabled(), m_61850NetA.netcard,
        m_61850NetB.netcard);
}

void NetworkConfigController::refreshIedIpColumn()
{
    if (!DBManager::instance().isProjectOpen())
        return;

    const bool isB = network61850Widget()->useBNetwork();
    QMap<QString, bool> selectedByName;
    for (const Iec61850IedAddressRow &row : network61850Widget()->iedRows())
        selectedByName.insert(row.name, row.selected);
    QVector<Iec61850IedAddressRow> rows;
    const QVector<QVariantMap> iedRows = DBManager::instance().loadIeds();
    for (const auto &row : iedRows) {
        const QString name = row["name"].toString();
        if (name.isEmpty())
            continue;
        rows.append({name, row["ip"].toString(), row["ip_b"].toString(),
                     selectedByName.value(name, true)});
    }
    network61850Widget()->setIedRows(rows);
    network61850Widget()->setUseBNetwork(isB);
}

void NetworkConfigController::swapIedAbIp()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::warning(m_window, "IP互换", "请先打开工程！");
        return;
    }
    if (QMessageBox::question(m_window, "IP互换",
            "确定要互换全部 IED 的 A/B 网 IP 吗？\n互换后 A 网将显示原 B 网 IP，B 网将显示原 A 网 IP。",
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!DBManager::instance().swapIedAbIp()) {
        QMessageBox::warning(m_window, "IP互换", "IP 互换失败！");
        return;
    }
    refreshIedIpColumn();
}

void NetworkConfigController::copyIedTable()
{
    const QString text = network61850Widget()->visibleIedAddressText();
    QApplication::clipboard()->setText(text);
    QMessageBox::information(m_window, "复制",
        QString("已复制 %1 行 IED 名称与 IP 地址。")
            .arg(network61850Widget()->visibleIedCount()));
}
void NetworkConfigController::updateChannelConnStatus(int channel, const QString &status)
{
    QLabel *lbl = nullptr;
    if (channel == 0)      lbl = m_view.lbl_connstatus_104;
    else                   lbl = m_view.lbl_connstatus_61850;
    updateConnStatus(lbl, status);
}

void NetworkConfigController::resetChannelStates()
{
    updateApplyButtonStates();
    updateConnStatus(m_view.lbl_connstatus_104, "未连接");
    updateConnStatus(m_view.lbl_connstatus_61850, "未启动");
    if (m_view.lbl_networkoperation_61850)
        m_view.lbl_networkoperation_61850->setText(QStringLiteral("网络操作：尚未应用当前工程配置"));
}

void NetworkConfigController::setNetSlots(const NetConfigPair &a, const NetConfigPair &b)
{
    m_61850NetA = a;
    m_61850NetB = b;
    refresh61850NetworkOverview();
}

// 读取界面上的网卡与本机字段到当前网络槽位（isB=true 存 B 网）
void NetworkConfigController::captureNetSlotFromUi(bool isB)
{
    captureNet61850Fields(isB ? m_61850NetB : m_61850NetA);
    refresh61850NetworkOverview();
}

// 把当前网络槽位的配置应用到界面（useB=true 应用 B 网）
void NetworkConfigController::applyNetSlotToUi(bool useB)
{
    applyNet61850Fields(useB ? m_61850NetB : m_61850NetA);
}

void NetworkConfigController::refresh61850NetworkOverview()
{
    network61850Widget()->setNetworkOverview(
        {m_61850NetA.netcard, m_61850NetA.ip, m_61850NetA.mask, m_61850NetA.gateway},
        {m_61850NetB.netcard, m_61850NetB.ip, m_61850NetB.mask, m_61850NetB.gateway});
}
