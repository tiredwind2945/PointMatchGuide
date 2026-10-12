#pragma once
#include "store/facade/projectsessionrepository.h"
#include "store/metadata/recentprojectrepository.h"
#include "store/metadata/projectoverviewreader.h"
#include "store/facade/projectmaintenancerepository.h"
#include "projectdata/import/projectcreationtask.h"
#include <QFutureWatcher>
#include <QVariantList>
#include <QUrl>
class ImportPageState;
class ProjectManagementState final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool scdBusy READ scdBusy NOTIFY scdChanged)
    Q_PROPERTY(bool scdReady READ scdReady NOTIFY scdChanged)
    Q_PROPERTY(bool scdSelected READ scdSelected NOTIFY scdChanged)
    Q_PROPERTY(QVariantMap scdInformation READ scdInformation NOTIFY scdChanged)
    Q_PROPERTY(QVariantList scdIeds READ scdIeds NOTIFY scdChanged)
    Q_PROPERTY(QString scdRecognitionSummary READ scdRecognitionSummary NOTIFY scdChanged)
    Q_PROPERTY(QString scdError READ scdError NOTIFY scdChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap details READ details NOTIFY previewChanged)
    Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewChanged)
    Q_PROPERTY(QString previewError READ previewError NOTIFY previewChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool creating READ creating NOTIFY changed)
    Q_PROPERTY(bool maintaining READ maintaining NOTIFY changed)
    Q_PROPERTY(bool mutationPending READ mutationPending NOTIFY changed)
    Q_PROPERTY(bool protectsSession READ protectsSession NOTIFY changed)
    Q_PROPERTY(bool canMaintain READ canMaintain NOTIFY previewChanged)
    Q_PROPERTY(int pendingKind READ pendingKind NOTIFY changed)
    Q_PROPERTY(QVariantMap pendingDetails READ pendingDetails NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString historyError READ historyError NOTIFY changed)
    Q_PROPERTY(QVariantList recentProjects READ recentProjects NOTIFY changed)
    Q_PROPERTY(QVariantList modes READ modes CONSTANT)
    Q_PROPERTY(QString parentPath READ parentPath NOTIFY changed)
    Q_PROPERTY(QUrl parentDirectory READ parentDirectory WRITE setParentDirectory NOTIFY changed)
public:
    explicit ProjectManagementState(ImportPageState *imports);
    ~ProjectManagementState()override;
    bool busy()const{return m_busy||m_creating||m_scdBusy||m_maintaining;}
    bool creating()const{return m_creating;}
    bool maintaining() const { return m_maintaining; }
    bool mutationPending() const { return m_pendingKind != 0; }
    bool protectsSession() const { return maintaining() || mutationPending(); }
    bool canMaintain() const;
    int pendingKind() const { return m_pendingKind; }
    QVariantMap pendingDetails() const;
    QString historyError()const{return m_historyError;}
    QString message()const{return m_message;}
    QVariantList recentProjects()const;
    QVariantList modes()const;
    QString parentPath()const{return m_parentDirectory.toLocalFile();}
    QUrl parentDirectory()const{return m_parentDirectory;}
    void setParentDirectory(const QUrl &path);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void createProject(const QString &name,const QString &station,const QString &voltage,const QString &description,const QString &mode,const QVariantList &selectedIeds);
    Q_INVOKABLE void openRecent(const QString &path);
    Q_INVOKABLE void removeRecent(const QString &path);
    Q_INVOKABLE void prepareEdit();
    Q_INVOKABLE void prepareDelete();
    Q_INVOKABLE void cancelMaintenance();
    Q_INVOKABLE void saveEdit(const QString &name, const QString &station, const QString &voltage,
                              const QString &description, const QString &mode);
    Q_INVOKABLE void confirmDelete();
    void remember(const QString &directory);
    Q_INVOKABLE void prepareScd(const QUrl &source);
    Q_INVOKABLE void clearScd();
    bool scdBusy() const { return m_scdBusy; }
    bool scdReady() const { return m_scd.isValid(); }
    bool scdSelected() const { return m_scdSelected; }
    QVariantMap scdInformation() const { return m_scd.information; }
    QVariantList scdIeds() const;
    QString scdRecognitionSummary() const { return m_scd.recognitionSummary; }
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
    bool m_scdSelected = false;
    quint64 m_scdGeneration = 0, m_readScdGeneration = 0;
    void startPreview();
    QFutureWatcher<ProjectMaintenanceSnapshot> m_preview;
    ProjectMaintenanceSnapshot m_previewSnapshot, m_pendingSnapshot;
    QFutureWatcher<ProjectMaintenanceResult> m_maintenance;
    bool m_maintaining = false;
    int m_pendingKind = 0;
    void prepareMaintenance(int kind);
    bool canSubmitMaintenance() const;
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
