#pragma once

#include <QDialog>
#include <QListWidgetItem>
#include <QDir>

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

    QString selectedProjectPath() const { return m_selectedPath; }
    QString selectedProjectName() const { return m_selectedName; }

private slots:
    void onNewProject();
    void onOpenProject();
    void onDeleteProject();
    void onEditProject();
    void onBrowseProject();
    void onContextMenu(const QPoint &pos);
    void onDoubleClicked(QListWidgetItem *item);
    void closeEvent(QCloseEvent *event) override;

private:
    void refreshProjectList();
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
        QString mode;       // 对点模式标识（ProjectMode 常量，可为空=旧工程）
    };
    QVector<ProjectItem> m_projects;
    QString m_selectedPath;
    QString m_selectedName;
};
