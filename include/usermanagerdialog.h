#pragma once

#include <QDialog>
#include <QTableWidget>
#include <QPushButton>

class UserManagerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit UserManagerDialog(QWidget *parent = nullptr);

private slots:
    void refreshTable();
    void onAddUser();
    void onDeleteUser();

private:
    QTableWidget *m_table = nullptr;
    QPushButton *m_btnAdd = nullptr;
    QPushButton *m_btnDelete = nullptr;
};
