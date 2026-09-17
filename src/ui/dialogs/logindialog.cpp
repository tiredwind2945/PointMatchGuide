#include "logindialog.h"
#include "ui_logindialog.h"
#include "store/metadata/passwordsecurity.h"

#include <QComboBox>
#include <QInputDialog>
#include <QMessageBox>

LoginDialog::LoginDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::LoginDialog>())
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    const auto users = DBManager::instance().getAllUsers();
    for (const UserInfo &user : users) {
        if (!user.enabled)
            continue;
        ui->cmb_username->addItem(
            QStringLiteral("%1  ·  %2").arg(user.username, user.role), user.username);
    }

    const bool hasAvailableUser = ui->cmb_username->count() > 0;
    ui->cmb_username->setEnabled(hasAvailableUser);
    ui->le_password->setEnabled(hasAvailableUser);
    ui->btn_login->setEnabled(hasAvailableUser);
    if (hasAvailableUser) {
        ui->le_password->setFocus();
    } else {
        ui->lbl_status->setText(QStringLiteral("没有可登录的用户，请检查配置数据库"));
    }

    connect(ui->btn_login, &QPushButton::clicked, this, &LoginDialog::onLogin);
    connect(ui->btn_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ui->le_password, &QLineEdit::returnPressed, this, &LoginDialog::onLogin);
    connect(ui->cmb_username, QOverload<int>::of(&QComboBox::activated), this,
            [this] {
                ui->lbl_status->clear();
                ui->le_password->clear();
                ui->le_password->setFocus();
            });
    connect(ui->le_password, &QLineEdit::textChanged, this,
            [this] { ui->lbl_status->clear(); });
}

LoginDialog::~LoginDialog() = default;

void LoginDialog::onLogin()
{
    const QString username = ui->cmb_username->currentData().toString();
    const QString password = ui->le_password->text();

    if (username.isEmpty() || password.isEmpty()) {
        ui->lbl_status->setText(QStringLiteral("请选择用户并输入密码"));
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
                    ui->lbl_status->setText(QStringLiteral("必须修改初始密码后才能进入系统"));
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
        ui->lbl_status->setText(QStringLiteral("用户名或密码错误"));
        ui->le_password->clear();
        ui->le_password->setFocus();
    }
}
