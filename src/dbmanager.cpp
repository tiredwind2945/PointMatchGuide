#include "dbmanager.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QCoreApplication>

DBManager& DBManager::instance()
{
    static DBManager inst;
    return inst;
}

DBManager::~DBManager()
{
    close();
}

bool DBManager::init(const QString &dbPath)
{
    if (m_initialized)
        return true;

    m_db = QSqlDatabase::addDatabase("QSQLITE");
    m_db.setDatabaseName(dbPath);

    if (!m_db.open()) {
        qCritical() << "Failed to open database:" << m_db.lastError().text();
        return false;
    }
    // 启用外键约束（SQLite 默认关闭）
    {
        QSqlQuery q(m_db);
        q.exec("PRAGMA foreign_keys = ON");
    }

    qDebug() << "Database opened:" << dbPath;
    createTables();
    // 兼容旧库：确保 project.name 有唯一索引（ON CONFLICT(name) 依赖它）
    {
        QSqlQuery q(m_db);
        q.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_project_name ON project(name)");
    }
    // 兼容旧库：为已有 project 表补充 manufacturer 列
    {
        QSqlQuery q(m_db);
        q.exec("ALTER TABLE project ADD COLUMN manufacturer TEXT");
        // 忽略错误（列已存在时 ALTER 会报错，不影响运行）
    }
    seedSampleUsers();
    m_initialized = true;
    return true;
}

void DBManager::close()
{
    if (m_db.isOpen()) {
        m_db.close();
        m_initialized = false;
    }
}

void DBManager::createTables()
{
    // 从源码目录加载 database/init_database.sql（开发阶段使用）
    // 二进制路径: dep/bin/pointmatchguide
    // SQL路径:    src/pointmatchguide/database/init_database.sql
    QString sqlPath = QCoreApplication::applicationDirPath()
                      + "/../../src/pointmatchguide/database/init_database.sql";
    QFile sqlFile(sqlPath);
    if (!sqlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // fallback：尝试从工作目录加载
        sqlFile.setFileName("database/init_database.sql");
        if (!sqlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qCritical() << "Cannot open init_database.sql at" << sqlPath;
            return;
        }
    }

    QString sql = sqlFile.readAll();
    sqlFile.close();

    // 按 ; 分割逐条执行
    const QStringList statements = sql.split(';', Qt::SkipEmptyParts);
    for (const QString &stmt : statements) {
        QString trimmed = stmt.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith("--"))
            continue;

        QSqlQuery query(m_db);
        if (!query.exec(trimmed)) {
            // PRAGMA foreign_keys 可能已设置，跳过错误
            if (!trimmed.startsWith("PRAGMA", Qt::CaseInsensitive))
                qWarning() << "SQL exec failed:" << query.lastError().text()
                           << "\n  SQL:" << trimmed.left(80);
        }
    }

    // ---- 数据库迁移：补全旧版模板库缺失的列 ----
    auto addColumnIfMissing = [&](const QString &table, const QString &colDef) {
        QSqlQuery q(m_db);
        q.exec(QString("SELECT COUNT(*) FROM pragma_table_info('%1') WHERE name='%2'")
                   .arg(table, colDef.section(' ', 0, 0)));
        if (q.next() && q.value(0).toInt() == 0) {
            QString alterSql = QString("ALTER TABLE %1 ADD COLUMN %2").arg(table, colDef);
            if (!q.exec(alterSql))
                qWarning() << "Migration failed:" << q.lastError().text() << alterSql;
        }
    };
    addColumnIfMissing("project", "version TEXT DEFAULT '1.0'");
    addColumnIfMissing("project", "manufacturer TEXT");
    addColumnIfMissing("project", "scd_path TEXT");
    addColumnIfMissing("project", "rcd_path TEXT");
    addColumnIfMissing("project", "cime_path TEXT");
    addColumnIfMissing("project", "point_table_path TEXT");
}

void DBManager::seedSampleUsers()
{
    QSqlQuery check(m_db);
    check.exec("SELECT COUNT(*) FROM users");
    if (check.next() && check.value(0).toInt() > 0)
        return; // 已有用户，不重复插入

    QSqlQuery query(m_db);
    query.prepare("INSERT OR IGNORE INTO users (username, password, role) VALUES (?, ?, ?)");

    struct { const char *u, *p, *r; } samples[] = {
        {"admin",    "admin123", "管理员"},
        {"operator", "op123",    "操作员"},
        {"viewer",   "view123",  "只读用户"},
    };

    for (auto &s : samples) {
        query.addBindValue(QString(s.u));
        query.addBindValue(QString(s.p));
        query.addBindValue(QString(s.r));
        if (!query.exec())
            qWarning() << "Seed user failed:" << s.u << query.lastError().text();
    }

    qDebug() << "Sample users seeded";
}

bool DBManager::login(const QString &username, const QString &password, UserInfo *out)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT id, username, password, role FROM users WHERE username = ? AND password = ?");
    query.addBindValue(username);
    query.addBindValue(password);

    if (!query.exec() || !query.next())
        return false;

    if (out) {
        out->id = query.value(0).toInt();
        out->username = query.value(1).toString();
        out->password = query.value(2).toString();
        out->role = query.value(3).toString();
    }
    return true;
}

bool DBManager::addUser(const QString &username, const QString &password, const QString &role)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO users (username, password, role) VALUES (?, ?, ?)");
    query.addBindValue(username);
    query.addBindValue(password);
    query.addBindValue(role);

    if (!query.exec()) {
        qWarning() << "Add user failed:" << query.lastError().text();
        return false;
    }
    return true;
}

bool DBManager::deleteUser(int userId)
{
    if (userId == m_currentUserId) {
        qWarning() << "Cannot delete current user:" << userId;
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM users WHERE id = ?");
    query.addBindValue(userId);

    if (!query.exec()) {
        qWarning() << "Delete user failed:" << query.lastError().text();
        return false;
    }
    return true;
}

QVector<UserInfo> DBManager::getAllUsers()
{
    QVector<UserInfo> users;
    QSqlQuery query(m_db);
    query.exec("SELECT id, username, password, role FROM users ORDER BY id");

    while (query.next()) {
        UserInfo u;
        u.id = query.value(0).toInt();
        u.username = query.value(1).toString();
        u.password = query.value(2).toString();
        u.role = query.value(3).toString();
        users.append(u);
    }
    return users;
}

// ============================================================================
// project / communication_config 表操作
// ============================================================================

int DBManager::saveProject(const ProjectInfo &proj)
{
    // UPSERT: 按 station_name 匹配，存在则更新
    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO project (name, station_name, voltage_level, description,
                             version, update_time)
        VALUES (?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(name) DO UPDATE SET
            station_name    = excluded.station_name,
            voltage_level   = excluded.voltage_level,
            description     = excluded.description,
            version         = excluded.version,
            update_time     = CURRENT_TIMESTAMP
    )");
    query.addBindValue(proj.name);
    query.addBindValue(proj.stationName);
    query.addBindValue(proj.voltageLevel);
    query.addBindValue(proj.description);
    query.addBindValue(proj.version.isEmpty() ? "1.0" : proj.version);

    if (!query.exec()) {
        qWarning() << "Save project failed:" << query.lastError().text();
        return -1;
    }

    // 注意：在 SQLite 旧版本（< 3.37.2）中，UPSERT 触发 UPDATE 时
    // lastInsertId() / last_insert_rowid() 不会返回被更新行的 rowid，
    // 因此不能依赖它——始终通过 name 查询来获取正确的 project_id。
    QVariant lastId = query.lastInsertId();
    Q_UNUSED(lastId);
    qDebug() << "=== saveProject debug: name=" << proj.name;

    // 按工程名查 ID（兼容 UPSERT 下 lastInsertId 可能错误的场景）
    query.prepare("SELECT id FROM project WHERE name = ?");
    query.addBindValue(proj.name);
    if (query.exec() && query.next()) {
        int id = query.value(0).toInt();
        qDebug() << "=== saveProject via name lookup:" << id;
        return id;
    }

    qWarning() << "=== saveProject failed: cannot find project by name:" << proj.name;
    return -1;
}

bool DBManager::saveCommConfig(const CommConfig &cfg)
{
    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO communication_config (
            project_id, master_local_ip, master_local_port, master_remote_ip, master_remote_port,
            device_local_ip, device_local_port, device_remote_ip, device_remote_port,
            monitor_ip, update_time
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(project_id) DO UPDATE SET
            master_local_ip     = excluded.master_local_ip,
            master_local_port   = excluded.master_local_port,
            master_remote_ip    = excluded.master_remote_ip,
            master_remote_port  = excluded.master_remote_port,
            device_local_ip     = excluded.device_local_ip,
            device_local_port   = excluded.device_local_port,
            device_remote_ip    = excluded.device_remote_ip,
            device_remote_port  = excluded.device_remote_port,
            monitor_ip          = excluded.monitor_ip,
            update_time         = CURRENT_TIMESTAMP
    )");
    query.addBindValue(cfg.projectId);
    query.addBindValue(cfg.masterLocalIp);
    query.addBindValue(cfg.masterLocalPort);
    query.addBindValue(cfg.masterRemoteIp);
    query.addBindValue(cfg.masterRemotePort);
    query.addBindValue(cfg.deviceLocalIp);
    query.addBindValue(cfg.deviceLocalPort);
    query.addBindValue(cfg.deviceRemoteIp);
    query.addBindValue(cfg.deviceRemotePort);
    query.addBindValue(cfg.monitorIp);

    if (!query.exec()) {
        qWarning() << "Save comm config failed:" << query.lastError().text();
        return false;
    }
    return true;
}

ProjectInfo DBManager::loadProject(int id)
{
    ProjectInfo proj;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, name, station_name, voltage_level, description, "
                  "version, create_time "
                  "FROM project WHERE id = ?");
    query.addBindValue(id);

    if (query.exec() && query.next()) {
        proj.id           = query.value(0).toInt();
        proj.name         = query.value(1).toString();
        proj.stationName  = query.value(2).toString();
        proj.voltageLevel = query.value(3).toString();
        proj.description  = query.value(4).toString();
        proj.version      = query.value(5).toString();
        proj.createTime   = query.value(6).toString();
    }
    return proj;
}

ProjectInfo DBManager::loadProjectByStation(const QString &name)
{
    ProjectInfo proj;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, name, station_name, voltage_level, description, "
                  "version, create_time "
                  "FROM project WHERE station_name = ?");
    query.addBindValue(name);

    if (query.exec() && query.next()) {
        proj.id           = query.value(0).toInt();
        proj.name         = query.value(1).toString();
        proj.stationName  = query.value(2).toString();
        proj.voltageLevel = query.value(3).toString();
        proj.description  = query.value(4).toString();
        proj.version      = query.value(5).toString();
        proj.createTime   = query.value(6).toString();
    }
    return proj;
}

CommConfig DBManager::loadCommConfig(int projectId)
{
    CommConfig cfg;
    cfg.projectId = projectId;
    QSqlQuery query(m_db);
    query.prepare("SELECT master_local_ip, master_local_port, master_remote_ip, master_remote_port, "
                  "device_local_ip, device_local_port, device_remote_ip, device_remote_port, "
                  "monitor_ip FROM communication_config WHERE project_id = ?");
    query.addBindValue(projectId);

    if (query.exec() && query.next()) {
        cfg.masterLocalIp     = query.value(0).toString();
        cfg.masterLocalPort   = query.value(1).toInt();
        cfg.masterRemoteIp    = query.value(2).toString();
        cfg.masterRemotePort  = query.value(3).toInt();
        cfg.deviceLocalIp     = query.value(4).toString();
        cfg.deviceLocalPort   = query.value(5).toInt();
        cfg.deviceRemoteIp    = query.value(6).toString();
        cfg.deviceRemotePort  = query.value(7).toInt();
        cfg.monitorIp         = query.value(8).toString();
    }
    return cfg;
}

QVector<ProjectInfo> DBManager::getAllProjects()
{
    QVector<ProjectInfo> projects;
    QSqlQuery query(m_db);
    query.exec("SELECT id, name, station_name, voltage_level, description, "
               "version, create_time "
               "FROM project ORDER BY update_time DESC");

    while (query.next()) {
        ProjectInfo p;
        p.id           = query.value(0).toInt();
        p.name         = query.value(1).toString();
        p.stationName  = query.value(2).toString();
        p.voltageLevel = query.value(3).toString();
        p.description  = query.value(4).toString();
        p.version      = query.value(5).toString();
        p.createTime   = query.value(6).toString();
        projects.append(p);
    }
    return projects;
}

bool DBManager::deleteProject(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM project WHERE id = ?");
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Delete project failed:" << query.lastError().text();
        return false;
    }
    // 外键 ON DELETE CASCADE 会自动清理 communication_config
    return true;
}

int DBManager::saveIED(int projectId, const QString &name,
                       const QString &manufacturer, const QString &description,
                       const QString &accessPoint, const QString &ip)
{
    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO ied (project_id, name, description, manufacturer, access_point, ip)
        VALUES (?, ?, ?, ?, ?, ?)
    )");
    query.addBindValue(projectId);
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(manufacturer);
    query.addBindValue(accessPoint);
    query.addBindValue(ip);

    if (!query.exec()) {
        qWarning() << "Save IED failed:" << query.lastError().text();
        qDebug() << "=== saveIED params: projectId=" << projectId
                 << "name=" << name << "manufacturer=" << manufacturer;
        return -1;
    }
    int id = query.lastInsertId().toInt();
    qDebug() << "=== saveIED success: id=" << id << "name=" << name;
    return id;
}

bool DBManager::hasProjectIEDs(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT COUNT(*) FROM ied WHERE project_id = ?");
    query.addBindValue(projectId);
    if (query.exec() && query.next())
        return query.value(0).toInt() > 0;
    return false;
}

void DBManager::deleteProjectIEDs(int projectId)
{
    QSqlQuery query(m_db);
    // 外键 ON DELETE CASCADE 会自动删除关联的 point
    query.prepare("DELETE FROM ied WHERE project_id = ?");
    query.addBindValue(projectId);
    if (!query.exec())
        qWarning() << "Delete IEDs failed:" << query.lastError().text();
}

bool DBManager::savePoint(int projectId, int iedId,
                          const QString &name, const QString &description,
                          int pointType, const QString &fc,
                          const QString &ldInst, const QString &lnClass,
                          const QString &lnInst, const QString &doName,
                          const QString &daName, const QString &reference)
{
    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO point (project_id, ied_id, name, description, point_type, fc,
                           ld_inst, ln_class, ln_inst, do_name, da_name, reference)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");
    query.addBindValue(projectId);
    query.addBindValue(iedId);
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(pointType);
    query.addBindValue(fc);
    query.addBindValue(ldInst);
    query.addBindValue(lnClass);
    query.addBindValue(lnInst);
    query.addBindValue(doName);
    query.addBindValue(daName);
    query.addBindValue(reference);

    if (!query.exec()) {
        qWarning() << "Save point failed:" << query.lastError().text();
        return false;
    }
    return true;
}

// ============================================================================
// project_file 表操作
// ============================================================================

QString DBManager::getNextFileVersion(int projectId, int fileType)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT MAX(CAST(version AS REAL)) FROM project_file "
                  "WHERE project_id = ? AND file_type = ?");
    query.addBindValue(projectId);
    query.addBindValue(fileType);

    if (query.exec() && query.next() && !query.value(0).isNull()) {
        double maxVer = query.value(0).toDouble();
        int nextMajor = static_cast<int>(maxVer) + 1;
        return QString::number(nextMajor);
    }
    // 没有历史版本，从 1 开始
    return "1";
}

int DBManager::saveProjectFile(int projectId, int fileType,
                               const QString &version,
                               const QString &fileName,
                               const QString &filePath,
                               qint64 fileSize,
                               const QString &md5)
{
    // 自动版本管理：当 version 为 "1.0"（旧代码硬编码值）时，自动获取下一个版本号
    QString actualVersion = version;
    if (actualVersion == "1.0") {
        actualVersion = getNextFileVersion(projectId, fileType);
        qDebug() << "=== saveProjectFile auto version:" << actualVersion;
    } else if (actualVersion.isEmpty()) {
        actualVersion = getNextFileVersion(projectId, fileType);
    }

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO project_file (project_id, file_type, version,
                                  file_name, file_path, file_size, md5,
                                  is_current, create_time)
        VALUES (?, ?, ?, ?, ?, ?, ?, 1, CURRENT_TIMESTAMP)
        ON CONFLICT(project_id, file_type, version) DO UPDATE SET
            file_name   = excluded.file_name,
            file_path   = excluded.file_path,
            file_size   = excluded.file_size,
            md5         = excluded.md5,
            is_current  = 1,
            create_time = CURRENT_TIMESTAMP
    )");
    query.addBindValue(projectId);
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

    qDebug() << "=== saveProjectFile success: projectId=" << projectId
             << "fileName=" << fileName;

    // 获取 upsert 后的记录 ID
    int newId = query.lastInsertId().toInt();

    // 将同类型其他版本的 is_current 置 0
    QSqlQuery update(m_db);
    update.prepare("UPDATE project_file SET is_current = 0 "
                   "WHERE project_id = ? AND file_type = ? AND id != ?");
    update.addBindValue(projectId);
    update.addBindValue(fileType);
    update.addBindValue(newId);
    update.exec();

    return newId;
}

bool DBManager::setProjectFileCurrent(int projectId, int fileType, int fileId)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE project_file SET is_current = 0 "
                   "WHERE project_id = ? AND file_type = ?");
    query.addBindValue(projectId);
    query.addBindValue(fileType);
    if (!query.exec()) {
        qWarning() << "Clear current flag failed:" << query.lastError().text();
        return false;
    }

    query.prepare("UPDATE project_file SET is_current = 1 WHERE id = ?");
    query.addBindValue(fileId);
    if (!query.exec()) {
        qWarning() << "Set current flag failed:" << query.lastError().text();
        return false;
    }
    return true;
}

QVector<QVariantMap> DBManager::getProjectFiles(int projectId, int fileType)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);

    QString sql = "SELECT id, project_id, file_type, version, file_name, "
                  "file_path, file_size, md5, is_current, create_time "
                  "FROM project_file WHERE project_id = ?";
    if (fileType > 0)
        sql += " AND file_type = ?";
    sql += " ORDER BY file_type, version DESC";

    query.prepare(sql);
    query.addBindValue(projectId);
    if (fileType > 0)
        query.addBindValue(fileType);

    if (query.exec()) {
        while (query.next()) {
            QVariantMap row;
            row["id"]         = query.value(0);
            row["project_id"] = query.value(1);
            row["file_type"]  = query.value(2);
            row["version"]    = query.value(3);
            row["file_name"]  = query.value(4);
            row["file_path"]  = query.value(5);
            row["file_size"]  = query.value(6);
            row["md5"]        = query.value(7);
            row["is_current"] = query.value(8);
            row["create_time"]= query.value(9);
            result.append(row);
        }
    }
    return result;
}

// ============================================================================
// 查询方法
// ============================================================================

QVector<QVariantMap> DBManager::loadIeds(int projectId)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, name, description, manufacturer, access_point, ip "
                  "FROM ied WHERE project_id = ? ORDER BY name");
    query.addBindValue(projectId);

    if (query.exec()) {
        while (query.next()) {
            QVariantMap ied;
            ied["id"]           = query.value(0);
            ied["name"]         = query.value(1);
            ied["description"]  = query.value(2);
            ied["manufacturer"] = query.value(3);
            ied["access_point"] = query.value(4);
            ied["ip"]           = query.value(5);
            result.append(ied);
        }
    }
    return result;
}

QVector<QVariantMap> DBManager::loadPointsByIed(int iedId)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, name, description, point_type, fc, "
                  "ld_inst, ln_class, ln_inst, do_name, da_name, reference, "
                  "ioa, master_name "
                  "FROM point WHERE ied_id = ? ORDER BY id");
    query.addBindValue(iedId);

    if (query.exec()) {
        while (query.next()) {
            QVariantMap pt;
            pt["id"]          = query.value(0);
            pt["name"]        = query.value(1);
            pt["description"] = query.value(2);
            pt["point_type"]  = query.value(3);
            pt["fc"]          = query.value(4);
            pt["ld_inst"]     = query.value(5);
            pt["ln_class"]    = query.value(6);
            pt["ln_inst"]     = query.value(7);
            pt["do_name"]     = query.value(8);
            pt["da_name"]     = query.value(9);
            pt["reference"]   = query.value(10);
            pt["ioa"]         = query.value(11);
            pt["master_name"] = query.value(12);
            result.append(pt);
        }
    }
    return result;
}

QVector<QVariantMap> DBManager::loadPointsByProject(int projectId)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, ied_id, name, description, point_type, fc, "
                  "ld_inst, ln_class, ln_inst, do_name, da_name, reference, "
                  "ioa, master_name "
                  "FROM point WHERE project_id = ? ORDER BY ied_id, id");
    query.addBindValue(projectId);

    if (query.exec()) {
        while (query.next()) {
            QVariantMap pt;
            pt["id"]          = query.value(0);
            pt["ied_id"]      = query.value(1);
            pt["name"]        = query.value(2);
            pt["description"] = query.value(3);
            pt["point_type"]  = query.value(4);
            pt["fc"]          = query.value(5);
            pt["ld_inst"]     = query.value(6);
            pt["ln_class"]    = query.value(7);
            pt["ln_inst"]     = query.value(8);
            pt["do_name"]     = query.value(9);
            pt["da_name"]     = query.value(10);
            pt["reference"]   = query.value(11);
            pt["ioa"]         = query.value(12);
            pt["master_name"] = query.value(13);
            result.append(pt);
        }
    }
    return result;
}

// ============================================================================
// 点表更新方法
// ============================================================================

bool DBManager::updatePointIoa(int projectId, const QString &reference, int ioa)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE point SET ioa = ? "
                  "WHERE project_id = ? AND reference = ?");
    query.addBindValue(ioa);
    query.addBindValue(projectId);
    query.addBindValue(reference);

    if (!query.exec()) {
        qWarning() << "Update point ioa failed:" << query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 0)
        qDebug() << "No point matched for ioa update, ref:" << reference;
    return true;
}

bool DBManager::updatePointMasterName(int projectId, const QString &reference,
                                      const QString &masterName)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE point SET master_name = ? "
                  "WHERE project_id = ? AND reference = ?");
    query.addBindValue(masterName);
    query.addBindValue(projectId);
    query.addBindValue(reference);

    if (!query.exec()) {
        qWarning() << "Update point master_name failed:" << query.lastError().text();
        return false;
    }
    return true;
}
