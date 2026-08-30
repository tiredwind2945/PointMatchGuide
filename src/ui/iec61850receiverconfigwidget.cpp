#include "iec61850receiverconfigwidget.h"
#include "ui_iec61850receiverconfigwidget.h"

#include <QComboBox>
#include <QHeaderView>
#include <QSignalBlocker>

namespace {
enum Column { Enabled, Name, Role, Ip, Interface, Status };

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
    table->setColumnWidth(Ip, 140);
    table->setColumnWidth(Interface, 140);
    connect(table, &QTableWidget::itemChanged, this, [this]() { edited(); });
    connect(m_ui->rdo_receiver_direct, &QRadioButton::toggled, this, [this]() {
        refreshMode();
        edited();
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
        appendReceiver({name, "remote", {}, {}, true});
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
    connect(m_ui->btn_receiver_save, &QPushButton::clicked, this, &Iec61850ReceiverConfigWidget::saveRequested);
    connect(m_ui->btn_receiver_restore, &QPushButton::clicked, this, &Iec61850ReceiverConfigWidget::restoreRequested);
    setConfiguration(Iec61850ReceiverConfigPolicy::defaults());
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
    table->item(row, Ip)->setText(receiver.ip);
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
    config.switchInterface = m_carrierInterface;
    const auto *table = m_ui->tbw_receiver_list;
    for (int row = 0; row < table->rowCount(); ++row) {
        config.receivers.append({table->item(row, Name)->text().trimmed(),
            qobject_cast<QComboBox *>(table->cellWidget(row, Role))->currentData().toString(),
            table->item(row, Ip)->text().trimmed(),
            qobject_cast<QComboBox *>(table->cellWidget(row, Interface))->currentData().toString(),
            table->item(row, Enabled)->checkState() == Qt::Checked});
    }
    return config;
}

void Iec61850ReceiverConfigWidget::setConfiguration(const Iec61850ReceiverConfig &config)
{
    m_loading = true;
    m_ui->tbw_receiver_list->setRowCount(0);
    m_ui->rdo_receiver_direct->setChecked(config.directLink);
    m_ui->rdo_receiver_switch->setChecked(!config.directLink);
    // switchInterface 仅为保存时的派生快照；加载接收方配置不能改变左侧承载卡。
    for (const auto &receiver : config.receivers)
        appendReceiver(receiver);
    refreshMode();
    m_loading = false;
    m_ui->lbl_receiver_error->clear();
    setApplyStatus(QStringLiteral("未校验系统网络：请应用后再启动服务"));
}

void Iec61850ReceiverConfigWidget::setInterfaces(const QStringList &interfaces)
{
    const auto config = configuration();
    m_interfaces = interfaces;
    m_interfaces.removeDuplicates();
    setConfiguration(config);
    emit configurationChanged();
}

void Iec61850ReceiverConfigWidget::refreshMode()
{
    const bool direct = m_ui->rdo_receiver_direct->isChecked();
    m_ui->w_receiver_switch_interface->setVisible(!direct);
    m_ui->tbw_receiver_list->setColumnHidden(Interface, !direct);
    m_ui->lbl_receiver_mode_hint->setText(direct
        ? QStringLiteral("各接收方分别直连不同网卡；两台远动机加一台后台需配置三张网卡。")
        : QStringLiteral("所有接收方与所选 IED 共用左侧网卡；请在左侧修改网卡，此处自动同步。"));
}

void Iec61850ReceiverConfigWidget::setCarrierInterface(const QString &interfaceName)
{
    const QString carrier = interfaceName.trimmed();
    if (m_carrierInterface == carrier)
        return;
    m_carrierInterface = carrier;
    m_ui->le_receiver_switch_interface->setText(carrier);
    // 网卡改变使旧的“已应用”状态失效；直连行的网卡草稿保持不变。
    edited();
}

void Iec61850ReceiverConfigWidget::edited()
{
    if (m_loading)
        return;
    validateConfiguration();
    setApplyStatus(QStringLiteral("配置已修改，尚未保存和应用"));
    emit configurationChanged();
}

void Iec61850ReceiverConfigWidget::setApplyStatus(const QString &status)
{
    m_ui->lbl_receiver_apply_status->setText(status);
}

QString Iec61850ReceiverConfigWidget::validateConfiguration()
{
    const QString error = Iec61850ReceiverConfigPolicy::validate(configuration());
    m_ui->lbl_receiver_error->setText(error);
    return error;
}

void Iec61850ReceiverConfigWidget::setReceiverStatus(int row, const QString &status)
{
    // 使用行号，避免草稿中重复/空 IP 的行互相覆盖状态。
    const QSignalBlocker blocker(m_ui->tbw_receiver_list);
    if (row >= 0 && row < m_ui->tbw_receiver_list->rowCount())
        m_ui->tbw_receiver_list->item(row, Status)->setText(status);
}
