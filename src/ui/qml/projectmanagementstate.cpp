#include "projectmanagementstate.h"
#include "importpagestate.h"
#include "pointmatch/common/core/projectmode.h"
#include <QtConcurrentRun>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QDateTime>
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
    connect(&m_preview, &QFutureWatcher<ProjectImportOverview>::finished, this, [this] {
        if (m_readingPath != m_selectedPath) { startPreview(); return; }
        const auto result = m_preview.result();
        m_previewBusy = false;
        m_previewError = result.error;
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
    });
    QSettings settings;const auto folder=settings.value("ProjectsDir",QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
    m_parentDirectory=QUrl::fromLocalFile(folder);
    connect(imports,&ImportPageState::projectOpened,this,&ProjectManagementState::remember);
    connect(&m_recents,&QFutureWatcher<RecentProjectSnapshot>::finished,this,[this]{
        m_busy=false;const auto result=m_recents.result();
        m_historyError=result.error.isEmpty()?QString():QStringLiteral("最近工程记录未更新：%1").arg(result.error);
        if(result.error.isEmpty())m_projects=result.projects;else m_message=QStringLiteral("工程目录操作失败：%1").arg(result.error);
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
            emit changed();m_imports->openProject(QUrl::fromLocalFile(result.directory));emit projectCreated(result.directory);
        }else emit changed();
        if(m_pendingRefresh){m_pendingRefresh=false;refresh();}
    });
}
ProjectManagementState::~ProjectManagementState(){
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
    QVariantList result;for(const auto mode:{ProjectMode::kStationRemoteCheck,ProjectMode::kMasterStationSimulation,ProjectMode::kMasterStationPointMatch,ProjectMode::kSequenceForwarding}){
        const QString key=QLatin1String(mode);const bool ready=key==QLatin1String(ProjectMode::kStationRemoteCheck);
        result.append(QVariantMap{{"key",key},{"name",ProjectMode::displayName(key)},{"description",descriptions[result.size()]},{"ready",ready},{"image",QString("qrc:/qml/assets/mode/%1.png").arg(images[result.size()])}});
    }return result;
}
void ProjectManagementState::setParentDirectory(const QUrl &path){if(m_creating||!path.isLocalFile())return;m_parentDirectory=path;emit changed();}
void ProjectManagementState::readOrRemember(const QString &directory){
    m_busy=true;const auto config=configPath();
    m_recents.setFuture(QtConcurrent::run([config,directory]{return directory.isEmpty()?RecentProjectRepository::read(config):RecentProjectRepository::remember(config,directory);}));emit changed();
}
void ProjectManagementState::refresh(){
    if (!m_imports->accounts()->check(true)) return;if(busy()){m_pendingRefresh=true;return;}m_message.clear();readOrRemember({});}
void ProjectManagementState::remember(const QString &directory){if(busy()){m_pendingRemember.append(directory);return;}readOrRemember(directory);}
void ProjectManagementState::createProject(const QString &name,const QString &station,const QString &voltage,const QString &description,const QString &mode){
    if (!m_imports->accounts()->check()) return;
    if(busy())return;
    if(!m_imports->canManageProject()){m_message=QStringLiteral("请先完成当前任务并停止通信，再新建工程。");emit changed();return;}
    if(!m_parentDirectory.isLocalFile()){m_message=QStringLiteral("请选择本机保存目录。");emit changed();return;}
    const NewProjectRequest request{m_parentDirectory.toLocalFile(),name.trimmed(),station.trimmed(),voltage.trimmed(),description.trimmed(),mode};
    m_message=ProjectSessionRepository::validate(request);if(!m_message.isEmpty()){emit changed();return;}
    if (!m_scd.isValid()) { m_message = QStringLiteral("请先选择 SCD 并读取工程信息。"); emit changed(); return; }
    if (station.trimmed().isEmpty()) { m_message = QStringLiteral("请确认变电站名称。"); emit changed(); return; }
    const auto scd = m_scd.prepared;
    m_creating=true;m_message=QStringLiteral("正在创建工程并导入 SCD…");emit changed();
    m_creation.setFuture(QtConcurrent::run([request, scd]{return ProjectCreationTask::create(request, scd);}));
}
void ProjectManagementState::openRecent(const QString &path){if(m_creating)return;m_imports->openProject(QUrl::fromLocalFile(path));}
void ProjectManagementState::removeRecent(const QString &path){
    if (!m_imports->accounts()->check()) return;
    if(busy())return;m_busy=true;m_message.clear();const auto config=configPath();
    m_recents.setFuture(QtConcurrent::run([config,path]{return RecentProjectRepository::remove(config,path);}));emit changed();
}

void ProjectManagementState::selectProject(const QString &path)
{
    if (!m_imports->accounts()->check(true)) return;
    m_selectedPath = path;
    m_details.clear();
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
    m_preview.setFuture(QtConcurrent::run([path] { return ProjectOverviewReader::read(path); }));
}

void ProjectManagementState::clearScd()
{
    if (m_creating) return;
    ++m_scdGeneration;
    m_scd = {};
    emit scdChanged();
}
void ProjectManagementState::prepareScd(const QUrl &source)
{
    if (!m_imports->accounts()->check() || busy()) return;
    clearScd();
    if (!source.isLocalFile()) {
        m_scd.error = QStringLiteral("请选择本机 SCD 文件。"); emit scdChanged(); return;
    }
    m_readScdGeneration = m_scdGeneration;
    m_scdBusy = true;
    emit scdChanged(); emit changed();
    const auto path = source.toLocalFile();
    m_scdReader.setFuture(QtConcurrent::run([path] { return ProjectCreationTask::prepareScd(path); }));
}
