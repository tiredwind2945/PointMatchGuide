#include "dbmanager.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>

DBManager& DBManager::instance()
{
    static DBManager inst;
    return inst;
}

DBManager::~DBManager()
{
    closeConfig();
    closeProject();
}

// ====================================================================
// 配置库（config.db）
// ====================================================================

bool DBManager::initConfig(const QString &dbPath)
{
    if (m_configOpen)
        return true;

    m_configDbPath = dbPath;
    m_configDb = QSqlDatabase::addDatabase("QSQLITE", "config_conn");
    m_configDb.setDatabaseName(dbPath);

    if (!m_configDb.open()) {
        qCritical() << "Failed to open config database:" << m_configDb.lastError().text();
        return false;
    }

    {
        QSqlQuery q(m_configDb);
        q.exec("PRAGMA foreign_keys = ON");
    }

    qDebug() << "Config database opened:" << dbPath;
    createConfigTables();
    seedSampleUsers();
    m_configOpen = true;
    return true;
}

void DBManager::closeConfig()
{
    if (m_configOpen && m_configDb.isOpen()) {
        m_configDb.close();
        m_configOpen = false;
    }
}

void DBManager::createConfigTables()
{
    QSqlQuery query(m_configDb);

    query.exec(
        "CREATE TABLE IF NOT EXISTS users ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  username    TEXT NOT NULL UNIQUE,"
        "  password    TEXT NOT NULL,"
        "  role        TEXT NOT NULL DEFAULT 'operator',"
        "  enable      INTEGER NOT NULL DEFAULT 1,"
        "  last_login_time DATETIME,"
        "  created_at  DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );

    query.exec(
        "CREATE TABLE IF NOT EXISTS recent_projects ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name            TEXT NOT NULL,"
        "  path            TEXT NOT NULL UNIQUE,"
        "  station_name    TEXT,"
        "  last_open_time  DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
}

void DBManager::seedSampleUsers()
{
    QSqlQuery check(m_configDb);
    check.exec("SELECT COUNT(*) FROM users");
    if (check.next() && check.value(0).toInt() > 0)
        return;

    QSqlQuery query(m_configDb);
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
    QSqlQuery query(m_configDb);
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
    QSqlQuery query(m_configDb);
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

    QSqlQuery query(m_configDb);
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
    QSqlQuery query(m_configDb);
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

// ====================================================================
// 最近工程
// ====================================================================

int DBManager::addRecentProject(const QString &name, const QString &path,
                                 const QString &stationName)
{
    QSqlQuery query(m_configDb);
    query.prepare(
        "INSERT OR REPLACE INTO recent_projects (name, path, station_name, last_open_time) "
        "VALUES (?, ?, ?, CURRENT_TIMESTAMP)"
    );
    query.addBindValue(name);
    query.addBindValue(path);
    query.addBindValue(stationName);

    if (!query.exec()) {
        qWarning() << "Add recent project failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<RecentProject> DBManager::getRecentProjects()
{
    QVector<RecentProject> list;
    QSqlQuery query(m_configDb);
    query.exec("SELECT id, name, path, station_name, last_open_time "
               "FROM recent_projects ORDER BY last_open_time DESC");

    while (query.next()) {
        RecentProject r;
        r.id = query.value(0).toInt();
        r.name = query.value(1).toString();
        r.path = query.value(2).toString();
        r.stationName = query.value(3).toString();
        r.lastOpenTime = query.value(4).toString();
        list.append(r);
    }
    return list;
}

bool DBManager::removeRecentProject(const QString &path)
{
    QSqlQuery query(m_configDb);
    query.prepare("DELETE FROM recent_projects WHERE path = ?");
    query.addBindValue(path);
    return query.exec();
}

// ====================================================================
// 工程库（project.db）
// ====================================================================

bool DBManager::openProject(const QString &projectDir)
{
    closeProject();

    m_projectDir = projectDir;
    QString dbPath = projectDir + "/project.db";

    if (!QFile::exists(dbPath)) {
        qCritical() << "project.db not found:" << dbPath;
        return false;
    }

    m_projectDb = QSqlDatabase::addDatabase("QSQLITE", "project_conn");
    m_projectDb.setDatabaseName(dbPath);

    if (!m_projectDb.open()) {
        qCritical() << "Failed to open project database:" << m_projectDb.lastError().text();
        m_projectDir.clear();
        return false;
    }

    {
        QSqlQuery q(m_projectDb);
        q.exec("PRAGMA foreign_keys = ON");
    }

    qDebug() << "Project database opened:" << dbPath;
    createProjectTables();
    m_projectOpen = true;
    return true;
}

void DBManager::closeProject()
{
    if (m_projectOpen && m_projectDb.isOpen()) {
        m_projectDb.close();
        m_projectOpen = false;
    }
    m_projectDir.clear();

    // 移除连接名，避免下次 addDatabase 冲突
    if (QSqlDatabase::connectionNames().contains("project_conn"))
        QSqlDatabase::removeDatabase("project_conn");
}

void DBManager::createProjectTables()
{
    QSqlQuery query(m_projectDb);

    query.exec(
        "CREATE TABLE IF NOT EXISTS communication_config ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  master_protocol INTEGER DEFAULT 1,"
        "  master_local_ip TEXT,"
        "  master_local_port INTEGER,"
        "  master_remote_ip TEXT,"
        "  master_remote_port INTEGER,"
        "  device_protocol INTEGER DEFAULT 2,"
        "  device_local_ip TEXT,"
        "  device_local_port INTEGER,"
        "  device_remote_ip TEXT,"
        "  device_remote_port INTEGER,"
        "  monitor_ip      TEXT,"
        "  update_time     DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );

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
        "  create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(file_type, version)"
        ")"
    );

    query.exec(
        "CREATE TABLE IF NOT EXISTS ied ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name        TEXT NOT NULL,"
        "  description TEXT,"
        "  manufacturer TEXT,"
        "  access_point TEXT,"
        "  ip          TEXT"
        ")"
    );

    query.exec(
        "CREATE TABLE IF NOT EXISTS point ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  ied_id      INTEGER,"
        "  name        TEXT,"
        "  description TEXT,"
        "  point_type  INTEGER,"
        "  fc          TEXT,"
        "  ld_inst     TEXT,"
        "  ln_class    TEXT,"
        "  ln_inst     TEXT,"
        "  do_name     TEXT,"
        "  da_name     TEXT,"
        "  reference   TEXT,"
        "  ioa         INTEGER,"
        "  rcd_point_name TEXT,"
        "  master_point_no   INTEGER,"
        "  master_point_name TEXT,"
        "  ied_name    TEXT,"
        "  remark      TEXT,"
        "  FOREIGN KEY(ied_id) REFERENCES ied(id) ON DELETE CASCADE"
        ")"
    );

    // 索引
    query.exec("CREATE INDEX IF NOT EXISTS idx_point_ied ON point(ied_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_point_reference ON point(reference)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_point_ioa ON point(ioa)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_point_type ON point(point_type)");

    // ---- 迁移：为旧数据库补充新增列 ----
    auto addColIfMissing = [&](const QString &colDef) {
        if (!query.exec("ALTER TABLE point ADD COLUMN " + colDef)) {
            // 列已存在时会失败，忽略即可
        }
    };
    addColIfMissing("rcd_point_name TEXT");
    addColIfMissing("ied_name TEXT");
}


// ====================================================================
// communication_config 表操作
// ====================================================================

bool DBManager::saveCommConfig(const CommConfig &cfg)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO communication_config ("
        "  master_local_ip, master_local_port, master_remote_ip, master_remote_port,"
        "  device_local_ip, device_local_port, device_remote_ip, device_remote_port,"
        "  monitor_ip, update_time"
        ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(ROWID) DO UPDATE SET"
        "  master_local_ip=excluded.master_local_ip,"
        "  master_local_port=excluded.master_local_port,"
        "  master_remote_ip=excluded.master_remote_ip,"
        "  master_remote_port=excluded.master_remote_port,"
        "  device_local_ip=excluded.device_local_ip,"
        "  device_local_port=excluded.device_local_port,"
        "  device_remote_ip=excluded.device_remote_ip,"
        "  device_remote_port=excluded.device_remote_port,"
        "  monitor_ip=excluded.monitor_ip,"
        "  update_time=CURRENT_TIMESTAMP"
    );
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

CommConfig DBManager::loadCommConfig()
{
    CommConfig cfg;
    QSqlQuery query(m_projectDb);
    query.exec("SELECT master_local_ip, master_local_port, master_remote_ip, master_remote_port,"
               "  device_local_ip, device_local_port, device_remote_ip, device_remote_port,"
               "  monitor_ip FROM communication_config LIMIT 1");

    if (query.next()) {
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

// ====================================================================
// project_file 表操作
// ====================================================================

QString DBManager::getNextFileVersion(int fileType)
{
    QSqlQuery query(m_projectDb);
    query.prepare("SELECT version FROM project_file WHERE file_type = ? ORDER BY version DESC LIMIT 1");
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

int DBManager::saveProjectFile(int fileType, const QString &version,
                                const QString &fileName, const QString &filePath,
                                qint64 fileSize, const QString &md5)
{
    QString actualVersion = version;
    if (actualVersion.isEmpty())
        actualVersion = getNextFileVersion(fileType);

    QSqlQuery query(m_projectDb);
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
    QSqlQuery update(m_projectDb);
    update.prepare("UPDATE project_file SET is_current = 0 WHERE file_type = ? AND id != ?");
    update.addBindValue(fileType);
    update.addBindValue(newId);
    update.exec();

    return newId;
}

bool DBManager::setProjectFileCurrent(int fileType, int fileId)
{
    QSqlQuery query(m_projectDb);
    query.prepare("UPDATE project_file SET is_current = 0 WHERE file_type = ?");
    query.addBindValue(fileType);
    query.exec();

    if (fileId <= 0)
        return true;  // 仅清除，不设新 current

    query.prepare("UPDATE project_file SET is_current = 1 WHERE id = ?");
    query.addBindValue(fileId);
    if (!query.exec()) {
        qWarning() << "Set current flag failed:" << query.lastError().text();
        return false;
    }
    return true;
}

QVector<QVariantMap> DBManager::getProjectFiles(int fileType)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_projectDb);

    QString sql = "SELECT id, file_type, version, file_name, file_path, file_size, md5, is_current, create_time "
                  "FROM project_file";
    if (fileType > 0)
        sql += " WHERE file_type = ?";
    sql += " ORDER BY file_type, version DESC";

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
            result.append(row);
        }
    }
    return result;
}

// ====================================================================
// ied 表操作
// ====================================================================

int DBManager::saveIED(const QString &name, const QString &manufacturer,
                        const QString &description, const QString &accessPoint,
                        const QString &ip)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO ied (name, description, manufacturer, access_point, ip)"
        " VALUES (?, ?, ?, ?, ?)"
    );
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(manufacturer);
    query.addBindValue(accessPoint);
    query.addBindValue(ip);

    if (!query.exec()) {
        qWarning() << "Save IED failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool DBManager::hasIEDs()
{
    QSqlQuery query(m_projectDb);
    query.exec("SELECT COUNT(*) FROM ied");
    return query.next() && query.value(0).toInt() > 0;
}

void DBManager::deleteAllIEDs()
{
    QSqlQuery query(m_projectDb);
    query.exec("DELETE FROM ied");
}

// ====================================================================
// point 表操作
// ====================================================================

bool DBManager::savePoint(int iedId, const QString &name, const QString &description,
                           int pointType, const QString &fc,
                           const QString &ldInst, const QString &lnClass,
                           const QString &lnInst, const QString &doName,
                           const QString &daName, const QString &reference,
                           const QString &iedName)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO point (ied_id, name, description, point_type, fc,"
        "  ld_inst, ln_class, ln_inst, do_name, da_name, reference, ied_name)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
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
    query.addBindValue(iedName);

    if (!query.exec()) {
        qWarning() << "Save point failed:" << query.lastError().text();
        return false;
    }
    return true;
}

// ====================================================================
// 查询方法
// ====================================================================

QVector<QVariantMap> DBManager::loadIeds()
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_projectDb);
    query.exec("SELECT id, name, description, manufacturer, access_point, ip FROM ied ORDER BY name");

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
    return result;
}

QVector<QVariantMap> DBManager::loadPointsByIed(int iedId)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT id, ied_id, name, description, point_type, fc,"
        "  ld_inst, ln_class, ln_inst, do_name, da_name, reference, ioa,"
        "  rcd_point_name, master_point_no, master_point_name, ied_name"
        " FROM point WHERE ied_id = ? ORDER BY id"
    );
    query.addBindValue(iedId);

    while (query.next()) {
        QVariantMap pt;
        pt["id"]              = query.value(0);
        pt["ied_id"]          = query.value(1);
        pt["name"]            = query.value(2);
        pt["description"]     = query.value(3);
        pt["point_type"]      = query.value(4);
        pt["fc"]              = query.value(5);
        pt["ld_inst"]         = query.value(6);
        pt["ln_class"]        = query.value(7);
        pt["ln_inst"]         = query.value(8);
        pt["do_name"]         = query.value(9);
        pt["da_name"]         = query.value(10);
        pt["reference"]       = query.value(11);
        pt["ioa"]             = query.value(12);
        pt["rcd_point_name"]    = query.value(13);
        pt["master_point_no"]   = query.value(14);
        pt["master_point_name"] = query.value(15);
        pt["ied_name"]          = query.value(16);
        result.append(pt);
    }
    return result;
}

QVector<QVariantMap> DBManager::loadAllPoints()
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_projectDb);
    query.exec(
        "SELECT id, ied_id, name, description, point_type, fc,"
        "  ld_inst, ln_class, ln_inst, do_name, da_name, reference, ioa,"
        "  rcd_point_name, master_point_no, master_point_name, ied_name"
        " FROM point ORDER BY id"
    );

    while (query.next()) {
        QVariantMap pt;
        pt["id"]              = query.value(0);
        pt["ied_id"]          = query.value(1);
        pt["name"]            = query.value(2);
        pt["description"]     = query.value(3);
        pt["point_type"]      = query.value(4);
        pt["fc"]              = query.value(5);
        pt["ld_inst"]         = query.value(6);
        pt["ln_class"]        = query.value(7);
        pt["ln_inst"]         = query.value(8);
        pt["do_name"]         = query.value(9);
        pt["da_name"]         = query.value(10);
        pt["reference"]       = query.value(11);
        pt["ioa"]             = query.value(12);
        pt["rcd_point_name"]    = query.value(13);
        pt["master_point_no"]   = query.value(14);
        pt["master_point_name"] = query.value(15);
        pt["ied_name"]          = query.value(16);
        result.append(pt);
    }
    return result;
}

// ====================================================================
// 点表更新方法
// ====================================================================

bool DBManager::updatePointIoa(const QString &reference, int ioa,
                                const QString &rcdName)
{
    QSqlQuery query(m_projectDb);
    if (rcdName.isEmpty()) {
        query.prepare("UPDATE point SET ioa = ? WHERE reference = ?");
        query.addBindValue(ioa);
        query.addBindValue(reference);
    } else {
        query.prepare("UPDATE point SET ioa = ?, rcd_point_name = ? WHERE reference = ?");
        query.addBindValue(ioa);
        query.addBindValue(rcdName);
        query.addBindValue(reference);
    }

    if (!query.exec()) {
        qWarning() << "Update point IOA failed:" << query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 0) {
        qWarning() << "Update point IOA: no row matched for reference:" << reference;
        return false;
    }
    return true;
}

bool DBManager::updatePointIoaByPrefix(const QString &refPrefix, int ioa)
{
    if (refPrefix.isEmpty()) return false;
    QSqlQuery query(m_projectDb);
    query.prepare("UPDATE point SET ioa = ? WHERE reference LIKE ?");
    query.addBindValue(ioa);
    query.addBindValue(refPrefix + "%");

    if (!query.exec()) {
        qWarning() << "Update point IOA by prefix failed:" << query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 0) {
        qWarning() << "Update point IOA by prefix: no row matched for:" << refPrefix;
        return false;
    }
    return true;
}

bool DBManager::updatePointMasterInfo(const QString &reference, int masterPointNo,
                                       const QString &masterPointName)
{
    QSqlQuery query(m_projectDb);
    query.prepare("UPDATE point SET master_point_no = ?, master_point_name = ? WHERE reference = ?");
    query.addBindValue(masterPointNo);
    query.addBindValue(masterPointName);
    query.addBindValue(reference);

    if (!query.exec()) {
        qWarning() << "Update point master info failed:" << query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 0) {
        qWarning() << "Update point master info: no row matched for reference:" << reference;
        return false;
    }
    return true;
}

bool DBManager::updatePointMasterInfoByIoa(int ioa, int masterPointNo,
                                             const QString &masterPointName)
{
    QSqlQuery query(m_projectDb);
    query.prepare("UPDATE point SET master_point_no = ?, master_point_name = ? WHERE ioa = ?");
    query.addBindValue(masterPointNo);
    query.addBindValue(masterPointName);
    query.addBindValue(ioa);

    if (!query.exec()) {
        qWarning() << "Update point master info by IOA failed:" << query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 0) {
        qWarning() << "Update point master info by IOA: no row matched for IOA:" << ioa;
        return false;
    }
    return true;
}

bool DBManager::upsertMasterPoint(int masterPointNo, const QString &masterPointName)
{
    // 先尝试更新已有记录
    QSqlQuery query(m_projectDb);
    query.prepare("UPDATE point SET master_point_name = ? WHERE master_point_no = ?");
    query.addBindValue(masterPointName);
    query.addBindValue(masterPointNo);

    if (query.exec() && query.numRowsAffected() > 0)
        return true;

    // 不存在则插入新记录
    query.prepare(
        "INSERT INTO point (master_point_no, master_point_name) VALUES (?, ?)");
    query.addBindValue(masterPointNo);
    query.addBindValue(masterPointName);

    if (!query.exec()) {
        qWarning() << "Insert master point failed:" << query.lastError().text();
        return false;
    }
    return true;
}
