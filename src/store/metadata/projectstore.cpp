#include "reacceptancestore.h"
#include "store/metadata/projectstore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QFileInfo>
#include <QVector>

void ProjectStore::createTables()
{
    QSqlQuery query(m_db);

    query.exec("PRAGMA foreign_keys = ON");

    // ---- 工程 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS project ("
        "  id           INTEGER PRIMARY KEY CHECK(id = 1),"
        "  name         TEXT NOT NULL,"
        "  description  TEXT,"
        "  point_match_mode TEXT NOT NULL DEFAULT 'station_remote_check',"
        "  created_at   DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );

    // ---- 工程文件 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS project_file ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  file_type   INTEGER NOT NULL,"
        "  version     TEXT NOT NULL,"
        "  file_name   TEXT NOT NULL,"
        "  file_path   TEXT NOT NULL,"
        "  md5         TEXT,"
        "  file_size   INTEGER,"
        "  is_current  INTEGER NOT NULL DEFAULT 1 CHECK(is_current IN (0,1)),"
        "  remark      TEXT,"
        "  scd_edition TEXT,"
        "  scd_version TEXT,"
        "  scd_revision TEXT,"
        "  scd_tool_id TEXT,"
        "  create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(file_type, version)"
        ")"
    );
    QString error;
    if (!ReacceptanceStore::createTables(m_db, &error)) qWarning() << "Retest schema failed:" << error;
}

QString ProjectStore::getNextFileVersion(int fileType)
{
    QSqlQuery query(m_db);
    // 版本号按数值排序：version 为 TEXT 列，直接 ORDER BY version 会出现 "10"<"9"
    // 的错误顺序，进而导致版本号分配倒退、重复导入撞 UNIQUE(file_type, version)
    query.prepare("SELECT version FROM project_file WHERE file_type = ? "
                  "ORDER BY CAST(version AS INTEGER) DESC LIMIT 1");
    query.addBindValue(fileType);

    if (query.exec() && query.next()) {
        QString lastVer = query.value(0).toString();
        bool ok = false;
        int verNum = lastVer.toInt(&ok);
        if (ok)
            return QString::number(verNum + 1);
    }
    return "1";
}


int ProjectStore::saveProjectFile(int fileType, const QString &version,
                                const QString &fileName, const QString &filePath,
                                qint64 fileSize, const QString &md5)
{
    if (!m_db.transaction())
        return -1;
    const int id = saveProjectFileInTransaction(
        fileType, version, fileName, filePath, fileSize, md5);
    if (id <= 0 || !m_db.commit()) {
        m_db.rollback();
        return -1;
    }
    return id;
}

int ProjectStore::saveProjectFileInTransaction(int fileType, const QString &version,
                                                const QString &fileName, const QString &filePath,
                                                qint64 fileSize, const QString &md5)
{
    QString actualVersion = version;
    if (actualVersion.isEmpty())
        actualVersion = getNextFileVersion(fileType);

    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO project_file (file_type, version, file_name, file_path, file_size, md5,"
        "  is_current, create_time)"
        " VALUES (?, ?, ?, ?, ?, ?, 1, CURRENT_TIMESTAMP)"
    );
    query.addBindValue(fileType);
    query.addBindValue(actualVersion);
    query.addBindValue(fileName);
    query.addBindValue(filePath);
    query.addBindValue(fileSize);
    query.addBindValue(md5);

    if (!query.exec()) {
        qWarning() << "Save project_file failed:" << query.lastError().text();
        return -1;
    }

    int newId = query.lastInsertId().toInt();

    // 同类型其他版本 is_current 置 0
    QSqlQuery update(m_db);
    update.prepare("UPDATE project_file SET is_current = 0 WHERE file_type = ? AND id != ?");
    update.addBindValue(fileType);
    update.addBindValue(newId);
    if (!update.exec()) {
        qWarning() << "Clear old current file failed:" << update.lastError().text();
        return -1;
    }

    return newId;
}


int ProjectStore::replaceProjectFile(int fileType, const QString &version,
                                     const QString &fileName, const QString &filePath,
                                     qint64 fileSize, const QString &md5)
{
    // 替换型写入：先删除同类型全部旧记录，再插入新记录。
    // 适用场景：SCD 固定版本 "1.0" 重复导入时，saveProjectFile 会撞
    // UNIQUE(file_type, version) 约束而静默失败，导致旧行 metadata 陈旧、
    // 新文件无法入库。
    if (!m_db.transaction())
        return -1;
    QSqlQuery del(m_db);
    del.prepare("DELETE FROM project_file WHERE file_type = ?");
    del.addBindValue(fileType);
    if (!del.exec()) {
        m_db.rollback();
        return -1;
    }
    const int id = saveProjectFileInTransaction(
        fileType, version, fileName, filePath, fileSize, md5);
    if (id <= 0 || !m_db.commit()) {
        m_db.rollback();
        return -1;
    }
    return id;
}


bool ProjectStore::updateProjectFileScdVersion(const QString &filePath,
                                               const QString &edition,
                                               const QString &scdVersion,
                                               const QString &revision,
                                               const QString &toolId)
{
    // 按 file_path 定位 SCD 记录回填（file_type=1 即 SCD）；
    // 不依赖文件版本号，避免重复导入时版本号冲突导致定位失败
    QSqlQuery query(m_db);
    query.prepare(
        "UPDATE project_file SET scd_edition=?, scd_version=?, scd_revision=?, scd_tool_id=?"
        " WHERE file_type=1 AND file_path=?"
    );
    query.addBindValue(edition);
    query.addBindValue(scdVersion);
    query.addBindValue(revision);
    query.addBindValue(toolId);
    query.addBindValue(filePath);

    if (!query.exec()) {
        qWarning() << "Update project_file scd version failed:" << query.lastError().text();
        return false;
    }
    return query.numRowsAffected() == 1;
}


bool ProjectStore::deleteProjectFile(int fileType, const QString &filePath)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM project_file WHERE file_type = ? AND file_path = ?");
    query.addBindValue(fileType);
    query.addBindValue(filePath);

    if (!query.exec()) {
        qWarning() << "Delete project_file failed:" << query.lastError().text();
        return false;
    }
    return true;
}


bool ProjectStore::setProjectFileCurrent(int fileType, int fileId)
{
    if (!m_db.transaction())
        return false;
    QSqlQuery query(m_db);
    query.prepare("UPDATE project_file SET is_current = 0 WHERE file_type = ?");
    query.addBindValue(fileType);
    if (!query.exec()) {
        m_db.rollback();
        return false;
    }

    if (fileId <= 0) {
        if (!m_db.commit()) {
            m_db.rollback();
            return false;
        }
        return true;
    }

    query.prepare("UPDATE project_file SET is_current = 1 WHERE id = ? AND file_type = ?");
    query.addBindValue(fileId);
    query.addBindValue(fileType);
    if (!query.exec()) {
        qWarning() << "Set current flag failed:" << query.lastError().text();
        m_db.rollback();
        return false;
    }
    if (query.numRowsAffected() != 1 || !m_db.commit()) {
        m_db.rollback();
        return false;
    }
    return query.numRowsAffected() == 1;
}


QVector<QVariantMap> ProjectStore::getProjectFiles(int fileType, QString *error)
{
    if (error) error->clear();
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);

    QString sql = "SELECT id, file_type, version, file_name, file_path, file_size, md5, is_current, create_time,"
                  " scd_edition, scd_version, scd_revision, scd_tool_id "
                  "FROM project_file";
    if (fileType > 0)
        sql += " WHERE file_type = ?";
    // 版本号按数值排序（TEXT 列直接排序会让 "10" 排到 "9" 之前），
    // create_time 作次级排序保证同数值版本（如历史遗留 "1"/"1.0"）顺序稳定
    sql += " ORDER BY file_type, CAST(version AS INTEGER) DESC, create_time DESC";

    query.prepare(sql);
    if (fileType > 0)
        query.addBindValue(fileType);

    if (query.exec()) {
        while (query.next()) {
            QVariantMap row;
            row["id"]         = query.value(0);
            row["file_type"]  = query.value(1);
            row["version"]    = query.value(2);
            row["file_name"]  = query.value(3);
            row["file_path"]  = query.value(4);
            row["file_size"]  = query.value(5);
            row["md5"]        = query.value(6);
            row["is_current"] = query.value(7);
            row["create_time"]= query.value(8);
            row["scd_edition"]= query.value(9);
            row["scd_version"]= query.value(10);
            row["scd_revision"]= query.value(11);
            row["scd_tool_id"]= query.value(12);
            result.append(row);
        }
    } else {
        if (error) *error = query.lastError().text();
        qWarning() << "getProjectFiles 查询失败:" << query.lastError().text()
                   << "fileType=" << fileType;
    }
    return result;
}

QVariantMap ProjectStore::readProjectMetadata(QString *error) const
{
    if (error) error->clear();
    const int count = projectRecordCount(error);
    if (count != 1) {
        if (error && count >= 0)
            *error = QStringLiteral("工程库必须恰好包含一条工程记录，实际为 %1 条。").arg(count);
        return {};
    }
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT name, point_match_mode, created_at FROM project WHERE id = 1")) || !query.next()) {
        if (error) *error = QStringLiteral("无法读取工程信息：%1").arg(query.lastError().text());
        return {};
    }
    return {{QStringLiteral("name"), query.value(0)}, {QStringLiteral("mode"), query.value(1)}, {QStringLiteral("createdAt"), query.value(2)}};
}

// ====================================================================
// Project
// ====================================================================


int ProjectStore::projectRecordCount(QString *error) const
{
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM project")) || !query.next()) {
        if (error) {
            *error = QStringLiteral("无法检查工程记录数量：%1")
                         .arg(query.lastError().text());
        }
        return -1;
    }
    return query.value(0).toInt();
}

bool ProjectStore::validateSingleProject(QString *error) const
{
    const int count = projectRecordCount(error);
    if (count < 0)
        return false;
    if (count <= 1)
        return true;
    if (error) {
        *error = QStringLiteral("工程库包含 %1 条工程记录；每个 project.db 只允许一个工程。")
                     .arg(count);
    }
    return false;
}

int ProjectStore::ensureProject(const QString &name, const QString &desc,
                                const QString &mode)
{
    QString validationError;
    if (!validateSingleProject(&validationError)) {
        qCritical() << validationError;
        return -1;
    }

    int projectId = 0;
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT id FROM project"))) {
        qCritical() << "Read project metadata failed:" << query.lastError().text();
        return -1;
    }
    if (query.next()) {
        projectId = query.value(0).toInt();
        const bool updateMode = !mode.isEmpty();
        query.prepare(updateMode
            ? "UPDATE project SET name = ?, description = ?, point_match_mode = ? WHERE id = ?"
            : "UPDATE project SET name = ?, description = ? WHERE id = ?");
        query.addBindValue(name);
        query.addBindValue(desc);
        if (updateMode)
            query.addBindValue(mode);
        query.addBindValue(projectId);
        if (!query.exec())
            qWarning() << "Update project metadata failed:" << query.lastError().text();
    } else {
        query.prepare("INSERT INTO project (name, description, point_match_mode) VALUES (?, ?, ?)");
        query.addBindValue(name);
        query.addBindValue(desc);
        query.addBindValue(mode.isEmpty() ? QStringLiteral("station_remote_check") : mode);
        if (!query.exec()) {
            qWarning() << "Create project failed:" << query.lastError().text();
            return -1;
        }
        projectId = query.lastInsertId().toInt();
    }

    // 始终执行迁移：将旧数据（project_id=0/NULL）更新为正确的 project_id
    auto fixProjectId = [&](const QString &table) {
        QSqlQuery upd(m_db);
        upd.prepare(QString("UPDATE %1 SET project_id = ? WHERE project_id IS NULL OR project_id = 0").arg(table));
        upd.addBindValue(projectId);
        int affected = 0;
        if (upd.exec()) affected = upd.numRowsAffected();
        if (affected > 0)
            qDebug() << "Migrated" << affected << "rows in" << table;
    };
    fixProjectId("point_mapping");
    fixProjectId("scd_point");
    fixProjectId("rcd_point");
    fixProjectId("master_point");

    return projectId;
}

QString ProjectStore::projectMode() const
{
    QSqlQuery query(m_db);
    if (!query.exec("SELECT point_match_mode FROM project LIMIT 1") || !query.next())
        return {};
    return query.value(0).toString();
}

bool ProjectStore::relocateProjectFiles(const QString &source, const QString &target, QString *error)
{
    const auto files = getProjectFiles(0, error);
    if (error && !error->isEmpty()) return false;
    for (const auto &file : files) {
        const auto path = file.value("file_path").toString();
        if (!path.startsWith(source + '/')) {
            if (error) *error = QStringLiteral("工程暂存资料路径不属于新建工程。");
            return false;
        }
        QSqlQuery query(m_db);
        query.prepare("UPDATE project_file SET file_path=? WHERE id=?");
        query.addBindValue(target + path.mid(source.size()));
        query.addBindValue(file.value("id"));
        if (!query.exec() || query.numRowsAffected() != 1) {
            if (error) *error = QStringLiteral("工程资料路径更新失败：%1").arg(query.lastError().text());
            return false;
        }
    }
    return true;
}
