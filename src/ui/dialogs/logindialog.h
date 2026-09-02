#pragma once

#include <QDialog>
#include <memory>
#include "store/facade/dbmanager.h"

namespace Ui { class LoginDialog; }

class LoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LoginDialog(QWidget *parent = nullptr);
    ~LoginDialog() override;

    UserInfo loggedInUser() const { return m_user; }

private slots:
    void onLogin();

private:
    UserInfo m_user;
    std::unique_ptr<Ui::LoginDialog> ui;
};
