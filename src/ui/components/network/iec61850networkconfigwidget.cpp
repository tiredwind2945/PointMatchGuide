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
    ui->btn_network_details->hide();
    connect(ui->btn_network_details, &QPushButton::toggled, this, [this](bool expanded) {
        ui->w_network_details->setVisible(expanded);
        ui->btn_network_details->setText(expanded
            ? QStringLiteral("IED 地址与协议参数  ▴") : QStringLiteral("IED 地址与协议参数  ▾"));
    });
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
    ui->tbw_ied_addresses->horizontalHeader()->show();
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
        QAction *selectAllAction = menu.addAction(QStringLiteral("选中显示项"));
        QAction *selectNoneAction = menu.addAction(QStringLiteral("清空全部选择"));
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
        refreshIedAddressColumn();
        refreshNetworkOverview();
        emit dualNetworkChanged(enabled);
    });
    connect(ui->rdo_network_a, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            emit networkSideChanged(false);
            refreshIedAddressColumn();
            refreshNetworkOverview();
        }
    });
    connect(ui->rdo_network_b, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            emit networkSideChanged(true);
            refreshIedAddressColumn();
            refreshNetworkOverview();
        }
    });
    connect(ui->le_ied_search, &QLineEdit::textChanged,
            this, [this] { refreshIedAddressColumn(); });
    connect(ui->btn_ied_select_visible, &QToolButton::clicked,
            this, [this] {
                if (!m_channelPageLayout) { setAllIedsChecked(true); return; }
                const auto rows = iedRows();
                const bool all = !rows.isEmpty() && std::all_of(rows.cbegin(), rows.cend(),
                    [](const Iec61850IedAddressRow &row) { return row.selected || (row.ipA.trimmed().isEmpty() && row.ipB.trimmed().isEmpty()); });
                const QSignalBlocker blocker(ui->tbw_ied_addresses);
                for (int i = 0; i < ui->tbw_ied_addresses->rowCount(); ++i) {
                    auto *item = ui->tbw_ied_addresses->item(i, 0);
                    if (item && (item->flags() & Qt::ItemIsEnabled))
                        item->setCheckState(all ? Qt::Unchecked : Qt::Checked);
                }
                refreshIedAddressColumn();
            });
    connect(ui->btn_ied_clear_selection, &QToolButton::clicked,
            this, [this] { setAllIedsChecked(false); });
    connect(ui->tbw_ied_addresses, &QTableWidget::itemChanged,
            this, [this] { refreshIedAddressColumn(); });
    for (auto *field : {ui->le_ip, ui->le_mask, ui->le_gateway})
        connect(field, &QLineEdit::textChanged, this, [this] { refreshNetworkOverview(); });
    connect(ui->cmb_netcard, &QComboBox::currentTextChanged,
            this, [this] { refreshNetworkOverview(); });
    applyBNetworkEnablement();
    refreshNetworkOverview();
    refreshIedAddressColumn();
}

void Iec61850NetworkConfigWidget::setDhcpRestoreVisible(bool visible)
{
    ui->btn_dhcp_netcard->setVisible(visible && !m_channelPageLayout);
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
    applyIcon(ui->btn_ied_select_visible, QStringLiteral(":/theme/check.svg"));
    applyIcon(ui->btn_ied_clear_selection, QStringLiteral(":/theme/listremove.svg"));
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
    refreshNetworkOverview();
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
    refreshNetworkOverview();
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
    refreshNetworkOverview();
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
        for (int column = 2; column < 5; ++column)
            ui->tbw_ied_addresses->setItem(row, column, std::make_unique<QTableWidgetItem>().release());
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
    for (const auto &row : iedRows()) {
        const QString ip = useBNetwork() ? row.ipB : row.ipA;
        if (row.selected && !ip.trimmed().isEmpty() && !row.name.trimmed().isEmpty())
            names.append(row.name.trimmed());
    }
    return names;
}

QStringList Iec61850NetworkConfigWidget::selectedVisibleIedIps() const
{
    QStringList ips;
    for (const auto &row : iedRows()) {
        const QString ip = useBNetwork() ? row.ipB : row.ipA;
        if (row.selected && !ip.trimmed().isEmpty())
            ips.append(ip.trimmed());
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
        if (!name) continue;
        const auto &address = m_iedRows.at(row);
        lines.append(dualNetworkEnabled()
            ? QStringLiteral("%1\t%2\t%3").arg(name->text(), address.ipA, address.ipB)
            : QStringLiteral("%1\t%2").arg(name->text(), useBNetwork() ? address.ipB : address.ipA));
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
    const bool dual = dualNetworkEnabled();
    const bool useB = useBNetwork();
    const QString search = ui->le_ied_search->text().trimmed();
    int visibleCount = 0, selectedCount = 0, incompleteCount = 0;
    auto *table = ui->tbw_ied_addresses;
    QSignalBlocker blocker(table);
    table->setColumnHidden(2, !dual && useB);
    table->setColumnHidden(3, !dual && !useB);
    const auto rows = iedRows();
    for (int row = 0; row < rows.size(); ++row) {
        const auto &address = rows.at(row);
        const bool missingA = address.ipA.trimmed().isEmpty();
        const bool missingB = address.ipB.trimmed().isEmpty();
        const bool incomplete = dual ? (missingA || missingB) : (useB ? missingB : missingA);
        QString status;
        if (missingA && missingB)
            status = QStringLiteral("无 MMS 地址，不参与模拟");
        else if (incomplete)
            status = dual ? (missingA ? QStringLiteral("缺少 A 网地址") : QStringLiteral("缺少 B 网地址"))
                          : QStringLiteral("当前网无地址，不参与模拟");
        else
            status = QStringLiteral("地址齐全");
        const QStringList values{address.ipA, address.ipB, status};
        for (int column = 2; column < 5; ++column) {
            auto *item = table->item(row, column);
            item->setText(values.at(column - 2));
            item->setToolTip(column == 4
                ? QStringLiteral("此处仅检查地址是否齐全；合法性、冲突和网络可用性在启动时统一校验。")
                : values.at(column - 2));
            item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        }
        const bool matches = search.isEmpty() || address.name.contains(search, Qt::CaseInsensitive)
            || address.ipA.contains(search) || address.ipB.contains(search);
        table->setRowHidden(row, !matches);
        visibleCount += matches ? 1 : 0;
        // 单网无地址的勾选不进入服务范围；双网保留缺失侧并由启动校验拦截。
        if (address.selected && (dual || !incomplete))
            ++selectedCount;
        if (address.selected && incomplete && (dual || (!missingA || !missingB)))
            ++incompleteCount;
    }
    if (m_channelPageLayout) {
        const bool all = !rows.isEmpty() && std::all_of(rows.cbegin(), rows.cend(),
            [](const Iec61850IedAddressRow &row) { return row.selected || (row.ipA.trimmed().isEmpty() && row.ipB.trimmed().isEmpty()); });
        ui->btn_ied_select_visible->setText(all ? QStringLiteral("全不选") : QStringLiteral("全选"));
        ui->btn_ied_select_visible->setToolTip(ui->btn_ied_select_visible->text());
        ui->btn_ied_select_visible->setAccessibleName(ui->btn_ied_select_visible->text());
    }
    resizeTableColumnsToContents(table);
    ui->lbl_ied_hint->setText(rows.isEmpty()
        ? QStringLiteral("暂无 IED，请先导入 SCD。")
        : QStringLiteral("共 %1 项 · 显示 %2 项 · 启动范围 %3 项 · 已勾选缺地址 %4 项")
            .arg(rows.size()).arg(visibleCount).arg(selectedCount).arg(incompleteCount));
}

void Iec61850NetworkConfigWidget::setAllIedsChecked(bool checked)
{
    const QSignalBlocker blocker(ui->tbw_ied_addresses);
    for (int row = 0; row < ui->tbw_ied_addresses->rowCount(); ++row) {
        if (checked && ui->tbw_ied_addresses->isRowHidden(row))
            continue;
        const bool hasMmsAddress = row < m_iedRows.size()
            && (!m_iedRows.at(row).ipA.trimmed().isEmpty()
                || !m_iedRows.at(row).ipB.trimmed().isEmpty());
        if (auto *item = ui->tbw_ied_addresses->item(row, 0);
            item && hasMmsAddress) {
            item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
    }
    refreshIedAddressColumn();
}

void Iec61850NetworkConfigWidget::setNetworkOverview(
    const Iec61850NetworkSettings &a, const Iec61850NetworkSettings &b)
{
    m_hasNetworkOverview = true;
    m_overviewA = a;
    m_overviewB = b;
    refreshNetworkOverview();
}

void Iec61850NetworkConfigWidget::refreshNetworkOverview()
{
    ui->lbl_local_title->setText(useBNetwork()
        ? QStringLiteral("正在编辑 B 网本机地址") : QStringLiteral("正在编辑 A 网本机地址"));
    ui->lbl_network_overview->setVisible(m_hasNetworkOverview);
    if (!m_hasNetworkOverview) return;
    auto a = m_overviewA;
    auto b = m_overviewB;
    (useBNetwork() ? b : a) = fields();
    const auto describe = [this](const QString &side, const Iec61850NetworkSettings &settings) {
        const auto display = [](const QString &value) {
            return value.isEmpty() ? QStringLiteral("未填写") : value;
        };
        const bool exists = ui->cmb_netcard->findText(settings.netcard) >= 0;
        return QStringLiteral("%1 网：%2 · 主 IP %3 · 掩码 %4%5")
            .arg(side, display(settings.netcard), display(settings.ip), display(settings.mask),
                 !settings.netcard.isEmpty() && !exists ? QStringLiteral("（网卡未检测到）") : QString());
    };
    QStringList lines{QStringLiteral("配置草稿（不代表当前系统网络）")};
    if (dualNetworkEnabled() || !useBNetwork()) lines.append(describe(QStringLiteral("A"), a));
    if (dualNetworkEnabled() || useBNetwork()) lines.append(describe(QStringLiteral("B"), b));
    ui->lbl_network_overview->setText(lines.join(QLatin1Char('\n')));
}

void Iec61850NetworkConfigWidget::setChannelPageLayout()
{
    m_channelPageLayout = true;
    ui->lbl_local_title->hide();
    ui->lbl_network_overview->hide();
    ui->btn_network_details->setStyleSheet(QStringLiteral(
        "border: none; text-align: left; padding: 10px 0; color: palette(text); background: transparent;"));
    ui->btn_dhcp_netcard->hide();
    ui->btn_network_details->show();
    ui->w_network_details->hide();
    ui->btn_ied_clear_selection->hide();
    ui->btn_ied_select_visible->setToolButtonStyle(Qt::ToolButtonTextOnly);
    ui->lbl_ied_title->hide();
    ui->lbl_network_hint->hide();
    refreshIedAddressColumn();
}

void Iec61850NetworkConfigWidget::addProtocolSettingsControl(QWidget *control)
{
    ui->vl_network_details->addWidget(control);
}

void Iec61850NetworkConfigWidget::expandDetails()
{
    if (m_channelPageLayout) ui->btn_network_details->setChecked(true);
}
