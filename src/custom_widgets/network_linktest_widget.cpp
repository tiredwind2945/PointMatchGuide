#include "network_linktest_widget.h"

#include "ui_network_linktest_widget.h"

#include <QDateTime>
#include <QLocale>

Network_LinkTest_Widget::Network_LinkTest_Widget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::Network_LinkTest_Widget)
{
    ui->setupUi(this);

    // 默认先显示在线态，放到主界面里时不会出现空白状态。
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

Network_LinkTest_Widget::~Network_LinkTest_Widget()
{
    delete ui;
}

void Network_LinkTest_Widget::setConnected(bool connected)
{
    ui->lbl_conn_status_value->setText(connected ? QStringLiteral("已连接") : QStringLiteral("未连接"));
    ui->lbl_status_dot->setStyleSheet(connected
                                          ? QStringLiteral("background:#32a852;border-radius:7px;")
                                          : QStringLiteral("background:#d84b4b;border-radius:7px;"));
}

void Network_LinkTest_Widget::setMacAddress(const QString &macAddress)
{
    ui->lbl_mac_value->setText(macAddress);
}

void Network_LinkTest_Widget::setSpeedText(const QString &speedText)
{
    ui->lbl_speed_value->setText(speedText);
}

void Network_LinkTest_Widget::setSendCount(qint64 count)
{
    ui->lbl_send_value->setText(QLocale().toString(count));
}

void Network_LinkTest_Widget::setRecvCount(qint64 count)
{
    ui->lbl_recv_value->setText(QLocale().toString(count));
}

void Network_LinkTest_Widget::setTargetItems(const QStringList &items)
{
    ui->cb_target->clear();
    ui->cb_target->addItems(items);
}

void Network_LinkTest_Widget::setTargetIp(const QString &ip)
{
    ui->le_ip->setText(ip);
}

void Network_LinkTest_Widget::appendLog(const QString &line)
{
    ui->pte_log->append(line);
}

void Network_LinkTest_Widget::clearLog()
{
    ui->pte_log->clear();
}
