#include "filetransferstate.h"
#include "importpagestate.h"
#include "mappingpagestate.h"
#include "bayassignmentstate.h"
#include "preacceptancestate.h"
#include "masterstationcommandstate.h"
#include "filecomparisonstate.h"
#include "filecontentstate.h"
#include "validationpagestate.h"
#include "networkpagestate.h"
#include "simulationpagestate.h"
#include "stationremoteautostate.h"
#include "masterstationpointmatchstate.h"
#include "sequencemanualstate.h"
#include "reportpagestate.h"
#include "projectmanagementstate.h"
#include "masterstationmonitor.h"
#include "pointmatch/common/core/projectmode.h"

#include <QtConcurrentRun>
#include <QDateTime>
#include <QTimeZone>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include "ui/context/workflowprerequisites.h"

QObject *ImportPageState::fileContent() const { return m_fileContent; }

bool ImportPageState::busy() const
{
    return m_busy || (m_projects && (m_projects->creating() || m_projects->protectsSession()))
        || (m_fileContent && m_fileContent->exporting());
}

QObject *ImportPageState::masterMonitor() const { return m_masterMonitor; }

QObject *ImportPageState::projects() const { return m_projects; }

QObject *ImportPageState::report() const { return m_report; }

QObject *ImportPageState::preAcceptance() const {return m_preAcceptance;}
QObject *ImportPageState::mappings() const {return m_mappings;}
QObject *ImportPageState::bays() const {return m_bays;}
QObject *ImportPageState::fileTransfer() const {return m_fileTransfer;}
QObject *ImportPageState::fileComparison() const {return m_fileComparison;}
QObject *ImportPageState::masterPointMatch() const { return m_masterPointMatch; }
QObject *ImportPageState::sequenceManual() const { return m_sequenceManual; }
bool ImportPageState::pointMatchBusy() const { return (m_bays && m_bays->writing()) || (m_fileTransfer && m_fileTransfer->busy()) || (m_preAcceptance && m_preAcceptance->executing()) || (m_mappings && m_mappings->writing()) || (m_fileComparison && m_fileComparison->exporting()) || (m_validation && m_validation->exporting()) || (m_simulation && m_simulation->busy()) || (m_masterPointMatch && m_masterPointMatch->executing()) || (m_sequenceManual && m_sequenceManual->executing()) || (m_fileContent && m_fileContent->exporting()); }

QObject *ImportPageState::simulation() const { return m_simulation; }

QObject *ImportPageState::network() const { return m_network; }

QObject *ImportPageState::validation() const { return m_validation; }

ImportPageState::ImportPageState(QObject *parent, PointMatchTransport *masterTransport, PointMatchTransport *sequenceTransport, PointMatchTransport *preAcceptanceTransport, PointMatchTransport *stationTransport, NetworkFactory networkFactory)
    : QObject(parent), m_fileContent(new FileContentState(this)), m_accounts(new AccountState(this)),
      m_validation(new ValidationPageState(this)), m_network([&] {
          auto *state = networkFactory ? networkFactory(this) : nullptr;
          if (!state) return new NetworkPageState(this);
          if (state->parent() != this) state->setParent(this);
          return state;
      }()), m_simulation(new SimulationPageState(this,nullptr,stationTransport)),
      m_masterPointMatch(new MasterStationPointMatchState(this,masterTransport)),
      m_sequenceManual(new SequenceManualState(this,sequenceTransport)),
      m_preAcceptance(new PreAcceptanceState(this,preAcceptanceTransport)), m_report(new ReportPageState(this)),
      m_projects(new ProjectManagementState(this)), m_masterMonitor(new MasterStationMonitor(this))
{
    const QString savedFolder = QSettings().value(QStringLiteral("ImportDir")).toString();
    const QString initialFolder = QFileInfo(savedFolder).isDir()
        ? savedFolder : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    m_importFolder = QUrl::fromLocalFile(initialFolder);
    connect(m_projects, &ProjectManagementState::projectCreated, this,
            [this](const QString &directory) { m_pendingCreatedProject = directory; });
    connect(this, &ImportPageState::projectChanged, this, &ImportPageState::workflowNavigationChanged);
    connect(m_validation, &ValidationPageState::changed, this, &ImportPageState::workflowNavigationChanged);
    connect(m_simulation, &SimulationPageState::changed, this, &ImportPageState::workflowNavigationChanged);
    connect(m_simulation, &SimulationPageState::changed, this, [this] {
        const bool busy = m_simulation->busy();
        if (busy == m_lastSimulationBusy) return;
        m_lastSimulationBusy = busy;
        emit busyChanged();
    });
    connect(m_masterPointMatch, &MasterStationPointMatchState::changed, this, &ImportPageState::workflowNavigationChanged);
    connect(m_sequenceManual, &SequenceManualState::changed, this, &ImportPageState::workflowNavigationChanged);
    connect(m_preAcceptance, &PreAcceptanceState::changed, this, &ImportPageState::workflowNavigationChanged);
    connect(m_report, &ReportPageState::changed, this, &ImportPageState::workflowNavigationChanged);
    connect(m_network, &NetworkPageState::changed, this, &ImportPageState::workflowNavigationChanged);
    connect(m_preAcceptance,&PreAcceptanceState::changed,this,&ImportPageState::busyChanged);
    connect(qobject_cast<MasterStationCommandState*>(m_masterMonitor->commands()),&MasterStationCommandState::executionObserved,m_preAcceptance,&PreAcceptanceState::commandObserved);
    m_mappings=new MappingPageState(this);m_fileComparison=new FileComparisonState(this);m_fileTransfer=new FileTransferState(this);
    m_bays=new BayAssignmentState(this);
    connect(m_bays,&BayAssignmentState::changed,this,&ImportPageState::busyChanged);
    connect(m_bays,&BayAssignmentState::baysChanged,this,&ImportPageState::projectChanged);
    connect(m_mappings,&MappingPageState::changed,this,&ImportPageState::busyChanged);
    connect(m_mappings,&MappingPageState::mappingsChanged,this,&ImportPageState::projectChanged);
    connect(m_masterPointMatch, &MasterStationPointMatchState::changed, this, &ImportPageState::busyChanged);
    connect(m_sequenceManual, &SequenceManualState::changed, this, &ImportPageState::busyChanged);
    connect(m_network, &NetworkPageState::servicesStopRequested, this, [this]{
        if(projectModeId()==QLatin1String(ProjectMode::kStationRemoteCheck))m_simulation->stopServices();
        else if(projectModeId()==QLatin1String(ProjectMode::kMasterStationSimulation))m_preAcceptance->stopServices();
        else if(projectModeId()==QLatin1String(ProjectMode::kMasterStationPointMatch))m_masterPointMatch->stopServices();
        else if(projectModeId()==QLatin1String(ProjectMode::kSequenceForwarding))m_sequenceManual->stopServices();
    });
    m_accounts->setLogoutGuard([this]{return !hasProject() && !busy() && !m_network->protectsProject() && !pointMatchBusy() && !m_report->busy() && !m_validation->running() && !m_masterMonitor->loading();});
    connect(m_accounts, &AccountState::changed, this, &ImportPageState::busyChanged);
    connect(m_projects, &ProjectManagementState::changed, this, &ImportPageState::busyChanged);
    connect(m_fileContent, &FileContentState::changed, this, &ImportPageState::busyChanged);
    connect(&m_watcher, &QFutureWatcher<ProjectImportOverview>::finished, this, [this] {
        const auto result = m_watcher.result();
        const bool createdProjectOpened = !m_discardResult && result.isValid()
            && result.directory == m_pendingCreatedProject;
        m_pendingCreatedProject.clear();
        if (!m_discardResult) {
            if (result.isValid()) {
                m_overview = result;
                emit projectChanged();
                if (m_recordRecent) emit projectOpened(result.directory);
            } else {
                setError(result.error);
            }
        }
        m_busy = false;
        emit busyChanged();
        if (createdProjectOpened) {
            bool createdWithScd = false;
            for (const auto &file : result.files)
                if (file.value(QStringLiteral("file_type")).toInt() == 1) createdWithScd = true;
            emit importSucceeded(createdWithScd ? QStringLiteral("SCD 导入成功，工程已创建并打开。")
                : QStringLiteral("工程已创建并打开，请导入主站点表。"));
        }
    });
    connect(&m_importWatcher, &QFutureWatcher<CimeImportCompletion>::finished, this, [this] {
        const auto completed = m_importWatcher.result();
        bool showSuccess = false;
        setError({});
        if (completed.result.committed) {
            m_status = QStringLiteral("CIME 导入成功，共 %1 条记录。").arg(completed.result.saved);
            if (completed.overview.isValid()) {
                m_overview = completed.overview;
                emit projectChanged();
                showSuccess = true;
            } else {
                setError(QStringLiteral("导入已提交，但页面刷新失败：%1。请重新刷新工程。").arg(completed.overview.error));
            }
        } else {
            m_status.clear();
            setError(completed.result.error);
        }
        m_importing = false;
        m_busy = false;
        emit statusChanged();
        emit busyChanged();
        if (showSuccess) emit importSucceeded(m_status);
    });
    connect(&m_prepareWatcher, &QFutureWatcher<EngineeringImportPreview>::finished, this, [this] {
        m_preview = m_prepareWatcher.result();
        if (m_preview.isValid()) {
            m_awaitingConfirmation = true;
            m_status = QStringLiteral("解析完成，请确认导入参数；确认前不会修改数据库。");
        } else {
            setError(m_preview.error);
            m_status.clear();
            m_busy = m_importing = false;
        }
        emit previewChanged();
        emit statusChanged();
        emit busyChanged();
    });
    connect(&m_commitWatcher, &QFutureWatcher<EngineeringImportCompletion>::finished, this, [this] {
        const auto completed = m_commitWatcher.result();
        bool showSuccess = false;
        setError({});
        if (completed.result.committed) {
            const QString typeName = m_preview.fileType == 1 ? QStringLiteral("SCD")
                : m_preview.fileType == 2 ? QStringLiteral("RCD") : QStringLiteral("主站点表");
            m_status = QStringLiteral("%1 导入成功，已保存 %2 个%3。").arg(typeName)
                .arg(completed.result.saved)
                .arg(m_preview.fileType == 1 ? QStringLiteral("IED") : QStringLiteral("点位"));
            if (completed.overview.isValid()) {
                m_overview = completed.overview;
                emit projectChanged();
                showSuccess = true;
            } else setError(QStringLiteral("导入已提交，但页面刷新失败：%1。请重新刷新。").arg(completed.overview.error));
        } else {
            m_status.clear();
            setError(completed.result.error);
        }
        m_preview = {};
        m_busy = m_importing = false;
        emit previewChanged();
        emit statusChanged();
        emit busyChanged();
        if (showSuccess) emit importSucceeded(m_status);
    });
}

ImportPageState::~ImportPageState()
{
    // Stop monitor readers/subscriptions before network teardown can emit state changes
    // and before the engineering snapshot members are destroyed.
    delete m_masterMonitor;
    m_masterMonitor = nullptr;
    delete m_bays;m_bays=nullptr;
    delete m_mappings;m_mappings=nullptr;
    delete m_fileTransfer;m_fileTransfer=nullptr;
    delete m_fileComparison;m_fileComparison=nullptr;
    delete m_fileContent; // Finish file snapshots and exports before destroying the session.
    m_fileContent = nullptr;
    delete m_projects;
    m_projects = nullptr;
    delete m_report; // Finish exports before their engineering session is destroyed.
    m_report = nullptr;
    delete m_preAcceptance;m_preAcceptance=nullptr;
    delete m_masterPointMatch; m_masterPointMatch=nullptr;
    delete m_sequenceManual; m_sequenceManual=nullptr;
    delete m_simulation; // Stop the engine while its protocol dependencies still exist.
    m_simulation = nullptr;
    // Reader captures only a path and owns its worker-thread SQL connection.
    // Finish the read before QGuiApplication/SQL plugins are torn down.
    delete m_network;
    m_network = nullptr;
    delete m_validation;
    m_validation = nullptr;
    m_watcher.waitForFinished();
    m_importWatcher.waitForFinished();
    m_prepareWatcher.waitForFinished();
    m_commitWatcher.waitForFinished();
    if (m_prepareWatcher.future().resultCount() > 0)
        EngineeringImportTask::discard(m_prepareWatcher.result().prepared);
}

QString ImportPageState::projectMode() const
{
    if (!hasProject()) return {};
    return ProjectMode::isValid(m_overview.mode)
        ? ProjectMode::displayName(m_overview.mode)
        : QStringLiteral("未知模式（%1）").arg(m_overview.mode);
}

QVariantList ImportPageState::workflowNavigation() const
{
    WorkflowPrerequisites state;
    state.hasProject = hasProject();
    state.mode = projectModeId();
    for (const auto &file : m_overview.files)
        state.fileTypes.insert(file.value("file_type").toInt());
    state.reportAvailable = m_report->hasData();
    state.validationCompleted = m_validation->completed();
    const auto summary = m_report->summary();
    state.executionCompleted = state.reportAvailable && summary.value("total").toInt() > 0
        && summary.value("executed").toInt() == summary.value("total").toInt();
    if(state.mode==QLatin1String(ProjectMode::kStationRemoteCheck)){
        state.executionCompleted=m_simulation->automaticState()->completed();
        state.reportAvailable=state.reportAvailable && state.executionCompleted;
    }
    state.reportExported = !m_report->exportedPath().isEmpty();
    return state.navigation();
}

bool ImportPageState::canImportCime() const
{
    if (!m_accounts->canOperate()) return false;
    for (const auto &file : m_overview.files)
        if (file.value(QStringLiteral("file_type")).toInt() == 1
            && !file.value(QStringLiteral("file_path")).toString().isEmpty()) return true;
    return false;
}

bool ImportPageState::canImportPointTable() const
{
    return m_accounts->canOperate() && hasProject() && (m_overview.mode == QLatin1String(ProjectMode::kMasterStationSimulation) || canImportCime());
}

QVariantList ImportPageState::files() const
{
    QVariantList rows;
    const auto policy = ProjectMode::uiPolicy(projectModeId());
    const bool masterSimulation = policy.simulator104 && !policy.simulator61850;
    const QStringList names{QStringLiteral("SCD"), QStringLiteral("RCD"),
                            QStringLiteral("主站点表"), QStringLiteral("CIME")};
    const QStringList purposes{
        masterSimulation ? QStringLiteral("补充 IED 与站内点位资料") : QStringLiteral("提供 IED 模型与站内点位"),
        masterSimulation ? QStringLiteral("用于与主站点表进行一致性比对") : QStringLiteral("提供远动点位及 SCD 关联"),
        masterSimulation ? QStringLiteral("提供预验收点位与期望信息")
            : policy.backendVerification ? QStringLiteral("作为自动遥信及后台日志核对的点表基准")
                                         : QStringLiteral("提供主站点号、点名与远动点位关联"),
        QStringLiteral("补充 CIME 遥信、遥测资料")};
    const QStringList helpTexts{
        QStringLiteral("SCD 描述站内 IED 及其点位。导入时选择 IED，确认后保存到工程。"),
        QStringLiteral("RCD 描述远动点位。导入时可确认点号偏移。")
            + (masterSimulation ? QString() : QStringLiteral("需先导入 SCD。")),
        QStringLiteral("主站点表支持 XLS / XLSX。导入时确认工作表识别结果与点号偏移。")
            + (masterSimulation ? QString() : QStringLiteral("需先导入 SCD。")),
        QStringLiteral("CIME 导入需先有 SCD。替换后保留历史文件版本；导入点数不代表校验通过。")};
    const QList<bool> required{!masterSimulation, !masterSimulation,
        masterSimulation || policy.backendVerification || policy.masterStationPointMatch || policy.sequenceForwarding, false};
    const QList<int> types = masterSimulation ? QList<int>{4, 2, 1, 3} : QList<int>{1, 2, 4, 3};
    bool hasScd = false;
    bool hasRcd = false;
    QString rcdVersion, rcdHash;
    for (const auto &file : m_overview.files)
        if (file.value(QStringLiteral("file_type")).toInt() == 2) {
            hasRcd = true;
            rcdVersion = file.value(QStringLiteral("version")).toString();
            rcdHash = file.value(QStringLiteral("md5")).toString();
        }
    for (const auto &file : m_overview.files)
        if (file.value(QStringLiteral("file_type")).toInt() == 1
            && !file.value(QStringLiteral("file_path")).toString().isEmpty()) hasScd = true;
    for (int index = 0; index < types.size(); ++index) {
        const int type = types.at(index);
        const int visualIndex = type == 4 ? 2 : type == 3 ? 3 : type - 1;
        QVariantMap row{{QStringLiteral("title"), names.at(visualIndex)},
                        {QStringLiteral("fileType"), type},
                        {QStringLiteral("visualIndex"), visualIndex},
                        {QStringLiteral("required"), required.at(visualIndex)},
                        {QStringLiteral("hasRcd"), hasRcd},
                        {QStringLiteral("purpose"), purposes.at(visualIndex)},
                        {QStringLiteral("help"), helpTexts.at(visualIndex)},
                        {QStringLiteral("loaded"), false},
                        {QStringLiteral("fileName"), QString()},
                        {QStringLiteral("filePath"), QString()},
                        {QStringLiteral("importTime"), QString()},
                        {QStringLiteral("version"), QString()},
                        {QStringLiteral("countsText"), QString()},
                        {QStringLiteral("counts"), QVariantMap()},
                        {QStringLiteral("status"), QStringLiteral("未导入")}};
        for (const auto &file : m_overview.files) {
            if (file.value(QStringLiteral("file_type")).toInt() != type) continue;
            row[QStringLiteral("loaded")] = true;
            row[QStringLiteral("fileName")] = file.value(QStringLiteral("file_name"));
            if (type == 4) {
                const auto name = file.value(QStringLiteral("file_name")).toString();
                const bool generated = name.startsWith(QStringLiteral("RCD生成主站点表-"));
                row[QStringLiteral("generatedMaster")] = generated;
                row[QStringLiteral("generatedMasterStale")] = generated && (!hasRcd || !name.contains(QStringLiteral("-%1-%2.xlsx").arg(rcdVersion, rcdHash)));
            }
            row[QStringLiteral("filePath")] = file.value(QStringLiteral("file_path"));
            row[QStringLiteral("version")] = file.value(QStringLiteral("version"));
            auto time = QDateTime::fromString(file.value(QStringLiteral("create_time")).toString(),
                                             QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            time.setTimeZone(QTimeZone::utc());
            row[QStringLiteral("importTime")] = time.isValid()
                ? time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QStringLiteral("未知时间");
            QStringList counts;
            QVariantMap countValues;
            const auto pointCounts = m_overview.counts.value(type);
            for (auto it = pointCounts.cbegin(); it != pointCounts.cend(); ++it) {
                counts.append(QStringLiteral("%1  %2").arg(it.key()).arg(it.value()));
                countValues.insert(it.key(), it.value());
            }
            row[QStringLiteral("counts")] = countValues;
            row[QStringLiteral("countsText")] = counts.isEmpty() ? QStringLiteral("0 点") : counts.join(QStringLiteral("    /    "));
            // The row represents committed metadata, not a fresh parse or validation result.
            row[QStringLiteral("status")] = QStringLiteral("已导入");
            break;
        }
        QString hint;
        if (!hasProject()) hint = QStringLiteral("请先打开工程。");
        else if (type != 1 && (type == 3 || !masterSimulation) && !hasScd)
            hint = QStringLiteral("请先导入 SCD 文件，再导入 %1。").arg(names.at(visualIndex));
        else if (row.value(QStringLiteral("loaded")).toBool())
            hint = QStringLiteral("重新导入将生成新版本，之后需重新校验。");
        else hint = (required.at(visualIndex) ? QStringLiteral("本模式必需。") : QStringLiteral("本模式可选。"))
                + purposes.at(visualIndex) + QStringLiteral("。");
        row.insert(QStringLiteral("importHint"), hint);
        rows.append(row);
    }
    return rows;
}

QString ImportPageState::importGuidance() const
{
    if (!hasProject()) return QStringLiteral("请先打开工程。");
    QStringList missing;
    for (const auto &value : files()) {
        const auto file = value.toMap();
        if (file.value(QStringLiteral("required")).toBool() && !file.value(QStringLiteral("loaded")).toBool())
            missing.append(file.value(QStringLiteral("title")).toString());
    }
    return missing.isEmpty() ? QStringLiteral("必需资料已导入，可开始静态校验。")
        : QStringLiteral("还需导入：%1；完成后进行静态校验。").arg(missing.join(QStringLiteral("、")));
}

void ImportPageState::setError(const QString &error)
{
    if (m_error == error) return;
    m_error = error;
    emit errorChanged();
}

void ImportPageState::rememberImportSource(const QUrl &sourceFile)
{
    if (!sourceFile.isLocalFile() || !QFileInfo(sourceFile.toLocalFile()).isFile()) return;
    const QUrl folder = QUrl::fromLocalFile(QFileInfo(sourceFile.toLocalFile()).absolutePath());
    const bool changed = folder != m_importFolder;
    m_importFolder = folder;
    QSettings().setValue(QStringLiteral("ImportDir"), folder.toLocalFile());
    if (changed) emit importFolderChanged();
}

void ImportPageState::openProject(const QUrl &directory) { readProject(directory, true); }

bool ImportPageState::canManageProject() const
{ return m_accounts->ready() && !m_accounts->locked() && !m_busy && !m_network->protectsProject() && !pointMatchBusy() && !m_report->exporting() && !m_projects->creating() && !m_projects->maintaining(); }

void ImportPageState::readProject(const QUrl &directory, bool remember)
{
    if (!m_accounts->check(true)) return;
    if (m_network->protectsProject() || pointMatchBusy() || m_report->exporting() || m_projects->creating() || m_projects->protectsSession()) { setError(QStringLiteral("请先停止通信服务，并完成工程维护确认，等待网络、对点、后台验证或导出任务结束，再更换工程数据。")); return; }
    if (m_busy) return;
    if (!directory.isLocalFile()) {
        setError(QStringLiteral("请选择本机工程文件夹。"));
        return;
    }
    setError({});
    m_status.clear();
    emit statusChanged();
    m_discardResult = false;
    m_busy = true;
    emit busyChanged();
    m_recordRecent = remember;
    const QString path = directory.toLocalFile();
    m_watcher.setFuture(QtConcurrent::run([path] { return ProjectOverviewReader::read(path); }));
}

void ImportPageState::refresh()
{
    if (m_network->protectsProject() || pointMatchBusy() || m_report->exporting() || m_projects->creating() || m_projects->protectsSession()) { setError(QStringLiteral("请先停止通信服务，并完成工程维护确认，等待网络、对点、后台验证或导出任务结束，再更换工程数据。")); return; }
    if (hasProject()) readProject(QUrl::fromLocalFile(m_overview.directory), false);
}

void ImportPageState::closeProject()
{
    if (!m_accounts->check(true)) return;
    if (m_network->protectsProject() || pointMatchBusy() || m_report->exporting() || m_projects->creating() || m_projects->protectsSession()) { setError(QStringLiteral("请先停止通信服务，并完成工程维护确认，等待网络、对点、后台验证或导出任务结束，再更换工程数据。")); return; }
    if (m_importing) {
        setError(QStringLiteral("正在导入，请等待完成后关闭工程。"));
        return;
    }
    m_discardResult = true;
    m_overview = {};
    setError({});
    m_status.clear();
    emit statusChanged();
    emit projectChanged();
}

void ImportPageState::importCime(const QUrl &sourceFile)
{
    if (!m_accounts->check()) return;
    if (m_network->protectsProject() || pointMatchBusy() || m_report->exporting() || m_projects->creating() || m_projects->protectsSession()) { setError(QStringLiteral("请先停止通信服务，并完成工程维护确认，等待网络、对点、后台验证或导出任务结束，再更换工程数据。")); return; }
    if (m_busy) return;
    if (!hasProject() || !sourceFile.isLocalFile()) {
        setError(QStringLiteral("请先打开工程并选择本机 CIME 文件。"));
        return;
    }
    if (!canImportCime()) {
        setError(QStringLiteral("请先导入 SCD 文件，再导入 CIME。"));
        return;
    }
    rememberImportSource(sourceFile);
    setError({});
    m_status = QStringLiteral("正在导入 CIME：复制文件、解析并写入数据库…");
    m_activeImportType = 0;
    m_importing = true;
    m_busy = true;
    emit statusChanged();
    emit busyChanged();
    const QString directory = m_overview.directory;
    const QString file = sourceFile.toLocalFile();
    m_importWatcher.setFuture(QtConcurrent::run([directory, file] {
        CimeImportCompletion completed;
        completed.result = CimeImportTask::run(directory, file);
        if (completed.result.committed)
            completed.overview = ProjectOverviewReader::read(directory);
        return completed;
    }));
}

QVariantList ImportPageState::iedChoices() const
{
    QVariantList choices;
    for (const auto &ied : m_preview.ieds)
        choices.append(QVariantMap{{QStringLiteral("name"), ied.name},
                                   {QStringLiteral("description"), ied.description},
                                   {QStringLiteral("addresses"), ied.addresses.join(QStringLiteral(" / "))},
                                   {QStringLiteral("count"), ied.pointCount}});
    return choices;
}

QVariantList ImportPageState::offsetRows() const
{
    QVariantList rows;
    const QStringList titles{QStringLiteral("遥信"), QStringLiteral("遥测"), QStringLiteral("遥控"), QStringLiteral("遥调")};
    for (int index = 0; index < m_preview.pointTypes.size(); ++index) {
        const auto &summary = m_preview.pointTypes.at(index);
        rows.append(QVariantMap{{QStringLiteral("title"), titles.at(index)},
                                {QStringLiteral("count"), summary.pointCount},
                                {QStringLiteral("minimum"), summary.minimumPointNo},
                                {QStringLiteral("offset"), m_preview.offsets.value(index)}});
    }
    return rows;
}

QVariantMap ImportPageState::importImpact() const
{
    return {{QStringLiteral("replacing"), m_preview.replacingCurrent},
            {QStringLiteral("previousFileName"), m_preview.previousFileName},
            {QStringLiteral("previousVersion"), m_preview.previousVersion},
            {QStringLiteral("previousCount"), m_preview.previousCount},
            {QStringLiteral("sourceFileName"), m_preview.sourceFileName},
            {QStringLiteral("parsedCount"), m_preview.parsedCount}};
}

void ImportPageState::prepareImport(int type, const QUrl &sourceFile)
{
    if (!m_accounts->check()) return;
    if (m_network->protectsProject() || pointMatchBusy() || m_report->exporting() || m_projects->creating() || m_projects->protectsSession()) { setError(QStringLiteral("请先停止通信服务，并完成工程维护确认，等待网络、对点、后台验证或导出任务结束，再更换工程数据。")); return; }
    if (m_busy) return;
    if (!hasProject() || !sourceFile.isLocalFile() || (type != 1 && type != 2 && type != 4)) {
        setError(QStringLiteral("请打开工程并选择有效的 SCD、RCD 或主站点表文件。")); return;
    }
    if (type != 1 && !canImportPointTable()) { setError(QStringLiteral("请先导入 SCD 文件。")); return; }
    rememberImportSource(sourceFile);
    setError({});
    m_activeImportType = type;
    m_busy = m_importing = true;
    m_status = QStringLiteral("正在创建稳定副本并解析文件…");
    emit statusChanged();
    emit busyChanged();
    const QString directory = m_overview.directory;
    const QString source = sourceFile.toLocalFile();
    m_prepareWatcher.setFuture(QtConcurrent::run([directory, source, type] {
        return EngineeringImportTask::prepare(directory, source, type);
    }));
}

void ImportPageState::prepareGeneratedMaster()
{
    if (!m_accounts->check()) return;
    if (m_network->protectsProject() || pointMatchBusy() || m_report->exporting() || m_projects->creating() || m_projects->protectsSession()) {
        setError(QStringLiteral("请先停止通信，并等待工程维护、对点及导出任务结束。")); return;
    }
    if (m_busy || !hasProject() || !canImportPointTable()) return;
    setError({});
    m_activeImportType = 4;
    m_busy = m_importing = true;
    m_status = QStringLiteral("正在根据 RCD 生成临时点表…");
    emit statusChanged(); emit busyChanged();
    const QString directory = m_overview.directory;
    m_prepareWatcher.setFuture(QtConcurrent::run([directory] {
        return EngineeringImportTask::prepareGeneratedMaster(directory);
    }));
}

void ImportPageState::confirmImport(const QVariantList &indexes, const QVariantList &values)
{
    if (!m_accounts->check()) return;
    if (!m_awaitingConfirmation || !m_preview.isValid()) return;
    QVector<int> selected, offsets;
    const auto parseIntegers = [](const QVariantList &list, QVector<int> &output) {
        for (const auto &value : list) {
            bool ok = false;
            const int number = value.toString().toInt(&ok);
            if (!ok) return false;
            output.append(number);
        }
        return true;
    };
    if (!parseIntegers(indexes, selected) || !parseIntegers(values, offsets)
        || (m_preview.fileType == 1 && selected.isEmpty())
        || (m_preview.fileType != 1 && offsets.size() != m_preview.pointTypes.size())) {
        setError(QStringLiteral("至少选择一个 IED，偏移量须为有效的 32 位整数。")); return;
    }
    setError({});
    m_awaitingConfirmation = false;
    m_status = QStringLiteral("正在写入数据并重建映射，请等待完成…");
    emit previewChanged();
    emit statusChanged();
    emit busyChanged();
    const auto prepared = m_preview.prepared;
    const QString directory = m_overview.directory;
    m_commitWatcher.setFuture(QtConcurrent::run([prepared, selected, offsets, directory] {
        EngineeringImportCompletion completed;
        completed.result = EngineeringImportTask::commit(prepared, selected, offsets);
        if (completed.result.committed) completed.overview = ProjectOverviewReader::read(directory);
        return completed;
    }));
}

void ImportPageState::cancelImport()
{
    if (!m_awaitingConfirmation) return;
    EngineeringImportTask::discard(m_preview.prepared);
    m_preview = {};
    m_awaitingConfirmation = false;
    m_busy = m_importing = false;
    m_status = QStringLiteral("已取消导入，原数据保持不变。");
    setError({});
    emit previewChanged();
    emit statusChanged();
    emit busyChanged();
}
