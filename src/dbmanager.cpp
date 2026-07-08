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
    // 从资源加载 init_database.sql 执行建表
    QFile sqlFile(":/database/init_database.sql");
    if (!sqlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qCritical() << "Cannot open init_database.sql resource";
        return;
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
        INSERT INTO project (name, station_name, voltage_level, manufacturer,
                             description, scd_path, rcd_path, cime_path,
                             point_table_path, update_time)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(name) DO UPDATE SET
            name            = excluded.name,
            voltage_level   = excluded.voltage_level,
            manufacturer    = excluded.manufacturer,
            description     = excluded.description,
            scd_path        = excluded.scd_path,
            rcd_path        = excluded.rcd_path,
            cime_path       = excluded.cime_path,
            point_table_path = excluded.point_table_path,
            update_time     = CURRENT_TIMESTAMP
    )");
    query.addBindValue(proj.name);
    query.addBindValue(proj.stationName);
    query.addBindValue(proj.voltageLevel);
    query.addBindValue(proj.manufacturer);
    query.addBindValue(proj.description);
    query.addBindValue(proj.scdPath);
    query.addBindValue(proj.rcdPath);
    query.addBindValue(proj.cimePath);
    query.addBindValue(proj.excelPath);

    if (!query.exec()) {
        qWarning() << "Save project failed:" << query.lastError().text();
        return -1;
    }

    // 返回 project_id（新增则 lastInsertId，已有则查回来）
    if (query.numRowsAffected() > 0) {
        // 尝试取 lastInsertId（仅 INSERT 有效）
        QVariant lastId = query.lastInsertId();
        if (lastId.isValid() && lastId.toLongLong() > 0) {
            qDebug() << "=== saveProject via lastInsertId:" << lastId.toInt();
            return lastId.toInt();
        }
    }

    // fallback: 按工程名查 ID
    query.prepare("SELECT id FROM project WHERE name = ?");
    query.addBindValue(proj.name);
    if (query.exec() && query.next()) {
        qDebug() << "=== saveProject via fallback:" << query.value(0).toInt();
        return query.value(0).toInt();
    }

    qDebug() << "=== saveProject return -1 (all methods failed)";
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
    query.prepare("SELECT id, name, station_name, voltage_level, manufacturer, "
                  "description, scd_path, rcd_path, cime_path, point_table_path "
                  "FROM project WHERE id = ?");
    query.addBindValue(id);

    if (query.exec() && query.next()) {
        proj.id           = query.value(0).toInt();
        proj.name         = query.value(1).toString();
        proj.stationName  = query.value(2).toString();
        proj.voltageLevel = query.value(3).toString();
        proj.manufacturer = query.value(4).toString();
        proj.description  = query.value(5).toString();
        proj.scdPath      = query.value(6).toString();
        proj.rcdPath      = query.value(7).toString();
        proj.cimePath     = query.value(8).toString();
        proj.excelPath    = query.value(9).toString();
    }
    return proj;
}

ProjectInfo DBManager::loadProjectByStation(const QString &name)
{
    ProjectInfo proj;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, name, station_name, voltage_level, manufacturer, "
                  "description, scd_path, rcd_path, cime_path, point_table_path "
                  "FROM project WHERE station_name = ?");
    query.addBindValue(name);

    if (query.exec() && query.next()) {
        proj.id           = query.value(0).toInt();
        proj.name         = query.value(1).toString();
        proj.stationName  = query.value(2).toString();
        proj.voltageLevel = query.value(3).toString();
        proj.manufacturer = query.value(4).toString();
        proj.description  = query.value(5).toString();
        proj.scdPath      = query.value(6).toString();
        proj.rcdPath      = query.value(7).toString();
        proj.cimePath     = query.value(8).toString();
        proj.excelPath    = query.value(9).toString();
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
    query.exec("SELECT id, name, station_name, voltage_level, manufacturer, "
               "description, scd_path, rcd_path, cime_path, point_table_path, "
               "create_time FROM project ORDER BY update_time DESC");

    while (query.next()) {
        ProjectInfo p;
        p.id           = query.value(0).toInt();
        p.name         = query.value(1).toString();
        p.stationName  = query.value(2).toString();
        p.voltageLevel = query.value(3).toString();
        p.manufacturer = query.value(4).toString();
        p.description  = query.value(5).toString();
        p.scdPath      = query.value(6).toString();
        p.rcdPath      = query.value(7).toString();
        p.cimePath     = query.value(8).toString();
        p.excelPath    = query.value(9).toString();
        p.createTime   = query.value(10).toString();
        projects.append(p);
    }
    return projects;
}

bool DBManager::updateProjectScdPath(int projectId, const QString &scdPath)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE project SET scd_path = ?, update_time = CURRENT_TIMESTAMP WHERE id = ?");
    query.addBindValue(scdPath);
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Update SCD path failed:" << query.lastError().text();
        return false;
    }
    return true;
}

bool DBManager::updateProjectRcdPath(int projectId, const QString &rcdPath)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE project SET rcd_path = ?, update_time = CURRENT_TIMESTAMP WHERE id = ?");
    query.addBindValue(rcdPath);
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Update RCD path failed:" << query.lastError().text();
        return false;
    }
    return true;
}

bool DBManager::updateProjectCimePath(int projectId, const QString &cimePath)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE project SET cime_path = ?, update_time = CURRENT_TIMESTAMP WHERE id = ?");
    query.addBindValue(cimePath);
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Update CIME path failed:" << query.lastError().text();
        return false;
    }
    return true;
}

bool DBManager::updateProjectExcelPath(int projectId, const QString &excelPath)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE project SET point_table_path = ?, update_time = CURRENT_TIMESTAMP WHERE id = ?");
    query.addBindValue(excelPath);
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Update Excel path failed:" << query.lastError().text();
        return false;
    }
    return true;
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
