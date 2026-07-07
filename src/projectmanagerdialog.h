#pragma once

#include <QDialog>
#include <QListWidgetItem>
#include "dbmanager.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class ProjectManagerDialog;
}
QT_END_NAMESPACE

class ProjectManagerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectManagerDialog(QWidget *parent = nullptr);
    ~ProjectManagerDialog();

    int selectedProjectId() const { return m_selectedId; }
    ProjectInfo selectedProject() const { return m_selectedProj; }

private slots:
    void onNewProject();
    void onOpenProject();
    void onDeleteProject();
    void onEditProject();
    void onContextMenu(const QPoint &pos);
    void onDoubleClicked(QListWidgetItem *item);
    void closeEvent(QCloseEvent *event) override;

private:
    void refreshProjectList();
    void showProjectDetail(int index);

    Ui::ProjectManagerDialog *ui;

    QVector<ProjectInfo> m_projects;
    int m_selectedId = 0;
    ProjectInfo m_selectedProj;
};
