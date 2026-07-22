#include "network_link_test_widget.h"

#include "ui_network_link_test_widget.h"

#include <QDateTime>
#include <QLocale>

NetworkLinkTestWidget::NetworkLinkTestWidget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::NetworkLinkTestWidget)
{
    ui->setupUi(this);

    setConnected(true);
    ui->lbl_status_dot->setStyleSheet("background:#32a852;border-radius:7px;");

    connect(ui->btn_test, &QPushButton::clicked, this, [this]() {
        const QString targetText = ui->cb_target->currentText();
        const QString ipAddress = ui->le_ip->text().trimmed();
        appendLog(QString("[%1] 开始测试，目标：%2，IP：%3")
                      .arg(QDateTime::currentDateTime().toString("hh:mm:ss"))
                      .arg(targetText)
                      .arg(ipAddress));
        emit testRequested(targetText, ipAddress);
    });
}

NetworkLinkTestWidget::~NetworkLinkTestWidget()
{
    delete ui;
}

void NetworkLinkTestWidget::setConnected(bool connected)
{
    ui->lbl_conn_status_value->setText(connected ? QStringLiteral("已连接") : QStringLiteral("未连接"));
    ui->lbl_status_dot->setStyleSheet(connected
                                          ? QStringLiteral("background:#32a852;border-radius:7px;")
                                          : QStringLiteral("background:#d84b4b;border-radius:7px;"));
}

void NetworkLinkTestWidget::setMacAddress(const QString &macAddress)
{
    ui->lbl_mac_value->setText(macAddress);
}

void NetworkLinkTestWidget::setSpeedText(const QString &speedText)
{
    ui->lbl_speed_value->setText(speedText);
}

void NetworkLinkTestWidget::setSendCount(qint64 count)
{
    ui->lbl_send_value->setText(QLocale().toString(count));
}

void NetworkLinkTestWidget::setRecvCount(qint64 count)
{
    ui->lbl_recv_value->setText(QLocale().toString(count));
}

void NetworkLinkTestWidget::setTargetItems(const QStringList &items)
{
    ui->cb_target->clear();
    ui->cb_target->addItems(items);
}

void NetworkLinkTestWidget::setTargetIp(const QString &ip)
{
    ui->le_ip->setText(ip);
}

void NetworkLinkTestWidget::appendLog(const QString &line)
{
    ui->pte_log->append(line);
}

void NetworkLinkTestWidget::clearLog()
{
    ui->pte_log->clear();
}
