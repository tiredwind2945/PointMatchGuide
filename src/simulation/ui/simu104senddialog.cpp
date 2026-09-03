#include "simulation/ui/simu104senddialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QLineEdit>
#include <QPushButton>
#include <QIntValidator>
#include <QDoubleValidator>

// ================= 遥信发送 =================
bool Simu104SendDialog::sendYX(QWidget *parent, int ioa, bool &outOn)
{
    QDialog dlg(parent);
    dlg.setWindowTitle("发送遥信");
    dlg.setMinimumWidth(220);

    auto *layout = new QVBoxLayout(&dlg);

    auto *lbl = new QLabel(QString("IOA: %1\n发送值：").arg(ioa));
    layout->addWidget(lbl);

    auto *rbOn  = new QRadioButton("合");
    auto *rbOff = new QRadioButton("分");
    rbOn->setChecked(true);
    layout->addWidget(rbOn);
    layout->addWidget(rbOff);

    auto *btnLayout = new QHBoxLayout;
    auto *btnSend   = new QPushButton("发送");
    auto *btnCancel = new QPushButton("取消");
    btnLayout->addWidget(btnSend);
    btnLayout->addWidget(btnCancel);
    layout->addLayout(btnLayout);

    QObject::connect(btnSend, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted)
        return false;

    outOn = rbOn->isChecked();
    return true;
}

// ================= 遥测发送 =================
bool Simu104SendDialog::sendYC(QWidget *parent, int ioa, float &outValue)
{
    QDialog dlg(parent);
    dlg.setWindowTitle("发送遥测");
    dlg.setMinimumWidth(240);

    auto *layout = new QVBoxLayout(&dlg);

    auto *lbl = new QLabel(QString("IOA: %1\n发送值：").arg(ioa));
    layout->addWidget(lbl);

    auto *leValue = new QLineEdit;
    leValue->setValidator(new QDoubleValidator(-100000, 100000, 3, &dlg));
    leValue->setText("0.00");
    layout->addWidget(leValue);

    auto *btnLayout = new QHBoxLayout;
    auto *btnSend   = new QPushButton("发送");
    auto *btnCancel = new QPushButton("取消");
    btnLayout->addWidget(btnSend);
    btnLayout->addWidget(btnCancel);
    layout->addLayout(btnLayout);

    QObject::connect(btnSend, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted)
        return false;

    outValue = leValue->text().toFloat();
    return true;
}
