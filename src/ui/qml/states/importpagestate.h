#pragma once

#include "store/metadata/projectoverviewreader.h"
#include "projectdata/import/cimeimporttask.h"
#include "projectdata/import/engineeringimporttask.h"
#include "accountstate.h"
#include <QFutureWatcher>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <functional>

class ValidationPageState;
class NetworkPageState;
class PointMatchTransport;
class SimulationPageState;
class MasterStationPointMatchState;
class SequenceManualState;
class ReportPageState;
class ProjectManagementState;
class MasterStationMonitor;
class FileContentState;
class MappingPageState;
class BayAssignmentState;
class PreAcceptanceState;
class FileComparisonState;
class FileTransferState;

struct CimeImportCompletion
{
    CimeImportResult result;
    ProjectImportOverview overview;
};
struct EngineeringImportCompletion
{
    EngineeringImportResult result;
    ProjectImportOverview overview;
};

/// QML 导入页编排：异步读取 Store 快照，仅向界面发布值对象。
class ImportPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject* preAcceptance READ preAcceptance CONSTANT)
    Q_PROPERTY(QObject* mappings READ mappings CONSTANT)
    Q_PROPERTY(QObject* bays READ bays CONSTANT)
    Q_PROPERTY(QObject* fileTransfer READ fileTransfer CONSTANT)
    Q_PROPERTY(QObject* fileComparison READ fileComparison CONSTANT)
    Q_PROPERTY(QObject* fileContent READ fileContent CONSTANT)
    Q_PROPERTY(QObject* accounts READ accounts CONSTANT)
    Q_PROPERTY(QObject* masterMonitor READ masterMonitor CONSTANT)
    Q_PROPERTY(QObject* projects READ projects CONSTANT)
    Q_PROPERTY(QObject* report READ report CONSTANT)
    Q_PROPERTY(QObject* simulation READ simulation CONSTANT)
    Q_PROPERTY(QObject* masterPointMatch READ masterPointMatch CONSTANT)
    Q_PROPERTY(QObject* sequenceManual READ sequenceManual CONSTANT)
    Q_PROPERTY(bool pointMatchBusy READ pointMatchBusy NOTIFY busyChanged)
    Q_PROPERTY(QObject* network READ network CONSTANT)
    Q_PROPERTY(QObject* validation READ validation CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool importing READ importing NOTIFY busyChanged)
    Q_PROPERTY(bool scdLoading READ scdLoading NOTIFY busyChanged)
    Q_PROPERTY(bool canImportPointTable READ canImportPointTable NOTIFY projectChanged)
    Q_PROPERTY(bool canImportCime READ canImportCime NOTIFY projectChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QUrl importFolder READ importFolder NOTIFY importFolderChanged)
    Q_PROPERTY(bool awaitingConfirmation READ awaitingConfirmation NOTIFY previewChanged)
    Q_PROPERTY(int pendingType READ pendingType NOTIFY previewChanged)
    Q_PROPERTY(bool generatedMasterPreview READ generatedMasterPreview NOTIFY previewChanged)
    Q_PROPERTY(QVariantList iedChoices READ iedChoices NOTIFY previewChanged)
    Q_PROPERTY(QVariantList offsetRows READ offsetRows NOTIFY previewChanged)
    Q_PROPERTY(QString recognitionSummary READ recognitionSummary NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap importImpact READ importImpact NOTIFY previewChanged)
    Q_PROPERTY(bool hasProject READ hasProject NOTIFY projectChanged)
    Q_PROPERTY(QString projectName READ projectName NOTIFY projectChanged)
    Q_PROPERTY(QString projectDirectory READ projectDirectory NOTIFY projectChanged)
    Q_PROPERTY(QString projectModeId READ projectModeId NOTIFY projectChanged)
    Q_PROPERTY(QString projectMode READ projectMode NOTIFY projectChanged)
    Q_PROPERTY(QVariantList files READ files NOTIFY projectChanged)
    Q_PROPERTY(QString importGuidance READ importGuidance NOTIFY projectChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList workflowNavigation READ workflowNavigation NOTIFY workflowNavigationChanged)
public:
    // 工厂创建的网络状态以传入的工程状态为 QObject 父对象。
    using NetworkFactory = std::function<NetworkPageState *(ImportPageState *)>;
    explicit ImportPageState(QObject *parent = nullptr, PointMatchTransport *masterTransport = nullptr, PointMatchTransport *sequenceTransport = nullptr, PointMatchTransport *preAcceptanceTransport = nullptr, PointMatchTransport *stationTransport = nullptr, NetworkFactory networkFactory = {});
    ~ImportPageState() override;
    AccountState *accounts() const { return m_accounts; }
    QObject *preAcceptance() const;
    QObject *mappings() const;
    QObject *bays() const;
    QObject *fileTransfer() const;
    QObject *fileComparison() const;
    QObject *fileContent() const;
    QObject *validation() const;
    QObject *network() const;
    QObject *simulation() const;
    QObject *masterPointMatch() const;
    QObject *sequenceManual() const;
    bool pointMatchBusy() const;
    QObject *report() const;
    QObject *projects() const;
    QObject *masterMonitor() const;
    bool canManageProject() const;
    bool busy() const;
    bool importing() const { return m_importing; }
    bool scdLoading() const { return m_importing && !m_awaitingConfirmation && m_activeImportType == 1; }
    bool canImportCime() const;
    bool canImportPointTable() const;
    QString status() const { return m_status; }
    QUrl importFolder() const { return m_importFolder; }
    void rememberImportSource(const QUrl &sourceFile);
    bool awaitingConfirmation() const { return m_awaitingConfirmation; }
    int pendingType() const { return m_preview.fileType; }
    bool generatedMasterPreview() const { return m_preview.generatedFromRcd; }
    QVariantList iedChoices() const;
    QVariantList offsetRows() const;
    QString recognitionSummary() const { return m_preview.recognitionSummary; }
    QVariantMap importImpact() const;
    bool hasProject() const { return m_overview.isValid(); }
    QString projectName() const { return m_overview.name; }
    QString projectDirectory() const { return m_overview.directory; }
    QString projectMode() const;
    QString projectModeId() const { return m_overview.mode; }
    QVariantList files() const;
    QString importGuidance() const;
    QString error() const { return m_error; }
    QVariantList workflowNavigation() const;
    Q_INVOKABLE void openProject(const QUrl &directory);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void closeProject();
    Q_INVOKABLE void importCime(const QUrl &sourceFile);
    Q_INVOKABLE void prepareImport(int fileType, const QUrl &sourceFile);
    Q_INVOKABLE void prepareGeneratedMaster();
    Q_INVOKABLE void confirmImport(const QVariantList &iedIndexes, const QVariantList &offsets);
    Q_INVOKABLE void cancelImport();
signals:
    void busyChanged();
    void projectChanged();
    void projectOpened(const QString &directory);
    void errorChanged();
    void statusChanged();
    void importFolderChanged();
    void importSucceeded(const QString &details);
    void previewChanged();
    void workflowNavigationChanged();
private:
    MappingPageState *m_mappings=nullptr;
    BayAssignmentState *m_bays=nullptr;
    FileComparisonState *m_fileComparison=nullptr;
    FileTransferState *m_fileTransfer=nullptr;
    FileContentState *m_fileContent;
    AccountState *m_accounts;
    ValidationPageState *m_validation;
    NetworkPageState *m_network;
    SimulationPageState *m_simulation;
    MasterStationPointMatchState *m_masterPointMatch;
    SequenceManualState *m_sequenceManual;
    PreAcceptanceState *m_preAcceptance=nullptr;
    ReportPageState *m_report;
    ProjectManagementState *m_projects=nullptr;
    MasterStationMonitor *m_masterMonitor;
    void readProject(const QUrl &directory, bool remember);
    bool m_recordRecent = false;
    void setError(const QString &error);
    QFutureWatcher<ProjectImportOverview> m_watcher;
    QFutureWatcher<CimeImportCompletion> m_importWatcher;
    QFutureWatcher<EngineeringImportPreview> m_prepareWatcher;
    QFutureWatcher<EngineeringImportCompletion> m_commitWatcher;
    EngineeringImportPreview m_preview;
    ProjectImportOverview m_overview;
    QString m_error;
    QString m_status;
    QUrl m_importFolder;
    QString m_pendingCreatedProject;
    bool m_busy = false;
    bool m_lastSimulationBusy = false;
    bool m_importing = false;
    bool m_awaitingConfirmation = false;
    int m_activeImportType = 0;
    bool m_discardResult = false;
};
