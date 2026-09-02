#include "iec61850receiverconfigwidget.h"
#include "ui_iec61850receiverconfigwidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>

namespace {
enum Column { Enabled, Name, Role, IpA, IpB, Interface, Status };

void fillInterfaces(QComboBox *combo, const QStringList &interfaces, const QString &selected)
{
    const QSignalBlocker blocker(combo);
    combo->clear();
    combo->addItem(QStringLiteral("请选择网卡"), QString());
    for (const auto &name : interfaces)
        combo->addItem(name, name);
    // 网卡暂时不存在也保留原配置，禁止刷新网卡列表时静默改选。
    if (!selected.isEmpty() && combo->findData(selected) < 0)
        combo->addItem(selected + QStringLiteral("（当前未检测到）"), selected);
    combo->setCurrentIndex(qMax(0, combo->findData(selected)));
}
}

Iec61850ReceiverConfigWidget::Iec61850ReceiverConfigWidget(QWidget *parent)
    : QWidget(parent), m_ui(std::make_unique<Ui::Iec61850ReceiverConfigWidget>())
{
    m_ui->setupUi(this);
    auto *table = m_ui->tbw_receiver_list;
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(Enabled, 75);
    table->setColumnWidth(Name, 120);
    table->setColumnWidth(Role, 100);
    table->setColumnWidth(IpA, 140);
    table->setColumnWidth(IpB, 140);
    table->setColumnWidth(Interface, 140);
    connect(table, &QTableWidget::itemChanged, this, [this]() { edited(); });
    connect(m_ui->rdo_receiver_direct, &QRadioButton::toggled, this, [this]() {
        refreshMode();
        timeSyncEdited();
    });
    connect(m_ui->chk_timesync_enable, &QCheckBox::toggled, this, [this]() {
        refreshTimeSyncControls();
        timeSyncEdited();
    });
    connect(m_ui->le_timesync_server, &QLineEdit::textChanged,
            this, [this]() { timeSyncEdited(); });
    connect(m_ui->cmb_timesync_interface,
            QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        if (!m_loading && m_ui->rdo_receiver_direct->isChecked())
            m_timeSyncInterfaceDraft = m_ui->cmb_timesync_interface->currentData().toString();
        timeSyncEdited();
    });
    connect(m_ui->btn_receiver_add, &QPushButton::clicked, this, [this]() {
        const auto config = configuration();
        QString name;
        int number = config.receivers.size() + 1;
        bool duplicate;
        do {
            name = QStringLiteral("接收方%1").arg(number++);
            duplicate = false;
            for (const auto &entry : config.receivers)
                duplicate = duplicate || entry.name == name;
        } while (duplicate);
        m_loading = true;
        appendReceiver({name, "remote", {}, {}, {}, true});
        m_loading = false;
        edited();
    });
    connect(m_ui->btn_receiver_remove, &QPushButton::clicked, this, [this]() {
        const int row = m_ui->tbw_receiver_list->currentRow();
        if (row >= 0) {
            m_ui->tbw_receiver_list->removeRow(row);
            edited();
        }
    });
    setConfiguration(Iec61850ReceiverConfigPolicy::defaults());
    setTimeSyncConfiguration({});
}

Iec61850ReceiverConfigWidget::~Iec61850ReceiverConfigWidget() = default;

void Iec61850ReceiverConfigWidget::appendReceiver(const Iec61850ReceiverEntry &receiver)
{
    auto *table = m_ui->tbw_receiver_list;
    const int row = table->rowCount();
    table->insertRow(row);
    for (int column = 0; column <= Status; ++column) {
        auto item = std::make_unique<QTableWidgetItem>();
        if (column == Enabled) {
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(receiver.enabled ? Qt::Checked : Qt::Unchecked);
        } else if (column == Status) {
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        }
        table->setItem(row, column, item.release()); // 所有权交给 Qt 表格。
    }
    table->item(row, Name)->setText(receiver.name);
    table->item(row, IpA)->setText(receiver.ip);
    table->item(row, IpB)->setText(receiver.ipB);
    auto role = std::make_unique<QComboBox>();
    role->addItem(QStringLiteral("远动机"), "remote");
    role->addItem(QStringLiteral("监控后台"), "backend");
    role->setCurrentIndex(role->findData(receiver.role));
    connect(role.get(), QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() { edited(); });
    table->setCellWidget(row, Role, role.release());
    auto interfaceCombo = std::make_unique<QComboBox>();
    fillInterfaces(interfaceCombo.get(), m_interfaces, receiver.directInterface);
    connect(interfaceCombo.get(), QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() { edited(); });
    table->setCellWidget(row, Interface, interfaceCombo.release());
}

Iec61850ReceiverConfig Iec61850ReceiverConfigWidget::configuration() const
{
    Iec61850ReceiverConfig config;
    config.directLink = m_ui->rdo_receiver_direct->isChecked();
    config.switchInterface = m_carrierInterfaceA;
    config.switchInterfaceB = m_carrierInterfaceB;
    const auto *table = m_ui->tbw_receiver_list;
    for (int row = 0; row < table->rowCount(); ++row) {
        config.receivers.append({table->item(row, Name)->text().trimmed(),
            qobject_cast<QComboBox *>(table->cellWidget(row, Role))->currentData().toString(),
            table->item(row, IpA)->text().trimmed(),
            table->item(row, IpB)->text().trimmed(),
            qobject_cast<QComboBox *>(table->cellWidget(row, Interface))->currentData().toString(),
            table->item(row, Enabled)->checkState() == Qt::Checked});
    }
    return config;
}

void Iec61850ReceiverConfigWidget::setConfiguration(const Iec61850ReceiverConfig &config)
{
    m_loading = true;
    m_ui->tbw_receiver_list->setRowCount(0);
    const bool direct = config.directLink && !m_dualNetworkEnabled;
    m_ui->rdo_receiver_direct->setChecked(direct);
    m_ui->rdo_receiver_switch->setChecked(!direct);
    // switchInterface 仅为保存时的派生快照；加载接收方配置不能改变左侧承载卡。
    for (const auto &receiver : config.receivers)
        appendReceiver(receiver);
    refreshMode();
    m_loading = false;
    m_ui->lbl_receiver_error->clear();
}

Iec61850TimeSyncConfig Iec61850ReceiverConfigWidget::timeSyncConfiguration() const
{
    Iec61850TimeSyncConfig config;
    config.enabled = m_ui->chk_timesync_enable->isChecked();
    config.serverIp = m_ui->le_timesync_server->text().trimmed();
    config.interfaceName = (m_ui->rdo_receiver_direct->isChecked() && !m_dualNetworkEnabled)
        ? m_ui->cmb_timesync_interface->currentData().toString().trimmed()
        : m_carrierInterfaceA;
    return config;
}

void Iec61850ReceiverConfigWidget::setTimeSyncConfiguration(
    const Iec61850TimeSyncConfig &config)
{
    const bool wasLoading = m_loading;
    m_loading = true;
    m_timeSyncInterfaceDraft = config.interfaceName.trimmed();
    m_ui->chk_timesync_enable->setChecked(config.enabled);
    m_ui->le_timesync_server->setText(config.serverIp.trimmed());
    refreshTimeSyncControls();
    m_loading = wasLoading;
    setTimeSyncStatus(config.enabled ? QStringLiteral("待启动对时")
                                     : QStringLiteral("使用本地时钟"));
}

void Iec61850ReceiverConfigWidget::setInterfaces(const QStringList &interfaces)
{
    const auto config = configuration();
    auto timeSync = timeSyncConfiguration();
    // 交换机模式的有效网卡来自左侧 IED，但刷新候选网卡时仍需保留
    // 用户在直连模式下选择的对时网卡草稿。
    if (!m_ui->rdo_receiver_direct->isChecked())
        timeSync.interfaceName = m_timeSyncInterfaceDraft;
    m_interfaces = interfaces;
    m_interfaces.removeDuplicates();
    setConfiguration(config);
    setTimeSyncConfiguration(timeSync);
    emit configurationChanged();
}

void Iec61850ReceiverConfigWidget::refreshMode()
{
    const bool direct = m_ui->rdo_receiver_direct->isChecked();
    m_ui->rdo_receiver_direct->setEnabled(!m_dualNetworkEnabled);
    // 共用网卡行已直接放入布局，分别控制现有控件，不依赖额外容器。
    m_ui->lbl_switch_interface->setVisible(!direct);
    m_ui->le_receiver_switch_interface->setVisible(!direct);
    m_ui->tbw_receiver_list->setColumnHidden(Interface, !direct);
    m_ui->tbw_receiver_list->setColumnHidden(IpA, !m_dualNetworkEnabled && m_useBNetwork);
    m_ui->tbw_receiver_list->setColumnHidden(IpB, !m_dualNetworkEnabled && !m_useBNetwork);
    m_ui->lbl_receiver_mode_hint->setText(m_dualNetworkEnabled
        ? QStringLiteral("A/B 双网均通过交换机接入；每个接收方须分别填写 A、B 网 Client 源 IP。")
        : direct
        ? QStringLiteral("各接收方分别直连不同网卡；两台远动机加一台后台需配置三张网卡。")
        : QStringLiteral("所有接收方与所选 IED 共用左侧网卡；请在左侧修改网卡，此处自动同步。"));
    refreshTimeSyncControls();
}

void Iec61850ReceiverConfigWidget::refreshTimeSyncControls()
{
    const bool enabled = m_ui->chk_timesync_enable->isChecked();
    const bool direct = m_ui->rdo_receiver_direct->isChecked() && !m_dualNetworkEnabled;
    m_ui->le_timesync_server->setEnabled(enabled);
    m_ui->cmb_timesync_interface->setEnabled(enabled && direct);
    m_ui->lbl_timesync_interface->setText(direct
        ? QStringLiteral("对时网卡：") : QStringLiteral("固定使用 A 网卡："));

    const QString selected = direct ? m_timeSyncInterfaceDraft : m_carrierInterfaceA;
    const QStringList choices = direct ? m_interfaces
        : (m_carrierInterfaceA.isEmpty() ? QStringList() : QStringList{m_carrierInterfaceA});
    fillInterfaces(m_ui->cmb_timesync_interface, choices, selected);
}

void Iec61850ReceiverConfigWidget::setCarrierInterface(const QString &interfaceName)
{
    const QString carrier = interfaceName.trimmed();
    QString &target = m_useBNetwork ? m_carrierInterfaceB : m_carrierInterfaceA;
    if (target == carrier)
        return;
    target = carrier;
    m_ui->le_receiver_switch_interface->setText(m_dualNetworkEnabled
        ? QStringLiteral("A: %1；B: %2").arg(m_carrierInterfaceA, m_carrierInterfaceB)
        : carrier);
    // 网卡改变重新校验并通知调用方；直连行的网卡草稿保持不变。
    refreshTimeSyncControls();
    timeSyncEdited();
}

void Iec61850ReceiverConfigWidget::setNetworkContext(
    bool useB, bool dualNetwork, const QString &carrierA, const QString &carrierB)
{
    const bool wasLoading = m_loading;
    m_loading = true;
    m_useBNetwork = useB;
    m_dualNetworkEnabled = dualNetwork;
    m_carrierInterfaceA = carrierA.trimmed();
    m_carrierInterfaceB = carrierB.trimmed();
    // 双网不保留直连执行路径；切回单网后用户仍可重新选择直连。
    if (m_dualNetworkEnabled)
        m_ui->rdo_receiver_switch->setChecked(true);
    m_ui->le_receiver_switch_interface->setText(m_dualNetworkEnabled
        ? QStringLiteral("A: %1；B: %2").arg(m_carrierInterfaceA, m_carrierInterfaceB)
        : (m_useBNetwork ? m_carrierInterfaceB : m_carrierInterfaceA));
    refreshMode();
    m_loading = wasLoading;
    if (!m_loading)
        edited();
}

void Iec61850ReceiverConfigWidget::edited()
{
    if (m_loading)
        return;
    validateConfiguration();
    emit configurationChanged();
}

void Iec61850ReceiverConfigWidget::timeSyncEdited()
{
    if (m_loading)
        return;
    validateConfiguration();
    setTimeSyncStatus(m_ui->chk_timesync_enable->isChecked()
        ? QStringLiteral("配置已修改，待启动对时")
        : QStringLiteral("使用本地时钟"));
    emit configurationChanged();
}

QString Iec61850ReceiverConfigWidget::validateConfiguration()
{
    QString error = Iec61850ReceiverConfigPolicy::validate(
        configuration(), m_useBNetwork, m_dualNetworkEnabled);
    if (error.isEmpty()) {
        error = Iec61850TimeSyncConfigPolicy::validateInput(
            timeSyncConfiguration(),
            m_ui->rdo_receiver_direct->isChecked() && !m_dualNetworkEnabled,
            m_carrierInterfaceA);
    }
    m_ui->lbl_receiver_error->setText(error);
    return error;
}

void Iec61850ReceiverConfigWidget::setTimeSyncStatus(
    const QString &status, bool error)
{
    m_ui->lbl_timesync_status->setText(status);
    if (error) {
        m_ui->lbl_timesync_status->setStyleSheet(QStringLiteral("color: #c62828;"));
    } else if (status.startsWith(QStringLiteral("对时成功"))) {
        m_ui->lbl_timesync_status->setStyleSheet(QStringLiteral("color: #2e7d32;"));
    } else {
        m_ui->lbl_timesync_status->setStyleSheet({});
    }
}

void Iec61850ReceiverConfigWidget::setReceiverStatus(int row, const QString &status)
{
    // 使用行号，避免草稿中重复/空 IP 的行互相覆盖状态。
    const QSignalBlocker blocker(m_ui->tbw_receiver_list);
    if (row >= 0 && row < m_ui->tbw_receiver_list->rowCount())
        m_ui->tbw_receiver_list->item(row, Status)->setText(status);
}
