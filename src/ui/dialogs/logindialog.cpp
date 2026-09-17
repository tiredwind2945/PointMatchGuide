#include "logindialog.h"
#include "ui_logindialog.h"
#include "store/metadata/passwordsecurity.h"

#include <QInputDialog>
#include <QMessageBox>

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
        if (user.mustChangePassword) {
            while (true) {
                bool ok = false;
                const QString newPassword = QInputDialog::getText(
                    this, QStringLiteral("首次登录修改密码"),
                    QStringLiteral("初始密码仅用于首次登录，请设置新密码："),
                    QLineEdit::Password, QString(), &ok);
                if (!ok) {
                    ui->statusLabel->setText(QStringLiteral("必须修改初始密码后才能进入系统"));
                    return;
                }
                QString passwordError;
                if (!PasswordSecurity::validateNewPassword(newPassword, &passwordError)) {
                    QMessageBox::warning(this, QStringLiteral("密码不符合要求"), passwordError);
                    continue;
                }
                const QString repeatedPassword = QInputDialog::getText(
                    this, QStringLiteral("确认新密码"), QStringLiteral("请再次输入新密码："),
                    QLineEdit::Password, QString(), &ok);
                if (!ok)
                    return;
                if (newPassword != repeatedPassword) {
                    QMessageBox::warning(this, QStringLiteral("密码不一致"),
                                         QStringLiteral("两次输入的新密码不一致。"));
                    continue;
                }
                if (!DBManager::instance().changeCurrentPassword(newPassword)) {
                    QMessageBox::warning(this, QStringLiteral("修改失败"),
                                         QStringLiteral("新密码保存失败，请重试。"));
                    continue;
                }
                user.mustChangePassword = false;
                break;
            }
        }
        m_user = user;
        accept();
    } else {
        ui->statusLabel->setText("用户名或密码错误");
        ui->passwordEdit->clear();
        ui->passwordEdit->setFocus();
    }
}
