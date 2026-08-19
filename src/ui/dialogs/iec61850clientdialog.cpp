#include "iec61850clientdialog.h"
#include "ui_iec61850clientdialog.h"
#include "ui/simuuihelper.h"

#include <QMessageBox>
#include <QHeaderView>
#include <QDateTime>
#include <cmath>
#include <limits>

Iec61850ClientDialog::Iec61850ClientDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec61850ClientDialog>())
{
    ui->setupUi(this);

    ui->table_vars->setColumnCount(2);
    ui->table_vars->setHorizontalHeaderLabels(
        {QStringLiteral("变量名"), QStringLiteral("值")});
    ui->table_vars->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->table_vars->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_vars->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_vars->setAlternatingRowColors(true);
    setupEventListContextMenu(ui->lw_events);
    setupEventListContextMenu(ui->lw_frames);

    connect(ui->btn_connect, &QPushButton::clicked, this, &Iec61850ClientDialog::onConnect);
    connect(ui->btn_disconnect, &QPushButton::clicked, this, &Iec61850ClientDialog::onDisconnect);
    connect(ui->btn_list_domains, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onListDomains);
    connect(ui->btn_list_vars, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onListVars);
    connect(ui->btn_read, &QPushButton::clicked, this, &Iec61850ClientDialog::onReadSelected);
    connect(ui->btn_write, &QPushButton::clicked, this, &Iec61850ClientDialog::onWriteSelected);
    connect(ui->cmb_domain, &QComboBox::currentTextChanged,
            this, &Iec61850ClientDialog::onDomainChanged);
    connect(ui->btn_close, &QPushButton::clicked, this, &QDialog::accept);

    connect(&m_client, &Iec61850Client::stateChanged,
            this, &Iec61850ClientDialog::onClientStateChanged);
    connect(&m_client, &Iec61850Client::eventOccurred,
            this, &Iec61850ClientDialog::onClientEvent);
    connect(&m_client, &Iec61850Client::frameSent, this,
            [this](const QByteArray &raw) { appendFrameToList(ui->lw_frames, raw, true); });
    connect(&m_client, &Iec61850Client::frameReceived, this,
            [this](const QByteArray &raw) { appendFrameToList(ui->lw_frames, raw, false); });
    connect(&m_client, &Iec61850Client::nameListReceived,
            this, &Iec61850ClientDialog::onNameListReceived);
    connect(&m_client, &Iec61850Client::valueRead,
            this, &Iec61850ClientDialog::onValueRead);
    connect(&m_client, &Iec61850Client::writeFinished,
            this, &Iec61850ClientDialog::onWriteFinished);

    onClientStateChanged(Iec61850Client::Disconnected);
    refreshTable();
}

Iec61850ClientDialog::~Iec61850ClientDialog() = default;

void Iec61850ClientDialog::onConnect()
{
    const QString ip = ui->le_ip->text().trimmed();
    if (ip.isEmpty()) {
        QMessageBox::warning(this, "连接", "请输入服务端 IP。");
        return;
    }
    m_client.connectTo(ip, ui->sp_port->value());
}

void Iec61850ClientDialog::onDisconnect()
{
    m_client.disconnect();
}

void Iec61850ClientDialog::onListDomains()
{
    if (!m_client.isAssociated()) {
        QMessageBox::information(this, "获取域列表", "请先建立连接。");
        return;
    }
    if (m_client.requestNameList(QString()))
        setOperationPending(true);
    else
        appendEvent("获取域列表请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onListVars()
{
    const QString domain = ui->cmb_domain->currentText();
    if (!m_client.isAssociated() || domain.isEmpty()) {
        QMessageBox::information(this, "获取变量", "请先连接并选择域。");
        return;
    }
    if (m_client.requestNameList(domain))
        setOperationPending(true);
    else
        appendEvent("获取变量请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onReadSelected()
{
    const QString item = selectedVariable();
    if (item.isEmpty()) {
        QMessageBox::information(this, "读取", "请先选择变量。");
        return;
    }
    const QString domain = ui->cmb_domain->currentText();
    if (domain != m_variableDomain) {
        QMessageBox::information(this, "读取", "当前变量列表不属于所选域，请重新获取变量。");
        return;
    }
    if (m_client.readVariable(domain, item))
        setOperationPending(true);
    else
        appendEvent("读取请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onWriteSelected()
{
    const QString item = selectedVariable();
    if (item.isEmpty()) {
        QMessageBox::information(this, "写入", "请先选择变量。");
        return;
    }
    const QString domain = ui->cmb_domain->currentText();
    if (domain != m_variableDomain) {
        QMessageBox::information(this, "写入", "当前变量列表不属于所选域，请重新获取变量。");
        return;
    }
    const QString text = ui->le_wr_value->text().trimmed();
    QVariant value;
    switch (ui->cmb_wr_type->currentIndex()) {
    case 0:   // 布尔
        if (text == "1" || text.compare("true", Qt::CaseInsensitive) == 0) {
            value = true;
        } else if (text == "0" || text.compare("false", Qt::CaseInsensitive) == 0) {
            value = false;
        } else {
            QMessageBox::warning(this, "写入", "布尔值只允许输入 0、1、false 或 true。");
            return;
        }
        break;
    case 1: { // 浮点
        bool ok = false;
        const double number = text.toDouble(&ok);
        if (!ok || !std::isfinite(number)
            || std::abs(number) > std::numeric_limits<float>::max()) {
            QMessageBox::warning(this, "写入", "请输入有效的单精度浮点数。");
            return;
        }
        value = number;
        break;
    }
    default: { // 整数
        bool ok = false;
        const qlonglong number = text.toLongLong(&ok);
        if (!ok || number < std::numeric_limits<qint32>::min()
            || number > std::numeric_limits<qint32>::max()) {
            QMessageBox::warning(this, "写入", "请输入有效的 32 位有符号整数。");
            return;
        }
        value = static_cast<int>(number);
        break;
    }
    }
    if (m_client.writeVariable(domain, item, value))
        setOperationPending(true);
    else
        appendEvent("写入请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onClientStateChanged(Iec61850Client::State state)
{
    if (ui->lbl_status) {
        switch (state) {
        case Iec61850Client::Associated:
            ui->lbl_status->setText("● 已关联");
            ui->lbl_status->setStyleSheet("color: green; font-weight: bold;");
            break;
        case Iec61850Client::Connecting:
            ui->lbl_status->setText("● 连接中...");
            ui->lbl_status->setStyleSheet("color: orange; font-weight: bold;");
            break;
        default:
            ui->lbl_status->setText("● 已断开");
            ui->lbl_status->setStyleSheet("color: red; font-weight: bold;");
            break;
        }
    }
    const bool assoc = (state == Iec61850Client::Associated);
    const bool connecting = (state == Iec61850Client::Connecting);
    ui->btn_connect->setEnabled(!assoc && !connecting);
    ui->btn_disconnect->setEnabled(assoc || connecting);
    if (!assoc) {
        m_operationPending = false;
        m_variableDomain.clear();
        m_values.clear();
        refreshTable();
    }
    ui->btn_list_domains->setEnabled(assoc && !m_operationPending);
    ui->btn_list_vars->setEnabled(assoc && !m_operationPending);
    ui->btn_read->setEnabled(assoc && !m_operationPending);
    ui->btn_write->setEnabled(assoc && !m_operationPending);
    ui->cmb_domain->setEnabled(assoc && !m_operationPending);
    ui->le_ip->setEnabled(!assoc && !connecting);
    ui->sp_port->setEnabled(!assoc && !connecting);
}

void Iec61850ClientDialog::onClientEvent(const QString &event)
{
    appendEvent(event);
}

void Iec61850ClientDialog::onNameListReceived(const QString &domain,
                                              const QStringList &names, bool complete)
{
    if (domain.isEmpty()) {
        // VMD 域列表
        setOperationPending(false);
        if (!complete) {
            appendEvent("获取域列表失败");
            return;
        }
        ui->cmb_domain->clear();
        ui->cmb_domain->addItems(names);
        appendEvent(QString("获取域列表完成：%1 个域").arg(names.size()));
        return;
    }
    setOperationPending(false);
    if (complete) {
        m_variableDomain = domain;
        m_values.clear();
        for (const QString &n : names)
            m_values.insert(n, QVariant());
        refreshTable();
        appendEvent(QString("域 %1 变量 %2 个").arg(domain).arg(names.size()));
    } else {
        appendEvent(QString("获取域 %1 的变量失败").arg(domain));
    }
}

void Iec61850ClientDialog::onValueRead(const QString &domain, const QString &item, bool ok,
                                       const QVariant &value, const QString &error)
{
    Q_UNUSED(domain);
    setOperationPending(false);
    if (ok) {
        m_values[item] = value;
        refreshTable();
        appendEvent(QString("读取 %1 = %2").arg(item, value.toString()));
    } else {
        appendEvent(QString("读取 %1 失败：%2").arg(item, error));
    }
}

void Iec61850ClientDialog::onWriteFinished(const QString &domain, const QString &item,
                                           bool ok, const QString &error)
{
    Q_UNUSED(domain);
    setOperationPending(false);
    appendEvent(ok ? QString("写入 %1 成功").arg(item)
                   : QString("写入 %1 失败：%2").arg(item, error));
}

void Iec61850ClientDialog::appendEvent(const QString &event)
{
    if (!ui->lw_events)
        return;
    const QString ts = QDateTime::currentDateTime().toString("HH:mm:ss");
    ui->lw_events->addItem(QString("[%1] %2").arg(ts, event));
    if (ui->lw_events->count() > 1000) {
        ui->lw_events->blockSignals(true);
        while (ui->lw_events->count() > 900)
            std::unique_ptr<QListWidgetItem> removed(ui->lw_events->takeItem(0));
        ui->lw_events->blockSignals(false);
    }
    ui->lw_events->scrollToBottom();
}

void Iec61850ClientDialog::refreshTable()
{
    ui->table_vars->setRowCount(0);
    int r = 0;
    for (auto it = m_values.constBegin(); it != m_values.constEnd(); ++it) {
        ui->table_vars->insertRow(r);
        auto nameItem = std::make_unique<QTableWidgetItem>(it.key());
        auto valueItem = std::make_unique<QTableWidgetItem>(it.value().toString());
        ui->table_vars->setItem(r, 0, nameItem.release());
        ui->table_vars->setItem(r, 1, valueItem.release());
        ++r;
    }
}

QString Iec61850ClientDialog::selectedVariable() const
{
    const int row = ui->table_vars->currentRow();
    if (row < 0 || row >= ui->table_vars->rowCount())
        return QString();
    const QTableWidgetItem *item = ui->table_vars->item(row, 0);
    return item ? item->text() : QString();
}

void Iec61850ClientDialog::onDomainChanged(const QString &domain)
{
    // 域切换后旧变量名不可用于新域，必须重新获取变量列表。
    if (domain == m_variableDomain)
        return;
    m_variableDomain.clear();
    m_values.clear();
    refreshTable();
}

void Iec61850ClientDialog::setOperationPending(bool pending)
{
    m_operationPending = pending;
    const bool enabled = m_client.isAssociated() && !pending;
    ui->btn_list_domains->setEnabled(enabled);
    ui->btn_list_vars->setEnabled(enabled);
    ui->btn_read->setEnabled(enabled);
    ui->btn_write->setEnabled(enabled);
    ui->cmb_domain->setEnabled(enabled);
}
