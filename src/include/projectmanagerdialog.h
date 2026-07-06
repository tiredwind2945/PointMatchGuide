#pragma once

#include <QDialog>
#include <QListWidget>
#include <QLabel>
#include <QPushButton>
#include "dbmanager.h"

/// VS2022 风格项目管理器
class ProjectManagerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectManagerDialog(QWidget *parent = nullptr);

    int selectedProjectId() const { return m_selectedId; }
    ProjectInfo selectedProject() const { return m_selectedProj; }

private slots:
    void onProjectSelected();
    void onNewProject();
    void onOpenProject();
    void onDeleteProject();
    void onDoubleClicked(QListWidgetItem *item);

private:
    void initUI();
    void refreshProjectList();
    void showProjectDetail(int index);

    // 左侧
    QListWidget *m_projectList = nullptr;
    QPushButton *m_btnNew      = nullptr;
    QPushButton *m_btnOpen     = nullptr;

    // 右侧详情
    QLabel *m_lblTitle       = nullptr;
    QLabel *m_lblStation     = nullptr;
    QLabel *m_lblVoltage     = nullptr;
    QLabel *m_lblManufacturer = nullptr;
    QLabel *m_lblDesc        = nullptr;
    QLabel *m_lblScdPath     = nullptr;
    QLabel *m_lblRcdPath     = nullptr;
    QLabel *m_lblCimePath    = nullptr;
    QLabel *m_lblCreateTime  = nullptr;
    QPushButton *m_btnDelete = nullptr;
    QPushButton *m_btnConfirm = nullptr;

    QVector<ProjectInfo> m_projects;
    int m_selectedId = 0;
    ProjectInfo m_selectedProj;
};
