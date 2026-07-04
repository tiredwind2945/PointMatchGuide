#include "logindialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QMessageBox>
#include <QApplication>
#include <QPixmap>

LoginDialog::LoginDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("用户登录 - 自动对点向导");
    setFixedSize(360, 240);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(12);
    mainLayout->setContentsMargins(30, 20, 30, 20);

    // 标题
    auto *titleLabel = new QLabel("自动对点向导 - 用户登录");
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setStyleSheet("font-size: 16px; font-weight: bold; color: #4fc3ff;");
    mainLayout->addWidget(titleLabel);

    // 表单
    auto *formLayout = new QFormLayout();
    formLayout->setSpacing(8);

    m_usernameEdit = new QLineEdit();
    m_usernameEdit->setPlaceholderText("请输入用户名");
    m_usernameEdit->setStyleSheet("padding: 6px;");
    formLayout->addRow("用户名:", m_usernameEdit);

    m_passwordEdit = new QLineEdit();
    m_passwordEdit->setPlaceholderText("请输入密码");
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_passwordEdit->setStyleSheet("padding: 6px;");
    formLayout->addRow("密  码:", m_passwordEdit);

    mainLayout->addLayout(formLayout);

    // 状态提示
    m_statusLabel = new QLabel();
    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setStyleSheet("color: #ff6b6b; font-size: 12px;");
    mainLayout->addWidget(m_statusLabel);

    // 按钮
    auto *btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    auto *loginBtn = new QPushButton("登  录");
    loginBtn->setFixedWidth(100);
    loginBtn->setDefault(true);
    loginBtn->setStyleSheet(
        "QPushButton { background-color: #2f6db5; color: white; border: none;"
        "  border-radius: 6px; padding: 8px 16px; font-weight: bold; }"
        "QPushButton:hover { background-color: #3f82d9; }");
    btnLayout->addWidget(loginBtn);

    auto *cancelBtn = new QPushButton("取  消");
    cancelBtn->setFixedWidth(100);
    cancelBtn->setStyleSheet(
        "QPushButton { background-color: #555; color: white; border: none;"
        "  border-radius: 6px; padding: 8px 16px; }"
        "QPushButton:hover { background-color: #777; }");
    btnLayout->addWidget(cancelBtn);

    btnLayout->addStretch();
    mainLayout->addLayout(btnLayout);

    connect(loginBtn, &QPushButton::clicked, this, &LoginDialog::onLogin);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_passwordEdit, &QLineEdit::returnPressed, this, &LoginDialog::onLogin);
    connect(m_usernameEdit, &QLineEdit::returnPressed, [this]() { m_passwordEdit->setFocus(); });
}

void LoginDialog::onLogin()
{
    QString username = m_usernameEdit->text().trimmed();
    QString password = m_passwordEdit->text();

    if (username.isEmpty() || password.isEmpty()) {
        m_statusLabel->setText("请输入用户名和密码");
        return;
    }

    UserInfo user;
    if (DBManager::instance().login(username, password, &user)) {
        m_user = user;
        accept();
    } else {
        m_statusLabel->setText("用户名或密码错误");
        m_passwordEdit->clear();
        m_passwordEdit->setFocus();
    }
}
