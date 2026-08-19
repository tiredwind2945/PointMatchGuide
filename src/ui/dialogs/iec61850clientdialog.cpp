#include "iec61850clientdialog.h"
#include "ui_iec61850clientdialog.h"
#include "ui/simuuihelper.h"

#include <QMessageBox>
#include <QHeaderView>
#include <QDateTime>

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
    m_client.requestNameList(QString());
}

void Iec61850ClientDialog::onListVars()
{
    const QString domain = ui->cmb_domain->currentText();
    if (!m_client.isAssociated() || domain.isEmpty()) {
        QMessageBox::information(this, "获取变量", "请先连接并选择域。");
        return;
    }
    m_client.requestNameList(domain);
}

void Iec61850ClientDialog::onReadSelected()
{
    const QString item = selectedVariable();
    if (item.isEmpty()) {
        QMessageBox::information(this, "读取", "请先选择变量。");
        return;
    }
    m_client.readVariable(ui->cmb_domain->currentText(), item);
}

void Iec61850ClientDialog::onWriteSelected()
{
    const QString item = selectedVariable();
    if (item.isEmpty()) {
        QMessageBox::information(this, "写入", "请先选择变量。");
        return;
    }
    QVariant value;
    switch (ui->cmb_wr_type->currentIndex()) {
    case 0:   // 布尔
        value = QVariant(ui->le_wr_value->text().trimmed() == "1"
                         || ui->le_wr_value->text().trimmed().compare("true", Qt::CaseInsensitive) == 0);
        break;
    case 1:   // 浮点
        value = QVariant(ui->le_wr_value->text().trimmed().toDouble());
        break;
    default:  // 整数
        value = QVariant(ui->le_wr_value->text().trimmed().toInt());
        break;
    }
    m_client.writeVariable(ui->cmb_domain->currentText(), item, value);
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
    ui->btn_list_domains->setEnabled(assoc);
    ui->btn_list_vars->setEnabled(assoc);
    ui->btn_read->setEnabled(assoc);
    ui->btn_write->setEnabled(assoc);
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
        ui->cmb_domain->clear();
        ui->cmb_domain->addItems(names);
        appendEvent(QString("获取域列表完成：%1 个域").arg(names.size()));
        return;
    }
    if (complete) {
        m_values.clear();
        for (const QString &n : names)
            m_values.insert(n, QVariant());
        refreshTable();
        appendEvent(QString("域 %1 变量 %2 个").arg(domain).arg(names.size()));
    }
}

void Iec61850ClientDialog::onValueRead(const QString &domain, const QString &item, bool ok,
                                       const QVariant &value, const QString &error)
{
    Q_UNUSED(domain);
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
            delete ui->lw_events->takeItem(0);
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
        ui->table_vars->setItem(r, 0, new QTableWidgetItem(it.key()));
        ui->table_vars->setItem(r, 1, new QTableWidgetItem(it.value().toString()));
        ++r;
    }
}

QString Iec61850ClientDialog::selectedVariable() const
{
    const int row = ui->table_vars->currentRow();
    if (row < 0 || row >= ui->table_vars->rowCount())
        return QString();
    return ui->table_vars->item(row, 0)->text();
}
