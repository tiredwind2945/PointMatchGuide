#pragma once

#include <QDialog>

class QRadioButton;
class QLineEdit;

/// 104 点值发送对话框（静态工厂方法）
class Simu104SendDialog : public QDialog
{
    Q_OBJECT
public:
    /// 创建遥信发送对话框
    static bool sendYX(QWidget *parent, int ioa, bool &outOn);

    /// 创建遥测发送对话框
    static bool sendYC(QWidget *parent, int ioa, float &outValue);
};
