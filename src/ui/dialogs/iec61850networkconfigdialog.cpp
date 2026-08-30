#include "iec61850networkconfigdialog.h"
#include "ui_iec61850networkconfigdialog.h"

#include "core/iec61850networkvalidation.h"
#include "include/networkhelper.h"

#include <QMessageBox>
#include <QRadioButton>

namespace {

Iec61850NetworkSettings currentInterfaceSettings(const QString &netcard)
{
    const WISCOM::NETWORK::NetcardInfo info =
        WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (!info.valid)
        return {netcard, {}, {}, {}};
    return {netcard, info.ip, info.netmask, info.gateway};
}

} // namespace

Iec61850NetworkConfigDialog::Iec61850NetworkConfigDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec61850NetworkConfigDialog>())
{
    ui->setupUi(this);
    const QStringList cards = WISCOM::NETWORK::getPhysicalNetworkCards();
    ui->w_network_config->setNetworkCards(cards);
    ui->w_network_config->setBNetworkEnabled(cards.size() >= 2);
    if (!cards.isEmpty())
        m_networkA = currentInterfaceSettings(cards.at(0));
    if (cards.size() >= 2)
        m_networkB = currentInterfaceSettings(cards.at(1));

    connect(ui->w_network_config, &Iec61850NetworkConfigWidget::networkSideChanged,
            this, &Iec61850NetworkConfigDialog::onNetworkSideChanged);
    connect(ui->w_network_config, &Iec61850NetworkConfigWidget::networkCardChanged,
            this, &Iec61850NetworkConfigDialog::onNetworkCardChanged);
    connect(ui->w_network_config, &Iec61850NetworkConfigWidget::refreshNetworkCardsRequested,
            this, [this]() {
        auto *widget = ui->w_network_config;
        const QString previousCard = widget->fields().netcard;
        const QStringList cards = WISCOM::NETWORK::getPhysicalNetworkCards();
        widget->setNetworkCards(cards);
        if (previousCard.isEmpty() && !widget->fields().netcard.isEmpty())
            onNetworkCardChanged(widget->fields().netcard);
        // setBNetworkEnabled 可能切回 A 网，保留现有槽位切换流程以保存 B 侧输入。
        widget->setBNetworkEnabled(cards.size() >= 2);
    });
    applySide(false);
}

Iec61850NetworkConfigDialog::~Iec61850NetworkConfigDialog() = default;

void Iec61850NetworkConfigDialog::setInitialSettings(
    const Iec61850NetworkSettings &networkA,
    const Iec61850NetworkSettings &networkB,
    bool useB, bool dualNetwork)
{
    if (!networkA.netcard.trimmed().isEmpty())
        m_networkA = networkA;
    if (!networkB.netcard.trimmed().isEmpty())
        m_networkB = networkB;
    ui->w_network_config->setDualNetworkEnabled(dualNetwork);
    applySide(useB && ui->w_network_config->isBNetworkEnabled());
}

void Iec61850NetworkConfigDialog::setIedRows(
    const QVector<Iec61850IedAddressRow> &rows)
{
    ui->w_network_config->setIedRows(rows);
}

bool Iec61850NetworkConfigDialog::useBNetwork() const
{
    return ui->w_network_config->useBNetwork();
}

bool Iec61850NetworkConfigDialog::dualNetworkEnabled() const
{
    return ui->w_network_config->dualNetworkEnabled();
}

QString Iec61850NetworkConfigDialog::listenIp() const
{
    // 同一个服务需要接收主 IP 及所选 IED 辅助 IP；网卡归属已在 accept() 中校验，
    // 实际 socket 使用通配监听才能覆盖同一网卡上的全部本机地址。
    return QStringLiteral("0.0.0.0");
}

QStringList Iec61850NetworkConfigDialog::selectedIedNames() const
{
    // 双网选择跨 A/B 共享；单网只发布当前网侧有服务 IP 的 IED。
    return dualNetworkEnabled()
        ? ui->w_network_config->selectedIedNames()
        : ui->w_network_config->selectedVisibleIedNames();
}

void Iec61850NetworkConfigDialog::accept()
{
    captureCurrentSide();
    QString error;
    if (dualNetworkEnabled()) {
        error = Iec61850NetworkValidation::validateDualNetwork(m_networkA, m_networkB);
    } else {
        const Iec61850NetworkSettings active = useBNetwork() ? m_networkB : m_networkA;
        error = Iec61850NetworkValidation::validate(active);
    }
    if (!error.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("网络设置"), error);
        return;
    }
    if (selectedIedNames().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("网络设置"),
                             QStringLiteral("请至少选择一个具有当前网络 IP 的 IED。"));
        return;
    }

    // 双网要求每个所选 IED 同时提供 A/B 地址；地址是否成功应用由共享网络
    // Apply Controller 在提权设置后统一回读确认。
    if (dualNetworkEnabled()) {
        for (const Iec61850IedAddressRow &row : ui->w_network_config->iedRows()) {
            if (!row.selected)
                continue;
            if (row.ipA.trimmed().isEmpty() || row.ipB.trimmed().isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("网络设置"),
                    QStringLiteral("IED %1 未同时配置 A/B 网服务 IP。")
                        .arg(row.name));
                return;
            }
        }
    }
    QDialog::accept();
}

void Iec61850NetworkConfigDialog::onNetworkSideChanged(bool useB)
{
    if (m_switchingSide)
        return;
    captureCurrentSide();
    applySide(useB);
}

void Iec61850NetworkConfigDialog::onNetworkCardChanged(const QString &netcard)
{
    if (m_switchingSide)
        return;
    ui->w_network_config->setFields(currentInterfaceSettings(netcard));
}

void Iec61850NetworkConfigDialog::captureCurrentSide()
{
    // 切换信号发出时单选按钮已进入新状态，因此使用单独记录的展示侧保存旧字段。
    if (m_displayedUseB)
        m_networkB = ui->w_network_config->fields();
    else
        m_networkA = ui->w_network_config->fields();
}

void Iec61850NetworkConfigDialog::applySide(bool useB)
{
    m_switchingSide = true;
    ui->w_network_config->setUseBNetwork(useB);
    ui->w_network_config->setFields(useB ? m_networkB : m_networkA);
    m_displayedUseB = useB;
    m_switchingSide = false;
}
