#pragma once

#include <QDialog>
#include <QLineEdit>
#include <QComboBox>
#include <QTextEdit>
#include "dbmanager.h"

/// 新建/编辑工程对话框
class ProjectEditDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectEditDialog(QWidget *parent = nullptr);
    explicit ProjectEditDialog(const ProjectInfo &proj, QWidget *parent = nullptr);

    ProjectInfo projectInfo() const;

private slots:
    void onAccept();

private:
    void initUI();

    QLineEdit  *m_editName       = nullptr;
    QLineEdit  *m_editStation    = nullptr;
    QComboBox  *m_cmbVoltage     = nullptr;
    QLineEdit  *m_editManufacturer = nullptr;
    QTextEdit  *m_editDesc       = nullptr;
    ProjectInfo m_origProj;         // 编辑模式下的原始工程数据（用于保留对话框未显示的字段）

    int m_editId = 0;   // 0 = 新建, >0 = 编辑
};
