#include "ui/components/network/iec61850networkconfigwidget.h"
#include "ui_iec61850networkconfigwidget.h"

#include "ui/helpers/simuuihelper.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QToolButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>

Iec61850NetworkConfigWidget::Iec61850NetworkConfigWidget(QWidget *parent)
    : QWidget(parent)
    , ui(std::make_unique<Ui::Iec61850NetworkConfigWidget>())
{
    ui->setupUi(this);
    ui->btn_dhcp_netcard->hide();
    ui->btn_dhcp_netcard->setStyleSheet(QStringLiteral("QToolButton { padding: 0; }"));
    connect(ui->btn_dhcp_netcard, &QToolButton::clicked, this, [this] {
        if (!fields().netcard.isEmpty()) emit restoreDhcpRequested(fields().netcard);
    });
    // 与项目管理页的刷新按钮共用尺寸、留白和主题图标规则。
    ui->btn_refresh_netcards->setStyleSheet(QStringLiteral("QToolButton { padding: 0; }"));
    refreshNetworkCardsButtonIcon();
    // 应用色板随主题切换后重新着色，不让自定义控件反向依赖主题管理服务。
    connect(qApp, &QApplication::paletteChanged, this,
            [this](const QPalette &) { refreshNetworkCardsButtonIcon(); });
    connect(ui->btn_refresh_netcards, &QToolButton::clicked,
            this, &Iec61850NetworkConfigWidget::refreshNetworkCardsRequested);
    ui->tbw_ied_addresses->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_ied_addresses->setSelectionMode(QAbstractItemView::SingleSelection);
    ui->tbw_ied_addresses->verticalHeader()->hide();
    ui->tbw_ied_addresses->horizontalHeader()->hide();
    // 列宽由内容一次性计算，不允许最后一列随刷新持续拉伸。
    ui->tbw_ied_addresses->horizontalHeader()->setStretchLastSection(false);

    // IPv4 格式约束属于输入控件行为；网段、网关和双网规则仍由 Core 校验。
    const QRegularExpression ipv4Expression(
        QStringLiteral("^(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
                       "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
                       "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
                       "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)$"));
    const auto *validator = new QRegularExpressionValidator(ipv4Expression, this);
    ui->le_ip->setValidator(validator);
    ui->le_mask->setValidator(validator);
    ui->le_gateway->setValidator(validator);

    ui->tbw_ied_addresses->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->tbw_ied_addresses, &QTableWidget::customContextMenuRequested,
            this, [this](const QPoint &pos) {
        QMenu menu(this);
        QAction *swapAction = nullptr;
        QAction *copyAction = nullptr;
        if (m_iedAddressToolsEnabled) {
            swapAction = menu.addAction(QStringLiteral("IP互换"));
            copyAction = menu.addAction(QStringLiteral("复制"));
            menu.addSeparator();
        }
        QAction *selectAllAction = menu.addAction(QStringLiteral("全选"));
        QAction *selectNoneAction = menu.addAction(QStringLiteral("全不选"));
        QAction *chosen = menu.exec(
            ui->tbw_ied_addresses->viewport()->mapToGlobal(pos));
        if (swapAction && chosen == swapAction)
            emit swapIedAddressesRequested();
        else if (copyAction && chosen == copyAction)
            emit copyIedAddressesRequested();
        else if (chosen == selectAllAction)
            setAllIedsChecked(true);
        else if (chosen == selectNoneAction)
            setAllIedsChecked(false);
    });

    connect(ui->cmb_netcard, &QComboBox::currentTextChanged, this, [this](const QString &card) {
        emit networkCardChanged(card);
        emit networkCardSelectionChanged(fields().netcard);
    });
    // B 网入口只跟随双网开关；网卡是否足够由保存/应用校验统一报告，
    // 避免现场网卡尚未启用或枚举暂时不完整时无法进入 B 网配置。
    connect(ui->chk_dual_network, &QCheckBox::toggled, this, [this](bool enabled) {
        applyBNetworkEnablement();
        emit dualNetworkChanged(enabled);
    });
    connect(ui->rdo_network_a, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            emit networkSideChanged(false);
    });
    connect(ui->rdo_network_b, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked)
            emit networkSideChanged(true);
    });
    applyBNetworkEnablement();
}

void Iec61850NetworkConfigWidget::setDhcpRestoreVisible(bool visible)
{
    ui->btn_dhcp_netcard->setVisible(visible);
}

void Iec61850NetworkConfigWidget::setDhcpRestoreEnabled(bool enabled)
{
    ui->btn_dhcp_netcard->setEnabled(enabled && !fields().netcard.isEmpty());
}

void Iec61850NetworkConfigWidget::refreshNetworkCardsButtonIcon()
{
    // 刷新与恢复图标使用同一主题色，色板切换时重新生成。
    const auto applyIcon = [](QToolButton *button, const QString &resource) {
        if (!button) return;
        QPixmap pixmap(resource);
        if (pixmap.isNull()) {
            button->setIcon({});
            return;
        }
        button->ensurePolished();
        QPainter painter(&pixmap);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(), button->palette().color(QPalette::ButtonText));
        painter.end();
        button->setIcon(QIcon(pixmap));
    };
    applyIcon(ui->btn_refresh_netcards, QStringLiteral(":/theme/refresh.svg"));
    applyIcon(ui->btn_dhcp_netcard, QStringLiteral(":/theme/restorenetwork.svg"));
}

Iec61850NetworkConfigWidget::~Iec61850NetworkConfigWidget() = default;

Iec61850NetworkSettings Iec61850NetworkConfigWidget::fields() const
{
    return {ui->cmb_netcard->currentText().trimmed(),
            ui->le_ip->text().trimmed(), ui->le_mask->text().trimmed(),
            ui->le_gateway->text().trimmed()};
}

void Iec61850NetworkConfigWidget::setFields(const Iec61850NetworkSettings &fields)
{
    const QString previousCard = this->fields().netcard;
    selectNetworkCard(fields.netcard);
    ui->le_ip->setText(fields.ip);
    ui->le_mask->setText(fields.mask);
    ui->le_gateway->setText(fields.gateway);
    // 配置回填只通知展示层，不能触发系统 IP 回填而覆盖刚加载的配置。
    if (previousCard != this->fields().netcard)
        emit networkCardSelectionChanged(this->fields().netcard);
}

void Iec61850NetworkConfigWidget::setNetworkCards(const QStringList &cards)
{
    QSignalBlocker blocker(ui->cmb_netcard);
    const QString current = ui->cmb_netcard->currentText();
    const bool hadCards = ui->cmb_netcard->count() > 0;
    ui->cmb_netcard->clear();
    ui->cmb_netcard->addItems(cards);
    const int index = ui->cmb_netcard->findText(current);
    // 原网卡消失时清空选择，避免将旧 IP 配置静默关联到另一张网卡。
    if (!current.isEmpty() || hadCards)
        ui->cmb_netcard->setCurrentIndex(index);
    if (current.trimmed() != fields().netcard)
        emit networkCardSelectionChanged(fields().netcard);
}

void Iec61850NetworkConfigWidget::selectNetworkCard(const QString &card)
{
    QSignalBlocker blocker(ui->cmb_netcard);
    if (card.trimmed().isEmpty()) {
        // 空槽位必须显示为空，不能继承刚离开的 A/B 网卡造成隐式重复配置。
        ui->cmb_netcard->setCurrentIndex(-1);
        return;
    }
    const int index = ui->cmb_netcard->findText(card);
    ui->cmb_netcard->setCurrentIndex(index);
}

void Iec61850NetworkConfigWidget::setGatewayVisible(bool visible)
{
    ui->lbl_gateway->setVisible(visible);
    ui->le_gateway->setVisible(visible);
}

bool Iec61850NetworkConfigWidget::useBNetwork() const
{
    return ui->rdo_network_b->isChecked();
}

void Iec61850NetworkConfigWidget::setUseBNetwork(bool useB)
{
    QSignalBlocker blockerA(ui->rdo_network_a);
    QSignalBlocker blockerB(ui->rdo_network_b);
    ui->rdo_network_a->setChecked(!useB);
    ui->rdo_network_b->setChecked(useB);
    refreshIedAddressColumn();
}

bool Iec61850NetworkConfigWidget::dualNetworkEnabled() const
{
    return ui->chk_dual_network->isChecked();
}

void Iec61850NetworkConfigWidget::setDualNetworkEnabled(bool enabled)
{
    ui->chk_dual_network->setChecked(enabled);
}

// B 网是双网配置的第二个编辑页，勾选双网后必须始终允许进入。
void Iec61850NetworkConfigWidget::applyBNetworkEnablement()
{
    const bool enabled = ui->chk_dual_network->isChecked();
    if (ui->rdo_network_b->isEnabled() == enabled)
        return;
    // 先切按钮可用状态，再在运行时显著变化（如取消双网）时通知外部。
    ui->rdo_network_b->setEnabled(enabled);
    // 双网被关闭且当前停在 B 网时：先把单选切回 A 网保证自身状态一致，
    // 再发信号通知外部。外部槽位此刻仍以 B 侧展示态捕获本控件 le 字段
    // （setUseBNetwork 只改单选与 IED 表格列，不改本机输入框），随后按新侧重载。
    if (!enabled && ui->rdo_network_b->isChecked()) {
        setUseBNetwork(false);
        emit networkSideChanged(false);
    }
}

void Iec61850NetworkConfigWidget::setIedAddressToolsEnabled(bool enabled)
{
    m_iedAddressToolsEnabled = enabled;
}

void Iec61850NetworkConfigWidget::setIedRows(
    const QVector<Iec61850IedAddressRow> &rows)
{
    m_iedRows = rows;
    QSignalBlocker blocker(ui->tbw_ied_addresses);
    ui->tbw_ied_addresses->setRowCount(rows.size());
    for (int row = 0; row < rows.size(); ++row) {
        const bool hasMmsAddress = !rows.at(row).ipA.trimmed().isEmpty()
            || !rows.at(row).ipB.trimmed().isEmpty();
        auto checkedItem = std::make_unique<QTableWidgetItem>();
        checkedItem->setFlags(hasMmsAddress
            ? Qt::ItemFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled)
            : Qt::NoItemFlags);
        // 未进入任何 MMS 子网的过程层 IED 不能成为服务监听目标。它可能仍有
        // GOOSE ConnectedAP，但不能因“默认全选”形成一个隐藏的无地址选择。
        checkedItem->setCheckState(rows.at(row).selected && hasMmsAddress
            ? Qt::Checked : Qt::Unchecked);
        ui->tbw_ied_addresses->setItem(row, 0, checkedItem.release());
        ui->tbw_ied_addresses->setItem(
            row, 1, std::make_unique<QTableWidgetItem>(rows.at(row).name).release());
        // 名称和地址来自 SCD，只允许选择 IED，不能产生未写回数据源的表格编辑。
        ui->tbw_ied_addresses->item(row, 1)->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        ui->tbw_ied_addresses->setItem(row, 2, std::make_unique<QTableWidgetItem>().release());
    }
    refreshIedAddressColumn();
}

QVector<Iec61850IedAddressRow> Iec61850NetworkConfigWidget::iedRows() const
{
    QVector<Iec61850IedAddressRow> rows = m_iedRows;
    const int count = qMin(rows.size(), ui->tbw_ied_addresses->rowCount());
    for (int row = 0; row < count; ++row) {
        const auto *item = ui->tbw_ied_addresses->item(row, 0);
        rows[row].selected = item && item->checkState() == Qt::Checked;
    }
    return rows;
}

QStringList Iec61850NetworkConfigWidget::selectedIedNames() const
{
    QStringList names;
    for (const Iec61850IedAddressRow &row : iedRows()) {
        if (row.selected && !row.name.trimmed().isEmpty()
            && (!row.ipA.trimmed().isEmpty() || !row.ipB.trimmed().isEmpty())) {
            names.append(row.name.trimmed());
        }
    }
    return names;
}

QStringList Iec61850NetworkConfigWidget::selectedVisibleIedNames() const
{
    QStringList names;
    for (int row = 0; row < ui->tbw_ied_addresses->rowCount(); ++row) {
        if (ui->tbw_ied_addresses->isRowHidden(row))
            continue;
        const auto *checked = ui->tbw_ied_addresses->item(row, 0);
        const auto *name = ui->tbw_ied_addresses->item(row, 1);
        if (checked && checked->checkState() == Qt::Checked && name
            && !name->text().trimmed().isEmpty()) {
            names.append(name->text().trimmed());
        }
    }
    return names;
}

QStringList Iec61850NetworkConfigWidget::selectedVisibleIedIps() const
{
    QStringList ips;
    for (int row = 0; row < ui->tbw_ied_addresses->rowCount(); ++row) {
        if (ui->tbw_ied_addresses->isRowHidden(row))
            continue;
        const auto *checked = ui->tbw_ied_addresses->item(row, 0);
        const auto *ip = ui->tbw_ied_addresses->item(row, 2);
        if (checked && checked->checkState() == Qt::Checked && ip
            && !ip->text().trimmed().isEmpty()) {
            ips.append(ip->text().trimmed());
        }
    }
    return ips;
}

QString Iec61850NetworkConfigWidget::visibleIedAddressText() const
{
    QStringList lines;
    for (int row = 0; row < ui->tbw_ied_addresses->rowCount(); ++row) {
        if (ui->tbw_ied_addresses->isRowHidden(row))
            continue;
        const auto *name = ui->tbw_ied_addresses->item(row, 1);
        const auto *ip = ui->tbw_ied_addresses->item(row, 2);
        if (name)
            lines.append(QStringLiteral("%1\t%2").arg(name->text(), ip ? ip->text() : QString{}));
    }
    return lines.join(QLatin1Char('\n'));
}

int Iec61850NetworkConfigWidget::visibleIedCount() const
{
    int count = 0;
    for (int row = 0; row < ui->tbw_ied_addresses->rowCount(); ++row) {
        if (!ui->tbw_ied_addresses->isRowHidden(row))
            ++count;
    }
    return count;
}

void Iec61850NetworkConfigWidget::refreshIedAddressColumn()
{
    const bool useB = useBNetwork();
    int visibleCount = 0;
    QSignalBlocker blocker(ui->tbw_ied_addresses);
    const int count = qMin(m_iedRows.size(), ui->tbw_ied_addresses->rowCount());
    for (int row = 0; row < count; ++row) {
        const QString ip = useB ? m_iedRows.at(row).ipB : m_iedRows.at(row).ipA;
        auto *item = ui->tbw_ied_addresses->item(row, 2);
        if (!item) {
            item = std::make_unique<QTableWidgetItem>().release();
            ui->tbw_ied_addresses->setItem(row, 2, item);
        }
        item->setText(ip);
        item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        ui->tbw_ied_addresses->setRowHidden(row, ip.trimmed().isEmpty());
        if (!ip.trimmed().isEmpty())
            ++visibleCount;
    }
    resizeTableColumnsToContents(ui->tbw_ied_addresses);
    ui->lbl_ied_hint->setText(
        QStringLiteral("● %1网共%2个IED设备").arg(useB ? "B" : "A").arg(visibleCount));
}

void Iec61850NetworkConfigWidget::setAllIedsChecked(bool checked)
{
    for (int row = 0; row < ui->tbw_ied_addresses->rowCount(); ++row) {
        const bool hasMmsAddress = row < m_iedRows.size()
            && (!m_iedRows.at(row).ipA.trimmed().isEmpty()
                || !m_iedRows.at(row).ipB.trimmed().isEmpty());
        if (auto *item = ui->tbw_ied_addresses->item(row, 0);
            item && hasMmsAddress) {
            item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
    }
}
