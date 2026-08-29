#include "protocol61850dialog.h"

#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QIntValidator>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPushButton>
#include <QDialogButtonBox>

Protocol61850Dialog::Protocol61850Dialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("61850 协议配置");

    m_versionCmb = new QComboBox(this);
    m_versionCmb->addItem("Edition 1");
    m_versionCmb->addItem("Edition 2");

    m_portLe = new QLineEdit("102", this);
    m_portLe->setValidator(new QIntValidator(1, 65535, this));

    m_gooseChk = new QCheckBox("启用GOOSE发布", this);
    m_svChk    = new QCheckBox("启用SV发布", this);
    m_remoteDeviceClientIpLe = new QLineEdit(this);
    m_monitoringBackendClientIpLe = new QLineEdit(this);
    m_requireDualClientReportChk = new QCheckBox(
        "转发要求远动机和监控后台均已启用报告", this);
    auto *form = new QFormLayout;
    form->addRow("协议版本：", m_versionCmb);
    form->addRow("端口：", m_portLe);
    form->addRow("远动机 Client IP：", m_remoteDeviceClientIpLe);
    form->addRow("监控后台 Client IP：", m_monitoringBackendClientIpLe);

    auto *chkLayout = new QHBoxLayout;
    chkLayout->addWidget(m_gooseChk);
    chkLayout->addStretch();
    chkLayout->addWidget(m_svChk);
    form->addRow("发布：", chkLayout);
    form->addRow("双 Client：", m_requireDualClientReportChk);

    auto *btnBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(btnBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(btnBox);

    setFixedWidth(440);
}

QString Protocol61850Dialog::version() const
{
    return m_versionCmb->currentText();
}

void Protocol61850Dialog::setVersion(const QString &v)
{
    int idx = m_versionCmb->findText(v);
    m_versionCmb->setCurrentIndex(idx >= 0 ? idx : 0);
}

int Protocol61850Dialog::mmsPort() const
{
    return m_portLe->text().trimmed().toInt();
}

void Protocol61850Dialog::setMmsPort(int port)
{
    m_portLe->setText(QString::number(port));
}

bool Protocol61850Dialog::gooseEnabled() const
{
    return m_gooseChk->isChecked();
}

void Protocol61850Dialog::setGooseEnabled(bool on)
{
    m_gooseChk->setChecked(on);
}

bool Protocol61850Dialog::svEnabled() const
{
    return m_svChk->isChecked();
}

void Protocol61850Dialog::setSvEnabled(bool on)
{
    m_svChk->setChecked(on);
}

QString Protocol61850Dialog::remoteDeviceClientIp() const
{
    return m_remoteDeviceClientIpLe->text().trimmed();
}

void Protocol61850Dialog::setRemoteDeviceClientIp(const QString &ip)
{
    m_remoteDeviceClientIpLe->setText(ip.trimmed());
}

QString Protocol61850Dialog::monitoringBackendClientIp() const
{
    return m_monitoringBackendClientIpLe->text().trimmed();
}

void Protocol61850Dialog::setMonitoringBackendClientIp(const QString &ip)
{
    m_monitoringBackendClientIpLe->setText(ip.trimmed());
}

bool Protocol61850Dialog::requireDualClientReport() const
{
    return m_requireDualClientReportChk->isChecked();
}

void Protocol61850Dialog::setRequireDualClientReport(bool required)
{
    m_requireDualClientReportChk->setChecked(required);
}
