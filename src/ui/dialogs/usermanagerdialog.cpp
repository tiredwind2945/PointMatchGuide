#include "usermanagerdialog.h"
#include "store/facade/dbmanager.h"
#include "ui/helpers/simuuihelper.h"

#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>

UserManagerDialog::UserManagerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::UserManagerDialog)
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    // 表格交互配置：QHeaderView 等设置无法在 .ui 中表达，保留在代码中
    ui->table->horizontalHeader()->setStretchLastSection(true);
    ui->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table->setSelectionMode(QAbstractItemView::SingleSelection);
    ui->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table->verticalHeader()->setVisible(false);
    ui->table->setAlternatingRowColors(true);

    connect(ui->addUserBtn, &QPushButton::clicked, this, &UserManagerDialog::onAddUser);
    connect(ui->deleteUserBtn, &QPushButton::clicked, this, &UserManagerDialog::onDeleteUser);
    connect(ui->cancelBtn, &QPushButton::clicked, this, &QDialog::accept);

    refreshTable();
}

void UserManagerDialog::refreshTable()
{
    auto users = DBManager::instance().getAllUsers();
    ui->table->setRowCount(users.size());

    for (int i = 0; i < users.size(); ++i) {
        const auto &u = users[i];
        ui->table->setItem(i, 0, new QTableWidgetItem(QString::number(u.id)));
        ui->table->setItem(i, 1, new QTableWidgetItem(u.username));
        ui->table->setItem(i, 2, new QTableWidgetItem(u.role));
        ui->table->setItem(i, 3, new QTableWidgetItem("—"));
    }
    resizeTableColumnsToContents(ui->table);
}

void UserManagerDialog::onAddUser()
{
    bool ok;
    QString username = QInputDialog::getText(this, "新增用户", "用户名:", QLineEdit::Normal, "", &ok);
    if (!ok || username.trimmed().isEmpty())
        return;

    QString password = QInputDialog::getText(this, "新增用户", "密码:", QLineEdit::Password, "", &ok);
    if (!ok || password.isEmpty())
        return;

    QStringList roles = {"管理员", "操作员", "只读用户"};
    QString role = QInputDialog::getItem(this, "新增用户", "角色:", roles, 1, false, &ok);
    if (!ok)
        return;

    if (DBManager::instance().addUser(username.trimmed(), password, role)) {
        refreshTable();
        QMessageBox::information(this, "提示", "用户添加成功");
    } else {
        QMessageBox::warning(this, "错误",
            "添加失败。请确认用户名未重复，且密码至少10个字符并同时包含字母和数字。");
    }
}

void UserManagerDialog::onDeleteUser()
{
    int row = ui->table->currentRow();
    if (row < 0) {
        QMessageBox::warning(this, "提示", "请先选择要删除的用户");
        return;
    }

    int userId = ui->table->item(row, 0)->text().toInt();
    QString username = ui->table->item(row, 1)->text();

    // 禁止删除最后一个管理员
    auto users = DBManager::instance().getAllUsers();
    if (users.size() <= 1) {
        QMessageBox::warning(this, "提示", "至少保留一个用户");
        return;
    }

    auto ret = QMessageBox::question(this, "确认删除",
        QString("确定要删除用户 \"%1\" 吗？").arg(username),
        QMessageBox::Yes | QMessageBox::No);

    if (ret == QMessageBox::Yes) {
        if (DBManager::instance().deleteUser(userId)) {
            refreshTable();
            QMessageBox::information(this, "提示", "用户已删除");
        } else {
            QMessageBox::warning(this, "错误", "不能删除当前登录用户");
        }
    }
}
