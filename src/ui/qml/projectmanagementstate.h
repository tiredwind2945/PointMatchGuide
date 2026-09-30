#pragma once
#include "store/facade/projectsessionrepository.h"
#include "store/metadata/recentprojectrepository.h"
#include "store/metadata/projectoverviewreader.h"
#include "projectdata/import/projectcreationtask.h"
#include <QFutureWatcher>
#include <QVariantList>
#include <QUrl>
class ImportPageState;
class ProjectManagementState final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool scdBusy READ scdBusy NOTIFY scdChanged)
    Q_PROPERTY(bool scdReady READ scdReady NOTIFY scdChanged)
    Q_PROPERTY(QVariantMap scdInformation READ scdInformation NOTIFY scdChanged)
    Q_PROPERTY(QString scdError READ scdError NOTIFY scdChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap details READ details NOTIFY previewChanged)
    Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewChanged)
    Q_PROPERTY(QString previewError READ previewError NOTIFY previewChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool creating READ creating NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString historyError READ historyError NOTIFY changed)
    Q_PROPERTY(QVariantList recentProjects READ recentProjects NOTIFY changed)
    Q_PROPERTY(QVariantList modes READ modes CONSTANT)
    Q_PROPERTY(QString parentPath READ parentPath NOTIFY changed)
    Q_PROPERTY(QUrl parentDirectory READ parentDirectory WRITE setParentDirectory NOTIFY changed)
public:
    explicit ProjectManagementState(ImportPageState *imports);
    ~ProjectManagementState()override;
    bool busy()const{return m_busy||m_creating||m_scdBusy;}
    bool creating()const{return m_creating;}
    QString historyError()const{return m_historyError;}
    QString message()const{return m_message;}
    QVariantList recentProjects()const;
    QVariantList modes()const;
    QString parentPath()const{return m_parentDirectory.toLocalFile();}
    QUrl parentDirectory()const{return m_parentDirectory;}
    void setParentDirectory(const QUrl &path);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void createProject(const QString &name,const QString &station,const QString &voltage,const QString &description,const QString &mode);
    Q_INVOKABLE void openRecent(const QString &path);
    Q_INVOKABLE void removeRecent(const QString &path);
    void remember(const QString &directory);
    Q_INVOKABLE void prepareScd(const QUrl &source);
    Q_INVOKABLE void clearScd();
    bool scdBusy() const { return m_scdBusy; }
    bool scdReady() const { return m_scd.isValid(); }
    QVariantMap scdInformation() const { return m_scd.information; }
    QString scdError() const { return m_scd.error; }
    Q_INVOKABLE void selectProject(const QString &path);
    QString selectedPath() const { return m_selectedPath; }
    QVariantMap details() const { return m_details; }
    bool previewBusy() const { return m_previewBusy; }
    QString previewError() const { return m_previewError; }
signals:
    void changed();
    void previewChanged();
    void scdChanged();
    void projectCreated(const QString &directory);
private:
    QFutureWatcher<ProjectScdPreview> m_scdReader;
    ProjectScdPreview m_scd;
    bool m_scdBusy = false;
    quint64 m_scdGeneration = 0, m_readScdGeneration = 0;
    void startPreview();
    QFutureWatcher<ProjectImportOverview> m_preview;
    QString m_selectedPath, m_readingPath, m_previewError;
    QVariantMap m_details;
    bool m_previewBusy = false;
    QString configPath()const;
    void readOrRemember(const QString &path);
    ImportPageState *m_imports;
    QFutureWatcher<RecentProjectSnapshot> m_recents;
    QFutureWatcher<NewProjectResult> m_creation;
    QVector<RecentProject> m_projects;
    QStringList m_pendingRemember;
    bool m_busy=false,m_creating=false,m_pendingRefresh=false;
    QString m_message,m_historyError;
    QUrl m_parentDirectory;
};
