#include "logindialog.h"
#include "ui_logindialog.h"

LoginDialog::LoginDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::LoginDialog>())
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    connect(ui->loginBtn, &QPushButton::clicked, this, &LoginDialog::onLogin);
    connect(ui->cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(ui->passwordEdit, &QLineEdit::returnPressed, this, &LoginDialog::onLogin);
    connect(ui->usernameEdit, &QLineEdit::returnPressed, [this]() { ui->passwordEdit->setFocus(); });
}

LoginDialog::~LoginDialog() = default;

void LoginDialog::onLogin()
{
    QString username = ui->usernameEdit->text().trimmed();
    QString password = ui->passwordEdit->text();

    if (username.isEmpty() || password.isEmpty()) {
        ui->statusLabel->setText("请输入用户名和密码");
        return;
    }

    UserInfo user;
    if (DBManager::instance().login(username, password, &user)) {
        m_user = user;
        accept();
    } else {
        ui->statusLabel->setText("用户名或密码错误");
        ui->passwordEdit->clear();
        ui->passwordEdit->setFocus();
    }
}
