#include "usermanagerdialog.h"
#include "dbmanager.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QLabel>

UserManagerDialog::UserManagerDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("用户管理");
    setFixedSize(500, 400);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(10);

    auto *titleLabel = new QLabel("用户列表");
    titleLabel->setStyleSheet("font-size: 15px; font-weight: bold; color: #4fc3ff;");
    mainLayout->addWidget(titleLabel);

    // 表格
    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({"ID", "用户名", "角色", "创建时间"});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->setAlternatingRowColors(true);
    mainLayout->addWidget(m_table);

    // 按钮
    auto *btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    m_btnAdd = new QPushButton("新增用户");
    m_btnAdd->setStyleSheet(
        "QPushButton { background-color: #2ecc71; color: white; border: none;"
        "  border-radius: 6px; padding: 8px 16px; font-weight: bold; min-width: 80px; }"
        "QPushButton:hover { background-color: #27ae60; }");
    btnLayout->addWidget(m_btnAdd);

    m_btnDelete = new QPushButton("删除用户");
    m_btnDelete->setStyleSheet(
        "QPushButton { background-color: #e74c3c; color: white; border: none;"
        "  border-radius: 6px; padding: 8px 16px; font-weight: bold; min-width: 80px; }"
        "QPushButton:hover { background-color: #c0392b; }");
    btnLayout->addWidget(m_btnDelete);

    auto *closeBtn = new QPushButton("关  闭");
    closeBtn->setStyleSheet(
        "QPushButton { background-color: #555; color: white; border: none;"
        "  border-radius: 6px; padding: 8px 16px; min-width: 80px; }"
        "QPushButton:hover { background-color: #777; }");
    btnLayout->addWidget(closeBtn);

    btnLayout->addStretch();
    mainLayout->addLayout(btnLayout);

    connect(m_btnAdd, &QPushButton::clicked, this, &UserManagerDialog::onAddUser);
    connect(m_btnDelete, &QPushButton::clicked, this, &UserManagerDialog::onDeleteUser);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    refreshTable();
}

void UserManagerDialog::refreshTable()
{
    auto users = DBManager::instance().getAllUsers();
    m_table->setRowCount(users.size());

    for (int i = 0; i < users.size(); ++i) {
        const auto &u = users[i];
        m_table->setItem(i, 0, new QTableWidgetItem(QString::number(u.id)));
        m_table->setItem(i, 1, new QTableWidgetItem(u.username));
        m_table->setItem(i, 2, new QTableWidgetItem(u.role));
        m_table->setItem(i, 3, new QTableWidgetItem("—"));
    }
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
        QMessageBox::warning(this, "错误", "添加失败，用户名可能已存在");
    }
}

void UserManagerDialog::onDeleteUser()
{
    int row = m_table->currentRow();
    if (row < 0) {
        QMessageBox::warning(this, "提示", "请先选择要删除的用户");
        return;
    }

    int userId = m_table->item(row, 0)->text().toInt();
    QString username = m_table->item(row, 1)->text();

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
        }
    }
}
