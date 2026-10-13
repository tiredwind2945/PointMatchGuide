#include "projectsessionrepository.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/stationremotecheck/store/yxstrategystore.h"
#include "pointmatch/stationremotecheck/store/yxbatchstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/common/core/projectmode.h"
#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QSettings>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QSqlError>
#include <QUuid>

namespace {
template<class Store> void createTables(QSqlDatabase &db){Store store;store.setDatabase(db);store.createTables();}
template<class Store> bool createCurrentTables(QSqlDatabase &db, QString *error)
{
    Store store; store.setDatabase(db); return store.createTables(error);
}
QString initialize(const QString &path,const NewProjectRequest &request)
{
    const auto connection="qml-new-project-"+QUuid::createUuid().toString();QString error;
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",connection);db.setDatabaseName(path);
        if(!db.open())error=db.lastError().text();
        else {
            QSqlQuery settings(db);
            if(!settings.exec("PRAGMA foreign_keys=ON")||!db.transaction())error=db.lastError().text();
            else {
                createTables<ProjectStore>(db);
                if (createCurrentTables<IedStore>(db, &error)
                    && createCurrentTables<PointTableStore>(db, &error)
                    && createCurrentTables<MappingStore>(db, &error)
                    && createCurrentTables<ChannelConfigStore>(db, &error)
                    && createCurrentTables<MasterStationPointMatchStore>(db, &error)
                    && createCurrentTables<PreAcceptanceStore>(db, &error)
                    && createCurrentTables<YxStrategyStore>(db, &error)
                    && createCurrentTables<YxBatchStore>(db, &error)
                    && createCurrentTables<BackendVerificationStore>(db, &error)
                    && createCurrentTables<SequenceForwardingStore>(db, &error)) {
                    createTables<PointMatchConfigStore>(db);createTables<PointTableImportConfigStore>(db);
                }
                // Store builders predate error-returning APIs. Refuse an incomplete database.
                const QStringList required={"reacceptance_task","rcd_logic_expression","station_yx_strategy","station_yx_batch","master_simulation_run","master_simulation_event","master_simulation_confirmation","project","project_file","ied","scd_point","rcd_point","rcd_merged_member","master_point","point_table_import_config","cime_records","point_mapping","point_acceptance_record","backend_verify_run","backend_master_yx_event","backend_history_event","backend_verify_result","iec104_config","protocol_61850_config","point_match_config","master_station_child_binding","master_station_point_match_run","master_station_point_match_result","master_station_task_point","master_station_task_event","sequence_forwarding_config","sequence_forwarding_run","sequence_forwarding_result","sequence_forwarding_attempt"};
                const auto tables=db.tables();if(error.isEmpty())for(const auto &table:required + QStringList{"project_bay","point_bay_binding","backend_history_revision","backend_check_revision","backend_lifecycle_event"})if(!tables.contains(table)){error=QStringLiteral("工程表初始化失败：%1").arg(table);break;}
                if(error.isEmpty())MappingStore::validateProtection(db,&error);
                if(error.isEmpty())PreAcceptanceStore::validateProtection(db,&error);
                if(error.isEmpty())YxStrategyStore::validateProtection(db,&error);
                if(error.isEmpty())YxBatchStore::validateProtection(db,&error);
                if(error.isEmpty())BackendVerificationStore::validateSchema(db,&error);
                if(error.isEmpty())SequenceForwardingStore::validateSchema(db,&error);
                if(error.isEmpty())MasterStationPointMatchStore::validateSchema(db,&error);
                ProjectStore project;project.setDatabase(db);
                if(error.isEmpty()&&project.ensureProject(request.name,request.station,request.mode)!=1)error=QStringLiteral("工程信息保存失败。");
                if(error.isEmpty()){if(!db.commit())error=db.lastError().text();}else db.rollback();
            }
        }
    }
    QSqlDatabase::removeDatabase(connection);return error;
}
}
QString ProjectSessionRepository::validate(const NewProjectRequest &r)
{
    static const QRegularExpression invalid(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f])"));
    static const QRegularExpression reserved(QStringLiteral(R"(^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\..*)?$)"),QRegularExpression::CaseInsensitiveOption);
    if(r.name.isEmpty()||r.name!=r.name.trimmed()||r.name.size()>120||r.name=="."||r.name==".."||r.name.endsWith('.')||invalid.match(r.name).hasMatch()||reserved.match(r.name).hasMatch())return QStringLiteral("工程名称须为 1–120 个字符，不能包含路径/文件名特殊字符、首尾空格或系统保留名。");
    if(!QFileInfo(r.parentDirectory).isDir())return QStringLiteral("请选择已存在的工程保存目录。");
    if(!ProjectMode::isValid(r.mode))return QStringLiteral("请选择有效的工作模式。");
    if(r.station.size()>200||r.voltage.size()>100||r.description.size()>2000)return QStringLiteral("工程信息超出长度限制。");
    return {};
}
NewProjectResult ProjectSessionRepository::create(const NewProjectRequest &r)
{
    NewProjectResult out;out.error=validate(r);if(!out.error.isEmpty())return out;
    const auto parent=QFileInfo(r.parentDirectory).canonicalFilePath();const auto target=QDir(parent).filePath(r.name);
    if(QFileInfo::exists(target)||QFileInfo(target).isSymLink()){out.error=QStringLiteral("同名文件或工程目录已存在，请更换名称。");return out;}
    QTemporaryDir staging(QDir(parent).filePath(".newproject-XXXXXX"));
    if(!staging.isValid()){out.error=QStringLiteral("无法创建临时工程目录，请检查保存位置权限。");return out;}
    for(const auto &folder:{"files/scd","files/rcd","files/point","files/cime","files/alarm","report","logs","export","temp"})
        if(!QDir(staging.path()).mkpath(folder)){out.error=QStringLiteral("无法创建工程子目录。");return out;}
    out.error=initialize(staging.filePath("project.db"),r);if(!out.error.isEmpty())return out;
    {
        QSettings info(staging.filePath("project_info.ini"),QSettings::IniFormat);
        info.setValue("Info/manufacturer",r.manufacturers);info.setValue("Info/name",r.name);info.setValue("Info/stationName",r.station);info.setValue("Info/voltageLevel",r.voltage);info.setValue("Info/description",r.description);info.setValue("Info/mode",r.mode);info.setValue("Info/createTime",QDateTime::currentDateTime().toString(Qt::ISODate));info.sync();
        if(info.status()!=QSettings::NoError){out.error=QStringLiteral("工程目录信息保存失败。");return out;}
    }
    if(!QDir().rename(staging.path(),target)){out.error=QStringLiteral("工程发布失败，目标可能已存在；未覆盖已有文件。");return out;}
    staging.setAutoRemove(false);out.directory=target;return out;
}

NewProjectResult ProjectSessionRepository::publishCreated(const QString &stagedDirectory, const NewProjectRequest &request)
{
    const auto error = validate(request);
    if (!error.isEmpty()) return {{}, error};
    const auto parent = QFileInfo(request.parentDirectory).canonicalFilePath();
    const auto source = QFileInfo(stagedDirectory).canonicalFilePath();
    const auto target = QDir(parent).filePath(request.name);
    const QFileInfo stagingParent(QFileInfo(source).absolutePath());
    if (source.isEmpty() || stagingParent.absolutePath() != parent
        || !stagingParent.fileName().startsWith(".newproject-scd-")
        || QFileInfo(source).fileName() != request.name)
        return {{}, QStringLiteral("工程暂存目录无效。")};
    if (QFileInfo::exists(target) || QFileInfo(target).isSymLink())
        return {{}, QStringLiteral("工程发布失败：同名目标已存在。")};
    QString failure;
    const auto connection = "qml-publish-" + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(QDir(source).filePath("project.db"));
        if (!db.open() || !db.transaction()) failure = db.lastError().text();
        else {
            ProjectStore store; store.setDatabase(db);
            if (!store.relocateProjectFiles(source, target, &failure) || !db.commit()) {
                if (failure.isEmpty()) failure = db.lastError().text();
                db.rollback();
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    if (!failure.isEmpty()) return {{}, failure};
    if (!QDir().rename(source, target)) return {{}, QStringLiteral("工程发布失败，未覆盖已有文件。")};
    return {target, {}};
}
