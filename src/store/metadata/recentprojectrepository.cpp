#include "recentprojectrepository.h"
#include "configstore.h"
#include "projectoverviewreader.h"
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QSqlError>
#include <QUuid>
#include <functional>
namespace {
RecentProjectSnapshot access(const QString &path,const std::function<QString(ConfigStore&)> &operation)
{
    RecentProjectSnapshot out;
    if(!QDir().mkpath(QFileInfo(path).absolutePath())){out.error=QStringLiteral("无法创建配置目录。");return out;}
    const auto name="qml-recent-"+QUuid::createUuid().toString();
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",name);db.setDatabaseName(path);db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=1000");
        if(!db.open())out.error=db.lastError().text();
        else {
            ConfigStore store;store.setDatabase(db);store.createTables();
            if (!db.transaction()) out.error = db.lastError().text();
            else {
                out.error = operation(store);
                if (out.error.isEmpty()) {
                    const auto projects = store.getRecentProjects(&out.error);
                    for (const auto &project : projects) {
                        if (!out.error.isEmpty()) break;
                        if (QFileInfo(project.path).isDir()) out.projects.append(project);
                        else if (!store.removeRecentProject(project.path))
                            out.error = QStringLiteral("失效工程记录清除失败：%1").arg(project.path);
                    }
                }
                if (out.error.isEmpty() && !db.commit()) out.error = db.lastError().text();
                if (!out.error.isEmpty()) {
                    db.rollback();
                    out.projects.clear();
                }
            }
        }
    }
    QSqlDatabase::removeDatabase(name);return out;
}
}
RecentProjectSnapshot RecentProjectRepository::read(const QString &path){return access(path,[](ConfigStore&){return QString();});}
RecentProjectSnapshot RecentProjectRepository::remember(const QString &path,const QString &directory)
{
    const auto overview=ProjectOverviewReader::read(directory);
    if(!overview.isValid())return {{},overview.error};
    QSettings info(QDir(overview.directory).filePath("project_info.ini"),QSettings::IniFormat);
    const auto station=info.value("Info/stationName").toString();
    return access(path,[&](ConfigStore &store){return store.addRecentProject(overview.name,overview.directory,station)>0?QString():QStringLiteral("最近工程记录保存失败。");});
}
RecentProjectSnapshot RecentProjectRepository::remove(const QString &path,const QString &directory)
{return access(path,[&](ConfigStore&store){return store.removeRecentProject(directory)?QString():QStringLiteral("最近工程记录移除失败。");});}
