#pragma once

#include <QDialog>
#include <memory>
#include "dbmanager.h"
#include "ui_logindialog.h"

class LoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LoginDialog(QWidget *parent = nullptr);

    UserInfo loggedInUser() const { return m_user; }

private slots:
    void onLogin();

private:
    UserInfo m_user;
    std::unique_ptr<Ui::LoginDialog> ui;
};
