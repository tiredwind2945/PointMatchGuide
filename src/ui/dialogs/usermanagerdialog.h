#pragma once

#include <QDialog>
#include <memory>
#include "ui_usermanagerdialog.h"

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
    std::unique_ptr<Ui::UserManagerDialog> ui;
};
