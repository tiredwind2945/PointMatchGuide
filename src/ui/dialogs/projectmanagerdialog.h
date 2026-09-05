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
    /// 标题栏关闭表示退出应用；Esc 取消同样不会进入主页。
    enum DialogResult {
        ExitApplication = QDialog::Rejected + 2
    };

    explicit ProjectManagerDialog(QWidget *parent = nullptr);
    ~ProjectManagerDialog();

    QString selectedProjectPath() const { return m_selectedPath; }
    QString selectedProjectName() const { return m_selectedName; }

signals:
    void allAppsRequested();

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
    void openSelectedProject(const QString &path, const QString &name);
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
