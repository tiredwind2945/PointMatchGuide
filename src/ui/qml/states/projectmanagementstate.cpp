#include "projectmanagementstate.h"
#include "importpagestate.h"
#include "pointmatch/common/core/projectmode.h"
#include "validationpagestate.h"
#include <QtConcurrentRun>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QDateTime>
#include <QSet>
ProjectManagementState::ProjectManagementState(ImportPageState *imports):QObject(imports),m_imports(imports)
{
    connect(&m_scdReader, &QFutureWatcher<ProjectScdPreview>::finished, this, [this] {
        m_scdBusy = false;
        auto result = m_scdReader.future().takeResult();
        if (m_readScdGeneration == m_scdGeneration) m_scd = std::move(result);
        emit scdChanged(); emit changed();
        if (!m_pendingRemember.isEmpty()) readOrRemember(m_pendingRemember.takeFirst());
        else if (m_pendingRefresh) { m_pendingRefresh = false; refresh(); }
    });
    connect(imports, &ImportPageState::busyChanged, this, &ProjectManagementState::previewChanged);
    connect(imports, &ImportPageState::projectChanged, this, &ProjectManagementState::previewChanged);
    connect(imports, &ImportPageState::workflowNavigationChanged, this, &ProjectManagementState::previewChanged);
    connect(imports->accounts(), &AccountState::changed, this, &ProjectManagementState::previewChanged);
    connect(&m_preview, &QFutureWatcher<ProjectMaintenanceSnapshot>::finished, this, [this] {
        if (m_readingPath != m_selectedPath) { startPreview(); return; }
        m_previewSnapshot = m_preview.result();
        const auto result = m_previewSnapshot.overview;
        m_previewBusy = false;
        m_previewError = m_previewSnapshot.error.isEmpty() ? result.error : m_previewSnapshot.error;
        if (result.isValid()) {
            m_details = result.metadata;
            m_details.insert("name", result.name);
            m_details.insert("mode", ProjectMode::displayName(result.mode));
            m_details.insert("path", result.directory);
            auto created = QDateTime::fromString(result.metadata.value("createdAt").toString(), "yyyy-MM-dd HH:mm:ss");
            created.setTimeSpec(Qt::UTC);
            m_details.insert("createdAt", created.isValid() ? created.toLocalTime().toString("yyyy-MM-dd HH:mm") : QString());
            QVariantList files;
            for (int type : {1, 2, 4, 3}) {
                QVariantMap row{{"type", type}, {"path", QString()}};
                for (const auto &file : result.files)
                    if (file.value("file_type").toInt() == type) row.insert("path", file.value("file_path"));
                files.append(row);
            }
            m_details.insert("files", files);
        }
        emit previewChanged();
        emit changed();
    });
    QSettings settings;const auto folder=settings.value("ProjectsDir",QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
    m_parentDirectory=QUrl::fromLocalFile(folder);
    connect(imports,&ImportPageState::projectOpened,this,&ProjectManagementState::remember);
    connect(&m_recents,&QFutureWatcher<RecentProjectSnapshot>::finished,this,[this]{
        m_busy=false;const auto result=m_recents.result();
        m_historyError=result.error.isEmpty()?QString():QStringLiteral("最近工程记录未更新：%1").arg(result.error);
        if(result.error.isEmpty())m_projects=result.projects;
        else {
            const auto error = QStringLiteral("工程目录操作失败：%1").arg(result.error);
            m_message = m_message.isEmpty() ? error : m_message + QStringLiteral("\n") + error;
        }
        if (result.error.isEmpty()) {
            bool found = false;
            for (const auto &project : m_projects) if (project.path == m_selectedPath) found = true;
            selectProject(found ? m_selectedPath : m_projects.isEmpty() ? QString() : m_projects.first().path);
        }
        emit changed();
        if(!m_pendingRemember.isEmpty())readOrRemember(m_pendingRemember.takeFirst());
        else if(m_pendingRefresh){m_pendingRefresh=false;refresh();}
    });
    connect(&m_creation,&QFutureWatcher<NewProjectResult>::finished,this,[this]{
        m_creating=false;const auto result=m_creation.result();m_message=result.error;
        if(result.error.isEmpty()){
            m_message=QStringLiteral("工程已创建：%1").arg(result.directory);
            QSettings settings;settings.setValue("ProjectsDir",m_parentDirectory.toLocalFile());
            emit changed();emit projectCreated(result.directory);m_imports->openProject(QUrl::fromLocalFile(result.directory));
        }else emit changed();
        if(m_pendingRefresh){m_pendingRefresh=false;refresh();}
    });
    connect(&m_maintenance, &QFutureWatcher<ProjectMaintenanceResult>::finished, this, [this] {
        const auto result = m_maintenance.result();
        const int kind = m_pendingKind;
        m_maintaining = false;
        m_pendingKind = 0;
        m_pendingSnapshot = {};
        m_message = result.error.isEmpty()
            ? (kind == 1 ? QStringLiteral("工程信息已保存，工程目录与点表保持不变。") : QStringLiteral("工程目录已删除。"))
            : result.error;
        if (result.directoryRemoved) {
            m_selectedPath.clear(); m_details.clear(); m_previewSnapshot = {};
            emit previewChanged();
        }
        emit changed();
        emit previewChanged();
        readOrRemember({});
    });
}
ProjectManagementState::~ProjectManagementState(){
    m_maintenance.waitForFinished();
    m_scdReader.waitForFinished();
    m_preview.waitForFinished();
    m_creation.waitForFinished();m_recents.waitForFinished();
    for(const auto &path:m_pendingRemember)RecentProjectRepository::remember(configPath(),path);
}
QString ProjectManagementState::configPath()const{return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).filePath("config.db");}
QVariantList ProjectManagementState::recentProjects()const{
    QVariantList rows;for(const auto&r:m_projects)rows.append(QVariantMap{{"name",r.name},{"path",r.path},{"station",r.stationName},{"lastOpened",r.lastOpenTime},{"available",QFileInfo(QDir(r.path).filePath("project.db")).isFile()}});return rows;
}
QVariantList ProjectManagementState::modes()const{
    const QStringList descriptions={QStringLiteral("模拟 61850 装置与 104 主站，校核远动机转发数据，并比对后台日志。"),QStringLiteral("由继保仪或真实装置发点，本工具作为 104 主站接收与记录。"),QStringLiteral("接收主站侧 104 数据，依据点表映射更新 61850 模型并转发。"),QStringLiteral("按 RCD 遥信或遥测顺序更新 61850 数据，不执行 104 闭环验收。")};
    const QStringList images = {"stationremotecheck", "masterstationsimulation", "masterstationpointmatch", "sequenceforwarding"};
    const QStringList icons = {"workflow", "radiotower", "network", "listordered"};
    const QList<QStringList> requiredFiles = {{"SCD", "RCD", "主站点表"}, {"主站点表"},
                                             {"SCD", "RCD", "主站点表"}, {"SCD", "RCD", "主站点表"}};
    const QStringList preparationNotes = {"主站点表用于自动遥信与后台核对", "SCD、RCD 可选，可无 SCD 创建",
                                          "104 对端为主站对点模块", "只建立 61850 通道，当前为手动批次"};
    QVariantList result;for(const auto mode:{ProjectMode::kStationRemoteCheck,ProjectMode::kMasterStationSimulation,ProjectMode::kMasterStationPointMatch,ProjectMode::kSequenceForwarding}){
        const QString key=QLatin1String(mode);const bool ready=key==QLatin1String(ProjectMode::kStationRemoteCheck);
        const auto index = result.size();
        result.append(QVariantMap{{"key",key},{"name",ProjectMode::displayName(key)},{"description",descriptions[index]},{"ready",ready},{"image",QString("qrc:/qml/assets/mode/%1.png").arg(images[index])},{"creationRequiresScd",ProjectMode::uiPolicy(key).creationRequiresScd},
                                  {"icon", QString("qrc:/qml/assets/mode/icons/%1.svg").arg(icons[index])},
                                  {"requiredFiles", requiredFiles[index]}, {"preparationNote", preparationNotes[index]}});
    }return result;
}
void ProjectManagementState::setParentDirectory(const QUrl &path){if(m_creating||protectsSession()||!path.isLocalFile())return;m_parentDirectory=path;emit changed();}
void ProjectManagementState::readOrRemember(const QString &directory){
    m_busy=true;const auto config=configPath();
    m_recents.setFuture(QtConcurrent::run([config,directory]{return directory.isEmpty()?RecentProjectRepository::read(config):RecentProjectRepository::remember(config,directory);}));emit changed();
}
void ProjectManagementState::refresh(){
    if (!m_imports->accounts()->check(true)) return;if(busy()||mutationPending()){m_pendingRefresh=true;return;}m_message.clear();readOrRemember({});}
void ProjectManagementState::remember(const QString &directory){if(busy()){m_pendingRemember.append(directory);return;}readOrRemember(directory);}
QVariantList ProjectManagementState::scdIeds() const {
    QVariantList rows;
    for (const auto &ied : m_scd.ieds)
        rows.append(QVariantMap{{"name", ied.name}, {"description", ied.description},
                                {"addresses", ied.addresses.join(QStringLiteral(" / "))},
                                {"count", ied.pointCount}});
    return rows;
}
void ProjectManagementState::createProject(const QString &name,const QString &station,const QString &voltage,const QString &description,const QString &mode,const QVariantList &selectedIeds){
    if (!m_imports->accounts()->check()) return;
    if(busy()||mutationPending())return;
    if(!m_imports->canManageProject()){m_message=QStringLiteral("请先完成当前任务并停止通信，再新建工程。");emit changed();return;}
    if(!m_parentDirectory.isLocalFile()){m_message=QStringLiteral("请选择本机保存目录。");emit changed();return;}
    const NewProjectRequest request{m_parentDirectory.toLocalFile(),name.trimmed(),station.trimmed(),voltage.trimmed(),description.trimmed(),mode};
    m_message=ProjectSessionRepository::validate(request);if(!m_message.isEmpty()){emit changed();return;}
    const bool requiresScd = ProjectMode::uiPolicy(mode).creationRequiresScd;
    if (!m_scd.isValid() && (requiresScd || m_scdSelected)) {
        m_message = m_scd.error.isEmpty() ? QStringLiteral("请先选择 SCD 并读取工程信息。")
            : (requiresScd ? QStringLiteral("所选 SCD 未读取成功，请重新选择：%1")
                           : QStringLiteral("所选 SCD 未读取成功，请重新选择或清除可选 SCD：%1")).arg(m_scd.error);
        emit changed(); return;
    }
    QVector<int> indexes;
    QSet<int> uniqueIndexes;
    for (const auto &value : selectedIeds) {
        bool ok = false;
        const int index = value.toInt(&ok);
        if (!ok || index < 0 || index >= m_scd.ieds.size() || uniqueIndexes.contains(index)) {
            m_message = QStringLiteral("IED 选择无效，请重新选择。"); emit changed(); return;
        }
        uniqueIndexes.insert(index);
        indexes.append(index);
    }
    if (m_scd.isValid() && indexes.isEmpty()) { m_message = QStringLiteral("请至少选择一个 IED。"); emit changed(); return; }
    if (station.trimmed().isEmpty()) { m_message = QStringLiteral("请确认变电站名称。"); emit changed(); return; }
    const auto scd = m_scd.prepared;
    m_creating=true;m_message=scd ? QStringLiteral("正在创建工程并导入 SCD…") : QStringLiteral("正在创建工程…");emit changed();
    m_creation.setFuture(QtConcurrent::run([request, scd, indexes]{return ProjectCreationTask::create(request, scd, indexes);}));
}
void ProjectManagementState::openRecent(const QString &path){if(m_creating||protectsSession())return;m_imports->openProject(QUrl::fromLocalFile(path));}
void ProjectManagementState::removeRecent(const QString &path){
    if (!m_imports->accounts()->check()) return;
    if(busy()||mutationPending())return;m_busy=true;m_message.clear();const auto config=configPath();
    m_recents.setFuture(QtConcurrent::run([config,path]{return RecentProjectRepository::remove(config,path);}));emit changed();
}

void ProjectManagementState::selectProject(const QString &path)
{
    if (!m_imports->accounts()->check(true)) return;
    if (protectsSession()) return;
    m_selectedPath = path;
    m_details.clear();
    m_previewSnapshot = {};
    m_previewError.clear();
    if (!m_preview.isRunning()) startPreview();
    else { m_previewBusy = !path.isEmpty(); emit previewChanged(); }
}
void ProjectManagementState::startPreview()
{
    m_readingPath = m_selectedPath;
    m_previewBusy = !m_selectedPath.isEmpty();
    emit previewChanged();
    if (m_selectedPath.isEmpty()) return;
    const auto path = m_selectedPath;
    m_preview.setFuture(QtConcurrent::run([path] { return ProjectMaintenanceRepository::read(path); }));
}

void ProjectManagementState::clearScd()
{
    if (m_creating || protectsSession()) return;
    ++m_scdGeneration;
    m_scd = {};
    m_scdSelected = false;
    emit scdChanged();
}
void ProjectManagementState::prepareScd(const QUrl &source)
{
    if (!m_imports->accounts()->check() || busy() || mutationPending()) return;
    clearScd();
    m_scdSelected = true;
    if (!source.isLocalFile()) {
        m_scd.error = QStringLiteral("请选择本机 SCD 文件。"); emit scdChanged(); return;
    }
    m_imports->rememberImportSource(source);
    m_readScdGeneration = m_scdGeneration;
    m_scdBusy = true;
    emit scdChanged(); emit changed();
    const auto path = source.toLocalFile();
    m_scdReader.setFuture(QtConcurrent::run([path] { return ProjectCreationTask::prepareScd(path); }));
}

bool ProjectManagementState::canMaintain() const
{
    return !busy() && !mutationPending() && !m_previewBusy && m_previewSnapshot.isValid()
        && m_imports->accounts()->canOperate() && m_imports->canManageProject()
        && !qobject_cast<ValidationPageState *>(m_imports->validation())->running()
        && (!m_imports->hasProject() || m_imports->projectDirectory() != m_previewSnapshot.overview.directory);
}

QVariantMap ProjectManagementState::pendingDetails() const
{
    if (!mutationPending()) return {};
    auto details = m_pendingSnapshot.overview.metadata;
    details.insert("path", m_pendingSnapshot.overview.directory);
    details.insert("name", m_pendingSnapshot.overview.name);
    details.insert("modeId", m_pendingSnapshot.overview.mode);
    details.insert("mode", ProjectMode::displayName(m_pendingSnapshot.overview.mode));
    return details;
}

void ProjectManagementState::prepareMaintenance(int kind)
{
    if (!m_imports->accounts()->check()) return;
    if (!canMaintain()) {
        m_message = m_imports->hasProject() && m_imports->projectDirectory() == m_selectedPath
            ? QStringLiteral("请先关闭当前工程，再编辑或删除该工程。")
            : !m_previewSnapshot.error.isEmpty() ? m_previewSnapshot.error
            : QStringLiteral("请等待工程详情读取、任务和通信结束，再操作选中工程。");
        emit changed(); return;
    }
    // The confirmation owns this snapshot. Later selection changes cannot redirect an action.
    m_pendingSnapshot = m_previewSnapshot;
    m_pendingKind = kind;
    m_message.clear();
    emit changed(); emit previewChanged();
}

void ProjectManagementState::prepareEdit() { prepareMaintenance(1); }
void ProjectManagementState::prepareDelete() { prepareMaintenance(2); }

void ProjectManagementState::cancelMaintenance()
{
    if (m_maintaining) return;
    m_pendingKind = 0; m_pendingSnapshot = {};
    emit changed(); emit previewChanged();
    if (m_pendingRefresh) { m_pendingRefresh = false; refresh(); }
}

bool ProjectManagementState::canSubmitMaintenance() const
{
    return mutationPending() && !busy() && !m_previewBusy && m_pendingSnapshot.isValid()
        && m_imports->canManageProject()
        && !qobject_cast<ValidationPageState *>(m_imports->validation())->running()
        && (!m_imports->hasProject() || m_imports->projectDirectory() != m_pendingSnapshot.overview.directory);
}

void ProjectManagementState::saveEdit(const QString &name, const QString &station, const QString &voltage,
                                     const QString &description, const QString &mode)
{
    if (m_pendingKind != 1 || !m_imports->accounts()->check() || !canSubmitMaintenance()) return;
    const auto expected = m_pendingSnapshot;
    const ProjectMetadataEdit edit{name.trimmed(), station.trimmed(), voltage.trimmed(), description.trimmed(), mode};
    const auto config = configPath();
    m_maintaining = true; m_message = QStringLiteral("正在保存工程信息…");
    emit changed(); emit previewChanged();
    m_maintenance.setFuture(QtConcurrent::run([expected, edit, config] {
        return ProjectMaintenanceRepository::edit(expected, edit, config);
    }));
}

void ProjectManagementState::confirmDelete()
{
    if (m_pendingKind != 2 || !m_imports->accounts()->check() || !canSubmitMaintenance()) return;
    const auto expected = m_pendingSnapshot;
    const auto config = configPath();
    m_maintaining = true; m_message = QStringLiteral("正在删除已确认的工程目录…");
    emit changed(); emit previewChanged();
    m_maintenance.setFuture(QtConcurrent::run([expected, config] {
        return ProjectMaintenanceRepository::remove(expected, config);
    }));
}
