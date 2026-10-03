#include "projectmaintenancerepository.h"
#include "store/metadata/projectdatabase.h"
#include "store/facade/projectsessionrepository.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryFile>
#include <QUuid>

namespace {
QString safeDirectory(const QString &path)
{
    const QFileInfo directory(path);
    const auto absolute = QDir::cleanPath(directory.absoluteFilePath());
    const auto canonical = directory.canonicalFilePath();
    if (path.isEmpty() || !QDir::isAbsolutePath(path) || !directory.isDir()
        || directory.isSymLink() || canonical.isEmpty() || canonical != absolute
        || QDir(canonical).isRoot() || canonical == QDir::homePath()
        || canonical == QDir::tempPath())
        return QStringLiteral("工程目录无效，不能操作根目录、公共目录或符号链接。");
    for (const auto &name : {"project.db", "project_info.ini"}) {
        const QFileInfo file(QDir(canonical).filePath(name));
        if (!file.isFile() || file.isSymLink())
            return QStringLiteral("工程缺少有效的 project.db 或 project_info.ini。");
    }
    if (QFileInfo::exists(QDir(canonical).filePath(".git")))
        return QStringLiteral("不能将源码仓库作为工程删除或编辑。");
    return {};
}

QString safeTree(const QString &path)
{
    QDirIterator entries(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        entries.next();
        const auto file = entries.fileInfo();
        if (file.isSymLink() || (!file.isFile() && !file.isDir()) || file.fileName() == ".git")
            return QStringLiteral("工程含符号链接、特殊文件或源码仓库，未删除：%1").arg(file.filePath());
    }
    return {};
}

bool sameSnapshot(const ProjectMaintenanceSnapshot &a, const ProjectMaintenanceSnapshot &b)
{
    return a.isValid() && b.isValid() && a.overview.directory == b.overview.directory
        && a.overview.name == b.overview.name && a.overview.mode == b.overview.mode
        && a.overview.files == b.overview.files && a.overview.counts == b.overview.counts
        && a.databaseSize == b.databaseSize && a.databaseModified == b.databaseModified
        && a.databaseHash == b.databaseHash
        && a.iniContents == b.iniContents;
}

QString attachConfig(QSqlDatabase &database, const QString &configPath, const QString &projectPath)
{
    const QFileInfo config(configPath);
    const auto canonical = config.canonicalFilePath();
    if (!config.isFile() || config.isSymLink() || canonical.isEmpty()
        || canonical != QDir::cleanPath(config.absoluteFilePath())
        || canonical.startsWith(projectPath + '/'))
        return QStringLiteral("最近工程配置库无效或位于待操作工程内。");
    QSqlQuery query(database);
    query.prepare("ATTACH DATABASE ? AS recent_config");
    query.addBindValue(canonical);
    if (!query.exec()) return query.lastError().text();
    if (!query.exec("SELECT id,name,path,station_name,last_open_time FROM recent_config.recent_projects LIMIT 0"))
        return query.lastError().text();
    return {};
}

QString writeFile(const QString &path, const QByteArray &data, QFile::Permissions permissions)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(permissions)
        || file.write(data) != data.size() || !file.commit())
        return QStringLiteral("工程目录信息保存失败：%1").arg(file.errorString());
    return {};
}

QByteArray editedIni(const QByteArray &original, const ProjectMetadataEdit &edit, QString *error)
{
    QTemporaryFile staging(QDir::tempPath() + "/pmg-project-info-XXXXXX.ini");
    if (!staging.open() || staging.write(original) != original.size() || !staging.flush()) {
        *error = QStringLiteral("无法暂存工程目录信息。"); return {};
    }
    const auto path = staging.fileName();
    staging.close();
    {
        QSettings info(path, QSettings::IniFormat);
        info.setValue("Info/name", edit.name);
        info.setValue("Info/stationName", edit.station);
        info.setValue("Info/voltageLevel", edit.voltage);
        info.setValue("Info/description", edit.description);
        info.setValue("Info/mode", edit.mode);
        info.sync();
        if (info.status() != QSettings::NoError) {
            *error = QStringLiteral("工程目录信息格式或保存失败。"); return {};
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { *error = file.errorString(); return {}; }
    return file.readAll();
}
}

ProjectMaintenanceSnapshot ProjectMaintenanceRepository::read(const QString &directory)
{
    ProjectMaintenanceSnapshot out;
    out.error = safeDirectory(directory);
    const QFileInfo infoFile(QDir(directory).filePath("project_info.ini"));
    if (infoFile.size() > 1024 * 1024) {
        out.error = QStringLiteral("工程目录信息超过大小限制。"); return out;
    }
    // An incomplete legacy project can still be previewed; only maintenance is refused.
    out.overview = ProjectOverviewReader::read(directory);
    if (!out.error.isEmpty()) return out;
    if (!out.overview.isValid()) { out.error = out.overview.error; return out; }
    ProjectDatabase connection(out.overview.directory, true);
    out.error = connection.error();
    if (!out.error.isEmpty()) return out;
    const auto tables = connection.database().tables();
    for (const auto &name : {"project", "project_file", "ied", "scd_point", "rcd_point", "master_point", "cime_records", "point_mapping"}) {
        if (!tables.contains(name)) {
            out.error = QStringLiteral("工程表结构不完整，不能编辑或删除。"); return out;
        }
    }
    QFile ini(QDir(out.overview.directory).filePath("project_info.ini"));
    if (!ini.open(QIODevice::ReadOnly)) { out.error = ini.errorString(); return out; }
    out.iniContents = ini.read(1024 * 1024 + 1);
    if (out.iniContents.size() > 1024 * 1024) {
        out.error = QStringLiteral("工程目录信息超过大小限制。"); return out;
    }
    const QFileInfo database(QDir(out.overview.directory).filePath("project.db"));
    out.databaseSize = database.size();
    out.databaseModified = database.lastModified().toMSecsSinceEpoch();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const auto &suffix : {QString(), QStringLiteral("-wal")}) {
        QFile file(database.absoluteFilePath() + suffix);
        if (!suffix.isEmpty() && !file.exists()) continue;
        if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) {
            out.error = QStringLiteral("无法冻结工程数据库内容。"); return out;
        }
    }
    out.databaseHash = hash.result();
    return out;
}

ProjectMaintenanceResult ProjectMaintenanceRepository::edit(const ProjectMaintenanceSnapshot &expected,
                                                            const ProjectMetadataEdit &edit, const QString &configPath)
{
    ProjectMaintenanceResult out;
    if (!expected.isValid()) { out.error = QStringLiteral("请重新读取工程后再编辑。"); return out; }
    const auto path = expected.overview.directory;
    NewProjectRequest validation{QFileInfo(path).absolutePath(), edit.name, edit.station,
                                 edit.voltage, edit.description, edit.mode};
    out.error = ProjectSessionRepository::validate(validation);
    if (out.error.isEmpty() && edit.station.trimmed().isEmpty()) out.error = QStringLiteral("请输入变电站名称。");
    if (!out.error.isEmpty()) return out;
    out.error = safeDirectory(path);
    if (!out.error.isEmpty()) return out;
    QLockFile lock(QDir(path).filePath(".qmlimport.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock()) { out.error = QStringLiteral("工程正在被其他任务使用，请稍后重试。"); return out; }
    const auto current = read(path);
    if (!sameSnapshot(expected, current)) {
        out.error = QStringLiteral("工程已变化，请重新读取后再编辑。"); return out;
    }
    const auto data = editedIni(current.iniContents, edit, &out.error);
    if (!out.error.isEmpty()) return out;
    ProjectDatabase connection(path, false);
    out.error = connection.error();
    if (!out.error.isEmpty()) return out;
    auto database = connection.database();
    out.error = attachConfig(database, configPath, path);
    if (!out.error.isEmpty()) return out;
    QSqlQuery query(database);
    if (!query.exec("BEGIN IMMEDIATE")) { out.error = query.lastError().text(); return out; }
    // One SQLite transaction covers engineering metadata and the existing recent shortcut.
    // INI publication is atomic; restore its exact bytes if the database commit fails.
    query.prepare("UPDATE project SET name=?,description=?,point_match_mode=? WHERE id=1");
    // The existing project.description column mirrors the station name; the engineering
    // Keep the creation contract: description belongs to Info/description.
    query.addBindValue(edit.name); query.addBindValue(edit.station); query.addBindValue(edit.mode);
    if (!query.exec() || query.numRowsAffected() != 1) out.error = query.lastError().isValid()
        ? query.lastError().text() : QStringLiteral("工程元数据更新失败。");
    if (out.error.isEmpty()) {
        query.prepare("UPDATE recent_config.recent_projects SET name=?,station_name=? WHERE path=?");
        query.addBindValue(edit.name); query.addBindValue(edit.station); query.addBindValue(path);
        if (!query.exec()) out.error = query.lastError().text();
    }
    const auto iniPath = QDir(path).filePath("project_info.ini");
    const auto permissions = QFileInfo(iniPath).permissions();
    bool published = false;
    if (out.error.isEmpty()) {
        out.error = writeFile(iniPath, data, permissions);
        published = out.error.isEmpty();
    }
    if (out.error.isEmpty() && !database.commit()) out.error = database.lastError().text();
    if (!out.error.isEmpty()) {
        database.rollback();
        if (published) {
            const auto restore = writeFile(iniPath, current.iniContents, permissions);
            if (!restore.isEmpty()) out.error += QStringLiteral("；恢复目录信息失败：") + restore;
        }
    }
    return out;
}

ProjectMaintenanceResult ProjectMaintenanceRepository::remove(const ProjectMaintenanceSnapshot &expected,
                                                              const QString &configPath)
{
    ProjectMaintenanceResult out;
    if (!expected.isValid()) { out.error = QStringLiteral("请重新读取工程后再确认删除。"); return out; }
    const auto path = expected.overview.directory;
    out.error = safeDirectory(path);
    if (!out.error.isEmpty()) return out;
    QLockFile lock(QDir(path).filePath(".qmlimport.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock()) { out.error = QStringLiteral("工程正在被其他任务使用，未删除。"); return out; }
    if (!sameSnapshot(expected, read(path))) {
        out.error = QStringLiteral("工程已变化，请重新读取后再确认删除。"); return out;
    }
    out.error = safeTree(path);
    if (!out.error.isEmpty()) return out;
    // Release all engineering connections before moving/removing the directory (also on Windows).
    const auto configName = "qml-delete-project-" + QUuid::createUuid().toString();
    {
        auto database = QSqlDatabase::addDatabase("QSQLITE", configName);
        const QFileInfo config(configPath);
        if (!config.isFile() || config.isSymLink()
            || config.canonicalFilePath() != QDir::cleanPath(config.absoluteFilePath())
            || config.canonicalFilePath().startsWith(path + '/')) {
            out.error = QStringLiteral("最近工程配置库无效或位于待删除工程内。");
        } else {
            database.setDatabaseName(config.canonicalFilePath());
            database.setConnectOptions("QSQLITE_BUSY_TIMEOUT=1000");
            if (!database.open()) out.error = database.lastError().text();
            else {
                QSqlQuery query(database);
                if (!query.exec("BEGIN IMMEDIATE")) out.error = query.lastError().text();
                else {
                    query.prepare("DELETE FROM recent_projects WHERE path=?"); query.addBindValue(path);
                    if (!query.exec()) out.error = query.lastError().text();
                    const auto quarantine = QDir(QFileInfo(path).absolutePath()).filePath(
                        ".deletedproject-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
                    bool moved = false;
                    if (out.error.isEmpty()) {
                        moved = QDir().rename(path, quarantine);
                        if (!moved) out.error = QStringLiteral("工程目录无法移除，请确认没有其他程序占用。");
                    }
                    if (moved) {
                        out.error = safeTree(quarantine);
                        if (out.error.isEmpty() && !QDir(quarantine).removeRecursively())
                            out.error = QStringLiteral("工程目录未能完整删除，部分文件可能已移除。");
                        if (!out.error.isEmpty() && !QDir().rename(quarantine, path))
                            out.error += QStringLiteral("；剩余文件保存在：") + quarantine;
                    }
                    if (out.error.isEmpty()) {
                        out.directoryRemoved = true;
                        if (!database.commit()) out.error = QStringLiteral("工程目录已删除，但最近工程记录提交失败：")
                            + database.lastError().text();
                    }
                    if (!out.error.isEmpty()) database.rollback();
                }
            }
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(configName);
    return out;
}
