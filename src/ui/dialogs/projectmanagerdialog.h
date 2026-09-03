#pragma once

#include <QDialog>
#include <QListWidgetItem>
#include <QDir>

class QCloseEvent;

QT_BEGIN_NAMESPACE
namespace Ui {
class ProjectManagerDialog;
}
QT_END_NAMESPACE

class ProjectManagerDialog : public QDialog
{
    Q_OBJECT
public:
    /// 标题栏关闭使用独立结果码，与“进入主界面”的 Rejected 语义区分。
    enum DialogResult {
        ExitApplication = QDialog::Rejected + 2
    };

    explicit ProjectManagerDialog(QWidget *parent = nullptr);
    ~ProjectManagerDialog();

    QString selectedProjectPath() const { return m_selectedPath; }
    QString selectedProjectName() const { return m_selectedName; }

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onNewProject();
    void onOpenProject();
    void onDeleteProject();
    void onDeleteProjectFiles();
    void onEditProject();
    void onBrowseProject();
    void onRefreshProjects();
    void onContextMenu(const QPoint &pos);
    void onDoubleClicked(QListWidgetItem *item);

private:
    void refreshProjectList();
    void refreshProjectsButtonIcon();
    void showProjectDetail(int index);
    bool createProjectDir(const QString &parentDir, const QString &projectName);

    Ui::ProjectManagerDialog *ui;

    struct ProjectItem {
        QString name;
        QString path;       // 工程目录绝对路径
        QString stationName;
        QString voltageLevel;
        QString description;
        QString createTime;
        QString mode;       // 对点模式标识（ProjectMode 常量）
    };
    QVector<ProjectItem> m_projects;
    QString m_selectedPath;
    QString m_selectedName;
};
