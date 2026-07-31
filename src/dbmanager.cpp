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
    m_currentProjectId = 0;

    // 移除连接名，避免下次 addDatabase 冲突
    if (QSqlDatabase::connectionNames().contains("project_conn"))
        QSqlDatabase::removeDatabase("project_conn");
}

void DBManager::createProjectTables()
{
    QSqlQuery query(m_projectDb);

    query.exec("PRAGMA foreign_keys = ON");

    // ---- 工程 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS project ("
        "  id           INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name         TEXT NOT NULL,"
        "  description  TEXT,"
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
        "  create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(file_type, version)"
        ")"
    );

    // ---- IED ----
    // 旧版 ied 表缺少 A/B 网字段，不做数据迁移，历史数据全部丢弃后重建。
    // 仅当表仍是旧结构（缺 ip_b 列）时重建一次，避免每次打开工程都清空数据。
    {
        QSqlQuery chk(m_projectDb);
        if (!chk.exec("SELECT ip_b FROM ied LIMIT 1")) {
            query.exec("PRAGMA foreign_keys = OFF");
            query.exec("DROP TABLE IF EXISTS ied");
            query.exec("PRAGMA foreign_keys = ON");
        }
    }
    query.exec(
        "CREATE TABLE IF NOT EXISTS ied ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name        TEXT NOT NULL,"
        "  description TEXT,"
        "  manufacturer TEXT,"
        "  access_point TEXT,"
        "  ip          TEXT,"
        "  subnet      TEXT,"
        "  gateway     TEXT,"
        "  ip_b        TEXT,"
        "  subnet_b    TEXT,"
        "  gateway_b   TEXT"
        ")"
    );

    // ---- SCD 点表 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS scd_point ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id  INTEGER NOT NULL,"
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
        "  ied_name    TEXT,"
        "  remark      TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(ied_id) REFERENCES ied(id) ON DELETE CASCADE,"
        "  UNIQUE(project_id, reference)"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_scd_ref ON scd_point(reference)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_scd_project ON scd_point(project_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_scd_ied ON scd_point(ied_id)");

    // ---- RCD 点表 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS rcd_point ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id  INTEGER NOT NULL,"
        "  point_no    INTEGER,"
        "  point_type  INTEGER,"
        "  name        TEXT,"
        "  description TEXT,"
        "  alias       TEXT,"
        "  reference   TEXT,"
        "  negative    INTEGER,"
        "  time_tag    INTEGER,"
        "  private_info TEXT,"
        "  remark      TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_rcd_project ON rcd_point(project_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_rcd_ref ON rcd_point(reference)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_rcd_point_no ON rcd_point(point_no)");

    // ---- 主站点表 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS master_point ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id      INTEGER NOT NULL,"
        "  master_point_no INTEGER NOT NULL,"
        "  name            TEXT,"
        "  description     TEXT,"
        "  point_type      INTEGER,"
        "  ioa             INTEGER,"
        "  asdu            INTEGER,"
        "  remark          TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_project ON master_point(project_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_no ON master_point(master_point_no)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_ioa ON master_point(ioa)");

    // ---- CIME 数据 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS cime_records ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  cime_type       VARCHAR(64) NOT NULL,"
        "  mrid            VARCHAR(64) NOT NULL UNIQUE,"
        "  name            VARCHAR(128),"
        "  path_name       VARCHAR(255) NOT NULL,"
        "  substation_id   VARCHAR(64),"
        "  voltage_level_id VARCHAR(64),"
        "  bay_id          VARCHAR(64),"
        "  p_measure       REAL,"
        "  q_measure       REAL,"
        "  i_measure       REAL,"
        "  file_md5        VARCHAR(32) NOT NULL,"
        "  updated_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP"
        ")"
    );

    // ---- 点映射 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS point_mapping ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id      INTEGER NOT NULL,"
        "  scd_point_id    INTEGER,"
        "  rcd_point_id    INTEGER,"
        "  master_point_id INTEGER,"
        "  cime_record_id  INTEGER,"
        "  similarity      REAL DEFAULT 0.0,"
        "  mapping_status  VARCHAR(32) NOT NULL DEFAULT 'UNMAPPED',"
        "  operator_name   VARCHAR(64),"
        "  updated_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        "  check_status    VARCHAR(32) DEFAULT 'UNTESTED',"
        "  last_test_time  TIMESTAMP,"
        "  test_value_sent VARCHAR(64),"
        "  test_value_recv VARCHAR(64),"
        "  test_error      REAL,"
        "  notes           TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(scd_point_id) REFERENCES scd_point(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(rcd_point_id) REFERENCES rcd_point(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(master_point_id) REFERENCES master_point(id) ON DELETE SET NULL,"
        "  FOREIGN KEY(cime_record_id) REFERENCES cime_records(id) ON DELETE SET NULL"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_project ON point_mapping(project_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_scd ON point_mapping(scd_point_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_rcd ON point_mapping(rcd_point_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_master ON point_mapping(master_point_id)");

    // ---- IEC104 通道配置 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS channel_104_config ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id  INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        "  channel_no  INTEGER NOT NULL DEFAULT 1,"
        "  netcard     TEXT    DEFAULT '',"
        "  ip          TEXT    DEFAULT '',"
        "  mask        TEXT    DEFAULT '',"
        "  gateway     TEXT    DEFAULT '',"
        "  remote_ip   TEXT    DEFAULT '',"
        "  remote_port INTEGER DEFAULT 2404,"
        "  timeout     INTEGER DEFAULT 3000,"
        "  asdu        INTEGER DEFAULT 1,"
        "  cot         INTEGER DEFAULT 5000,"
        "  update_time DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(project_id, channel_no)"
        ")"
    );
    // channel_61850_config 表
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS channel_61850_config (
            id             INTEGER PRIMARY KEY AUTOINCREMENT,
            project_id     INTEGER NOT NULL,
            channel_no     INTEGER NOT NULL DEFAULT 1,
            local_ip       TEXT DEFAULT '',
            local_mask     TEXT DEFAULT '',
            local_gateway  TEXT DEFAULT '',
            remote_ip      TEXT DEFAULT '',
            remote_port    INTEGER DEFAULT 102,
            timeout_ms     INTEGER DEFAULT 5000,
            update_time    DATETIME DEFAULT CURRENT_TIMESTAMP,
            UNIQUE(project_id, channel_no)
        )
    )");

    // ---- 后台通道配置 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS channel_backend_config ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id  INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        "  channel_no  INTEGER NOT NULL DEFAULT 1,"
        "  netcard     TEXT    DEFAULT '',"
        "  ip          TEXT    DEFAULT '',"
        "  mask        TEXT    DEFAULT '',"
        "  gateway     TEXT    DEFAULT '',"
        "  remote_ip   TEXT    DEFAULT '',"
        "  remote_port INTEGER DEFAULT 102,"
        "  timeout     INTEGER DEFAULT 10,"
        "  update_time DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(project_id, channel_no)"
        ")"
    );
    // channel_61850_config 表
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS channel_61850_config (
            id             INTEGER PRIMARY KEY AUTOINCREMENT,
            project_id     INTEGER NOT NULL,
            channel_no     INTEGER NOT NULL DEFAULT 1,
            local_ip       TEXT DEFAULT '',
            local_mask     TEXT DEFAULT '',
            local_gateway  TEXT DEFAULT '',
            remote_ip      TEXT DEFAULT '',
            remote_port    INTEGER DEFAULT 102,
            timeout_ms     INTEGER DEFAULT 5000,
            update_time    DATETIME DEFAULT CURRENT_TIMESTAMP,
            UNIQUE(project_id, channel_no)
        )
    )");

    // ---- IEC61850 协议配置 ----
    // 旧版 protocol_61850_config 表缺 A/B 网本机配置列，不做数据迁移：
    // 检测到旧结构（缺 netcard_b 列）时 DROP 重建，历史配置数据全部丢弃。
    {
        QSqlQuery chk(m_projectDb);
        if (!chk.exec("SELECT netcard_b FROM protocol_61850_config LIMIT 1")) {
            query.exec("PRAGMA foreign_keys = OFF");
            query.exec("DROP TABLE IF EXISTS protocol_61850_config");
            query.exec("PRAGMA foreign_keys = ON");
        }
    }
    query.exec(
        "CREATE TABLE IF NOT EXISTS protocol_61850_config ("
        "  id             INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id     INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        "  version        TEXT    DEFAULT 'Edition 2',"
        "  mms_port       INTEGER DEFAULT 102,"
        "  timesync       TEXT    DEFAULT '本地时钟',"
        "  goose_enabled  INTEGER DEFAULT 1,"
        "  sv_enabled     INTEGER DEFAULT 1,"
        "  scd_file       TEXT    DEFAULT '',"
        "  subnet         TEXT    DEFAULT '',"
        "  netcard        TEXT    DEFAULT '',"
        "  net_type       TEXT    DEFAULT 'A',"
        "  local_ip       TEXT    DEFAULT '',"
        "  local_mask     TEXT    DEFAULT '',"
        "  local_gateway  TEXT    DEFAULT '',"
        "  netcard_b      TEXT    DEFAULT '',"
        "  local_ip_b     TEXT    DEFAULT '',"
        "  local_mask_b   TEXT    DEFAULT '',"
        "  local_gateway_b TEXT   DEFAULT '',"
        "  selected_ieds  TEXT    DEFAULT '',"
        "  update_time    DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(project_id)"
        ")"
    );
}

// ====================================================================
// channel_104_config 表操作
// ====================================================================

bool DBManager::saveChannel104Config(int projectId, int channelNo, const Channel104Config &cfg)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO channel_104_config"
        "  (project_id, channel_no, netcard, ip, mask, gateway,"
        "   remote_ip, remote_port, timeout, asdu, update_time)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(project_id, channel_no) DO UPDATE SET"
        "  netcard=excluded.netcard, ip=excluded.ip, mask=excluded.mask,"
        "  gateway=excluded.gateway, remote_ip=excluded.remote_ip,"
        "  remote_port=excluded.remote_port, timeout=excluded.timeout,"
        "  asdu=excluded.asdu, update_time=CURRENT_TIMESTAMP"
    );
    query.addBindValue(projectId);
    query.addBindValue(channelNo);
    query.addBindValue(cfg.netcard);
    query.addBindValue(cfg.ip);
    query.addBindValue(cfg.mask);
    query.addBindValue(cfg.gateway);
    query.addBindValue(cfg.remoteIp);
    query.addBindValue(cfg.remotePort);
    query.addBindValue(cfg.timeout);
    query.addBindValue(cfg.asdu);

    if (!query.exec()) {
        qWarning() << "Save channel_104_config failed:" << query.lastError().text();
        return false;
    }
    return true;
}

Channel104Config DBManager::loadChannel104Config(int projectId, int channelNo)
{
    Channel104Config cfg;
    cfg.channelNo = channelNo;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT netcard, ip, mask, gateway, remote_ip, remote_port,"
        "  timeout, asdu"
        " FROM channel_104_config WHERE project_id = ? AND channel_no = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(channelNo);

    if (query.exec() && query.next()) {
        cfg.netcard    = query.value(0).toString();
        cfg.ip         = query.value(1).toString();
        cfg.mask       = query.value(2).toString();
        cfg.gateway    = query.value(3).toString();
        cfg.remoteIp   = query.value(4).toString();
        cfg.remotePort = query.value(5).toInt();
        cfg.timeout    = query.value(6).toInt();
        cfg.asdu       = query.value(7).toInt();
    }
    return cfg;
}

// ====================================================================
// channel_backend_config 表操作
// ====================================================================

bool DBManager::saveChannelBackendConfig(int projectId, int channelNo, const ChannelBackendConfig &cfg)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO channel_backend_config"
        "  (project_id, channel_no, netcard, ip, mask, gateway,"
        "   remote_ip, remote_port, timeout, update_time)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(project_id, channel_no) DO UPDATE SET"
        "  netcard=excluded.netcard, ip=excluded.ip, mask=excluded.mask,"
        "  gateway=excluded.gateway, remote_ip=excluded.remote_ip,"
        "  remote_port=excluded.remote_port, timeout=excluded.timeout,"
        "  update_time=CURRENT_TIMESTAMP"
    );
    query.addBindValue(projectId);
    query.addBindValue(channelNo);
    query.addBindValue(cfg.netcard);
    query.addBindValue(cfg.ip);
    query.addBindValue(cfg.mask);
    query.addBindValue(cfg.gateway);
    query.addBindValue(cfg.remoteIp);
    query.addBindValue(cfg.remotePort);
    query.addBindValue(cfg.timeout);

    if (!query.exec()) {
        qWarning() << "Save channel_backend_config failed:" << query.lastError().text();
        return false;
    }
    return true;
}

ChannelBackendConfig DBManager::loadChannelBackendConfig(int projectId, int channelNo)
{
    ChannelBackendConfig cfg;
    cfg.channelNo = channelNo;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT netcard, ip, mask, gateway, remote_ip, remote_port, timeout"
        " FROM channel_backend_config WHERE project_id = ? AND channel_no = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(channelNo);

    if (query.exec() && query.next()) {
        cfg.netcard    = query.value(0).toString();
        cfg.ip         = query.value(1).toString();
        cfg.mask       = query.value(2).toString();
        cfg.gateway    = query.value(3).toString();
        cfg.remoteIp   = query.value(4).toString();
        cfg.remotePort = query.value(5).toInt();
        cfg.timeout    = query.value(6).toInt();
    }
    return cfg;
}

// ====================================================================
// channel_61850_config 表操作
// ====================================================================

bool DBManager::saveChannel61850Config(int projectId, int channelNo, const Channel61850Config &cfg)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO channel_61850_config"
        "  (project_id, channel_no, local_ip, local_mask, local_gateway,"
        "   remote_ip, remote_port, timeout_ms, update_time)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(project_id, channel_no) DO UPDATE SET"
        "  local_ip=excluded.local_ip, local_mask=excluded.local_mask,"
        "  local_gateway=excluded.local_gateway, remote_ip=excluded.remote_ip,"
        "  remote_port=excluded.remote_port, timeout_ms=excluded.timeout_ms,"
        "  update_time=CURRENT_TIMESTAMP"
    );
    query.addBindValue(projectId);
    query.addBindValue(channelNo);
    query.addBindValue(cfg.localIp);
    query.addBindValue(cfg.localMask);
    query.addBindValue(cfg.localGateway);
    query.addBindValue(cfg.remoteIp);
    query.addBindValue(cfg.remotePort);
    query.addBindValue(cfg.timeoutMs);

    if (!query.exec()) {
        qWarning() << "Save channel_61850_config failed:" << query.lastError().text();
        return false;
    }
    return true;
}

Channel61850Config DBManager::loadChannel61850Config(int projectId, int channelNo)
{
    Channel61850Config cfg;
    cfg.channelNo = channelNo;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT local_ip, local_mask, local_gateway, remote_ip, remote_port, timeout_ms"
        " FROM channel_61850_config WHERE project_id = ? AND channel_no = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(channelNo);

    if (query.exec() && query.next()) {
        cfg.localIp      = query.value(0).toString();
        cfg.localMask    = query.value(1).toString();
        cfg.localGateway = query.value(2).toString();
        cfg.remoteIp     = query.value(3).toString();
        cfg.remotePort   = query.value(4).toInt();
        cfg.timeoutMs    = query.value(5).toInt();
    }
    return cfg;
}

// ====================================================================
// protocol_61850_config 表操作
// ====================================================================

bool DBManager::saveProtocol61850Config(int projectId, const Protocol61850Config &cfg)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO protocol_61850_config"
        "  (project_id, version, mms_port, goose_enabled, sv_enabled,"
        "   scd_file, netcard, net_type, selected_ieds,"
        "   local_ip, local_mask, local_gateway,"
        "   netcard_b, local_ip_b, local_mask_b, local_gateway_b, update_time)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(project_id) DO UPDATE SET"
        "  version=excluded.version, mms_port=excluded.mms_port,"
        "  goose_enabled=excluded.goose_enabled, sv_enabled=excluded.sv_enabled,"
        "  scd_file=excluded.scd_file, netcard=excluded.netcard,"
        "  net_type=excluded.net_type, selected_ieds=excluded.selected_ieds,"
        "  local_ip=excluded.local_ip, local_mask=excluded.local_mask,"
        "  local_gateway=excluded.local_gateway, netcard_b=excluded.netcard_b,"
        "  local_ip_b=excluded.local_ip_b, local_mask_b=excluded.local_mask_b,"
        "  local_gateway_b=excluded.local_gateway_b, update_time=CURRENT_TIMESTAMP"
    );
    query.addBindValue(projectId);
    query.addBindValue(cfg.version);
    query.addBindValue(cfg.mmsPort);
    query.addBindValue(cfg.gooseEnabled ? 1 : 0);
    query.addBindValue(cfg.svEnabled ? 1 : 0);
    query.addBindValue(cfg.scdFile);
    query.addBindValue(cfg.netcard);
    query.addBindValue(cfg.netType.isEmpty() ? "A" : cfg.netType);
    query.addBindValue(cfg.selectedIeds.join(","));
    query.addBindValue(cfg.localIp);
    query.addBindValue(cfg.localMask);
    query.addBindValue(cfg.localGateway);
    query.addBindValue(cfg.netcardB);
    query.addBindValue(cfg.localIpB);
    query.addBindValue(cfg.localMaskB);
    query.addBindValue(cfg.localGatewayB);

    if (!query.exec()) {
        qWarning() << "Save protocol_61850_config failed:" << query.lastError().text();
        return false;
    }
    return true;
}

Protocol61850Config DBManager::loadProtocol61850Config(int projectId)
{
    Protocol61850Config cfg;
    cfg.projectId = projectId;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT version, mms_port, goose_enabled, sv_enabled,"
        "  scd_file, netcard, net_type, selected_ieds,"
        "  local_ip, local_mask, local_gateway,"
        "  netcard_b, local_ip_b, local_mask_b, local_gateway_b"
        " FROM protocol_61850_config WHERE project_id = ?"
    );
    query.addBindValue(projectId);

    if (query.exec() && query.next()) {
        cfg.version       = query.value(0).toString();
        cfg.mmsPort       = query.value(1).toInt();
        cfg.gooseEnabled  = query.value(2).toInt() != 0;
        cfg.svEnabled     = query.value(3).toInt() != 0;
        cfg.scdFile       = query.value(4).toString();
        cfg.netcard       = query.value(5).toString();
        cfg.netType       = query.value(6).toString();
        QString iedsStr   = query.value(7).toString();
        if (!iedsStr.isEmpty())
            cfg.selectedIeds = iedsStr.split(",", Qt::SkipEmptyParts);
        cfg.localIp       = query.value(8).toString();
        cfg.localMask     = query.value(9).toString();
        cfg.localGateway  = query.value(10).toString();
        cfg.netcardB      = query.value(11).toString();
        cfg.localIpB      = query.value(12).toString();
        cfg.localMaskB    = query.value(13).toString();
        cfg.localGatewayB = query.value(14).toString();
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
// Project
// ====================================================================

int DBManager::ensureProject(const QString &name, const QString &desc)
{
    QSqlQuery query(m_projectDb);
    query.exec("SELECT id FROM project LIMIT 1");
    if (query.next()) {
        m_currentProjectId = query.value(0).toInt();
    } else {
        query.prepare("INSERT INTO project (name, description) VALUES (?, ?)");
        query.addBindValue(name);
        query.addBindValue(desc);
        if (!query.exec()) {
            qWarning() << "Create project failed:" << query.lastError().text();
            return -1;
        }
        m_currentProjectId = query.lastInsertId().toInt();
    }

    // 始终执行迁移：将旧数据（project_id=0/NULL）更新为正确的 project_id
    auto fixProjectId = [&](const QString &table) {
        QSqlQuery upd(m_projectDb);
        upd.prepare(QString("UPDATE %1 SET project_id = ? WHERE project_id IS NULL OR project_id = 0").arg(table));
        upd.addBindValue(m_currentProjectId);
        int affected = 0;
        if (upd.exec()) affected = upd.numRowsAffected();
        if (affected > 0)
            qDebug() << "Migrated" << affected << "rows in" << table;
    };
    fixProjectId("point_mapping");
    fixProjectId("scd_point");
    fixProjectId("rcd_point");
    fixProjectId("master_point");

    return m_currentProjectId;
}

// ====================================================================
// ied 表操作
// ====================================================================

int DBManager::saveIED(const QString &name, const QString &manufacturer,
                        const QString &description, const QString &accessPoint,
                        const QString &ip, const QString &subnet, const QString &gateway,
                        const QString &ipB, const QString &subnetB, const QString &gatewayB)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO ied (name, description, manufacturer, access_point,"
        "  ip, subnet, gateway, ip_b, subnet_b, gateway_b)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(manufacturer);
    query.addBindValue(accessPoint);
    query.addBindValue(ip);
    query.addBindValue(subnet);
    query.addBindValue(gateway);
    query.addBindValue(ipB);
    query.addBindValue(subnetB);
    query.addBindValue(gatewayB);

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

// 互换全部 IED 的 A/B 网信息（ip <-> ip_b，subnet <-> subnet_b，gateway <-> gateway_b）。
// SQLite 的 UPDATE 各列右侧均取原行值，可安全完成整体互换。
bool DBManager::swapIedAbIp()
{
    QSqlQuery query(m_projectDb);
    if (!query.exec(
            "UPDATE ied SET"
            "  ip = ip_b, subnet = subnet_b, gateway = gateway_b,"
            "  ip_b = ip, subnet_b = subnet, gateway_b = gateway")) {
        qWarning() << "Swap IED A/B IP failed:" << query.lastError().text();
        return false;
    }
    return true;
}

// ====================================================================
// 查询方法（保留：兼容 IED 树展示）
// ====================================================================

QVector<QVariantMap> DBManager::loadIeds()
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_projectDb);
    query.exec("SELECT id, name, description, manufacturer, access_point,"
               "  ip, subnet, gateway, ip_b, subnet_b, gateway_b"
               " FROM ied ORDER BY name");

    while (query.next()) {
        QVariantMap ied;
        ied["id"]           = query.value(0);
        ied["name"]         = query.value(1);
        ied["description"]  = query.value(2);
        ied["manufacturer"] = query.value(3);
        ied["access_point"] = query.value(4);
        ied["ip"]           = query.value(5);
        ied["subnet"]       = query.value(6);
        ied["gateway"]      = query.value(7);
        ied["ip_b"]         = query.value(8);
        ied["subnet_b"]     = query.value(9);
        ied["gateway_b"]    = query.value(10);
        result.append(ied);
    }
    return result;
}

QVector<QVariantMap> DBManager::loadPointsByIed(int iedId)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT id, ied_id, project_id, name, description, point_type, fc,"
        "  ld_inst, ln_class, ln_inst, do_name, da_name, reference, ied_name"
        " FROM scd_point WHERE ied_id = ? ORDER BY id"
    );
    query.addBindValue(iedId);
    if (query.exec())
        while (query.next()) {
            QVariantMap pt;
            pt["id"]          = query.value(0);
            pt["ied_id"]      = query.value(1);
            pt["project_id"]  = query.value(2);
            pt["name"]        = query.value(3);
            pt["description"] = query.value(4);
            pt["point_type"]  = query.value(5);
            pt["fc"]          = query.value(6);
            pt["ld_inst"]     = query.value(7);
            pt["ln_class"]    = query.value(8);
            pt["ln_inst"]     = query.value(9);
            pt["do_name"]     = query.value(10);
            pt["da_name"]     = query.value(11);
            pt["reference"]   = query.value(12);
            pt["ied_name"]    = query.value(13);
            result.append(pt);
        }
    return result;
}

QVector<QVariantMap> DBManager::loadAllPoints()
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_projectDb);
    query.exec(
        "SELECT id, ied_id, project_id, name, description, point_type, fc,"
        "  ld_inst, ln_class, ln_inst, do_name, da_name, reference, ied_name"
        " FROM scd_point ORDER BY ied_id, id");
    while (query.next()) {
        QVariantMap pt;
        pt["id"]          = query.value(0);
        pt["ied_id"]      = query.value(1);
        pt["project_id"]  = query.value(2);
        pt["name"]        = query.value(3);
        pt["description"] = query.value(4);
        pt["point_type"]  = query.value(5);
        pt["fc"]          = query.value(6);
        pt["ld_inst"]     = query.value(7);
        pt["ln_class"]    = query.value(8);
        pt["ln_inst"]     = query.value(9);
        pt["do_name"]     = query.value(10);
        pt["da_name"]     = query.value(11);
        pt["reference"]   = query.value(12);
        pt["ied_name"]    = query.value(13);
        result.append(pt);
    }
    return result;
}

// ====================================================================
// SCD Point CRUD
// ====================================================================

int DBManager::saveScdPoint(int projectId, int iedId,
                             const QString &name, const QString &description,
                             int pointType, const QString &fc,
                             const QString &ldInst, const QString &lnClass,
                             const QString &lnInst, const QString &doName,
                             const QString &daName, const QString &reference,
                             const QString &iedName)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT OR IGNORE INTO scd_point "
        "  (project_id, ied_id, name, description, point_type, fc,"
        "   ld_inst, ln_class, ln_inst, do_name, da_name, reference, ied_name)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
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
    query.addBindValue(iedName);

    if (!query.exec()) {
        QString err = query.lastError().text();
        qWarning() << "Save scd_point failed:" << err
                   << "projectId=" << projectId << "ref=" << reference;
        return -1;
    }

    int id = query.lastInsertId().toInt();
    if (id == 0) {
        // INSERT OR IGNORE 可能未插入（重复 reference），查一下已有 ID
        query.prepare("SELECT id FROM scd_point WHERE project_id = ? AND reference = ?");
        query.addBindValue(projectId);
        query.addBindValue(reference);
        if (query.exec() && query.next())
            id = query.value(0).toInt();
    }
    return id;
}

QVector<ScdPointRecord> DBManager::loadScdPoints(int projectId)
{
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.project_id = ? ORDER BY s.id"
    );
    query.addBindValue(projectId);
    if (query.exec())
        while (query.next()) {
            ScdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.iedId       = query.value(2).toInt();
            r.name        = query.value(3).toString();
            r.description = query.value(4).toString();
            r.pointType   = query.value(5).toInt();
            r.fc          = query.value(6).toString();
            r.ldInst      = query.value(7).toString();
            r.lnClass     = query.value(8).toString();
            r.lnInst      = query.value(9).toString();
            r.doName      = query.value(10).toString();
            r.daName      = query.value(11).toString();
            r.reference   = query.value(12).toString();
            r.iedName     = query.value(13).toString();
            r.remark      = query.value(14).toString();
            result.append(r);
        }
    return result;
}

QVector<ScdPointRecord> DBManager::loadAllScdPoints()
{
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.exec(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s ORDER BY s.id"
    );

    while (query.next()) {
        ScdPointRecord r;
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.iedId       = query.value(2).toInt();
        r.name        = query.value(3).toString();
        r.description = query.value(4).toString();
        r.pointType   = query.value(5).toInt();
        r.fc          = query.value(6).toString();
        r.ldInst      = query.value(7).toString();
        r.lnClass     = query.value(8).toString();
        r.lnInst      = query.value(9).toString();
        r.doName      = query.value(10).toString();
        r.daName      = query.value(11).toString();
        r.reference   = query.value(12).toString();
        r.iedName     = query.value(13).toString();
        r.remark      = query.value(14).toString();
        result.append(r);
    }
    return result;
}

QVector<ScdPointRecord> DBManager::loadScdPointsByIed(int projectId, int iedId)
{
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.project_id = ? AND s.ied_id = ? ORDER BY s.id"
    );
    query.addBindValue(projectId);
    query.addBindValue(iedId);
    if (query.exec())
        while (query.next()) {
            ScdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.iedId       = query.value(2).toInt();
            r.name        = query.value(3).toString();
            r.description = query.value(4).toString();
            r.pointType   = query.value(5).toInt();
            r.fc          = query.value(6).toString();
            r.ldInst      = query.value(7).toString();
            r.lnClass     = query.value(8).toString();
            r.lnInst      = query.value(9).toString();
            r.doName      = query.value(10).toString();
            r.daName      = query.value(11).toString();
            r.reference   = query.value(12).toString();
            r.iedName     = query.value(13).toString();
            r.remark      = query.value(14).toString();
            result.append(r);
        }
    return result;
}

ScdPointRecord DBManager::loadScdPointByRef(int projectId, const QString &reference)
{
    ScdPointRecord r;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.project_id = ? AND s.reference = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(reference);

    if (query.exec() && query.next()) {
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.iedId       = query.value(2).toInt();
        r.name        = query.value(3).toString();
        r.description = query.value(4).toString();
        r.pointType   = query.value(5).toInt();
        r.fc          = query.value(6).toString();
        r.ldInst      = query.value(7).toString();
        r.lnClass     = query.value(8).toString();
        r.lnInst      = query.value(9).toString();
        r.doName      = query.value(10).toString();
        r.daName      = query.value(11).toString();
        r.reference   = query.value(12).toString();
        r.iedName     = query.value(13).toString();
        r.remark      = query.value(14).toString();
    }
    return r;
}

QVector<ScdPointRecord> DBManager::loadScdPointsByRefPrefix(int /*projectId*/, const QString &refPrefix)
{
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.reference LIKE ?"
        " ORDER BY s.id"
    );
    query.addBindValue(refPrefix + "%");
    if (query.exec())
        while (query.next()) {
            ScdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.iedId       = query.value(2).toInt();
            r.name        = query.value(3).toString();
            r.description = query.value(4).toString();
            r.pointType   = query.value(5).toInt();
            r.fc          = query.value(6).toString();
            r.ldInst      = query.value(7).toString();
            r.lnClass     = query.value(8).toString();
            r.lnInst      = query.value(9).toString();
            r.doName      = query.value(10).toString();
            r.daName      = query.value(11).toString();
            r.reference   = query.value(12).toString();
            r.iedName     = query.value(13).toString();
            r.remark      = query.value(14).toString();
            result.append(r);
        }
    return result;
}

void DBManager::deleteScdPoints(int projectId)
{
    QSqlQuery query(m_projectDb);
    query.prepare("DELETE FROM scd_point WHERE project_id = ?");
    query.addBindValue(projectId);
    query.exec();
}

// ====================================================================
// RCD Point CRUD
// ====================================================================

int DBManager::saveRcdPoint(int projectId,
                             int pointNo, int pointType,
                             const QString &name, const QString &description,
                             const QString &alias, const QString &reference,
                             int negative, bool timeTag,
                             const QString &privateInfo)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO rcd_point "
        "  (project_id, point_no, point_type, name, description, alias,"
        "   reference, negative, time_tag, private_info)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(pointNo);
    query.addBindValue(pointType);
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(alias);
    query.addBindValue(reference);
    query.addBindValue(negative);
    query.addBindValue(timeTag ? 1 : 0);
    query.addBindValue(privateInfo);

    if (!query.exec()) {
        QString err = query.lastError().text();
        qWarning() << "Save rcd_point failed:" << err
                   << "projectId=" << projectId << "pointNo=" << pointNo;
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<RcdPointRecord> DBManager::loadRcdPoints(int projectId)
{
    QVector<RcdPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT id, project_id, point_no, point_type, name, description,"
        "  alias, reference, negative, time_tag, private_info, remark"
        " FROM rcd_point WHERE project_id = ? ORDER BY point_no"
    );
    query.addBindValue(projectId);
    if (query.exec())
        while (query.next()) {
            RcdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.pointNo     = query.value(2).toInt();
            r.pointType   = query.value(3).toInt();
            r.name        = query.value(4).toString();
            r.description = query.value(5).toString();
            r.alias       = query.value(6).toString();
            r.reference   = query.value(7).toString();
            r.negative    = query.value(8).toInt();
            r.timeTag     = query.value(9).toInt() != 0;
            r.privateInfo = query.value(10).toString();
            r.remark      = query.value(11).toString();
            result.append(r);
        }
    return result;
}

QVector<RcdPointRecord> DBManager::loadAllRcdPoints()
{
    QVector<RcdPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.exec(
        "SELECT id, project_id, point_no, point_type, name, description,"
        "  alias, reference, negative, time_tag, private_info, remark"
        " FROM rcd_point ORDER BY point_no"
    );

    while (query.next()) {
        RcdPointRecord r;
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.pointNo     = query.value(2).toInt();
        r.pointType   = query.value(3).toInt();
        r.name        = query.value(4).toString();
        r.description = query.value(5).toString();
        r.alias       = query.value(6).toString();
        r.reference   = query.value(7).toString();
        r.negative    = query.value(8).toInt();
        r.timeTag     = query.value(9).toInt() != 0;
        r.privateInfo = query.value(10).toString();
        r.remark      = query.value(11).toString();
        result.append(r);
    }
    return result;
}

RcdPointRecord DBManager::loadRcdPointByPointNo(int projectId, int pointNo)
{
    RcdPointRecord r;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT id, project_id, point_no, point_type, name, description,"
        "  alias, reference, negative, time_tag, private_info, remark"
        " FROM rcd_point WHERE project_id = ? AND point_no = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(pointNo);

    if (query.exec() && query.next()) {
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.pointNo     = query.value(2).toInt();
        r.pointType   = query.value(3).toInt();
        r.name        = query.value(4).toString();
        r.description = query.value(5).toString();
        r.alias       = query.value(6).toString();
        r.reference   = query.value(7).toString();
        r.negative    = query.value(8).toInt();
        r.timeTag     = query.value(9).toInt() != 0;
        r.privateInfo = query.value(10).toString();
        r.remark      = query.value(11).toString();
    }
    return r;
}

void DBManager::deleteRcdPoints(int /*projectId*/)
{
    QSqlQuery q(m_projectDb);
    q.exec("DELETE FROM rcd_point");
    q.exec("DELETE FROM sqlite_sequence WHERE name='rcd_point'");
}

// ====================================================================
// Master Point CRUD
// ====================================================================

int DBManager::saveMasterPoint(int projectId,
                                int masterPointNo, const QString &name,
                                const QString &description, int pointType,
                                int ioa, int asdu)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO master_point "
        "  (project_id, master_point_no, name, description, point_type, ioa, asdu)"
        " VALUES (?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(masterPointNo);
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(pointType);
    query.addBindValue(ioa);
    query.addBindValue(asdu);

    if (!query.exec()) {
        qWarning() << "Save master_point failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<MasterPointRecord> DBManager::loadMasterPoints(int /*projectId*/)
{
    QVector<MasterPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.exec(
        "SELECT id, project_id, master_point_no, name, description,"
        "  point_type, ioa, asdu, remark"
        " FROM master_point ORDER BY master_point_no"
    );

    while (query.next()) {
        MasterPointRecord r;
        r.id            = query.value(0).toInt();
        r.projectId     = query.value(1).toInt();
        r.masterPointNo = query.value(2).toInt();
        r.name          = query.value(3).toString();
        r.description   = query.value(4).toString();
        r.pointType     = query.value(5).toInt();
        r.ioa           = query.value(6).toInt();
        r.asdu          = query.value(7).toInt();
        r.remark        = query.value(8).toString();
        result.append(r);
    }
    return result;
}

QVector<MasterPointRecord> DBManager::loadAllMasterPoints()
{
    QVector<MasterPointRecord> result;
    QSqlQuery query(m_projectDb);
    query.exec(
        "SELECT id, project_id, master_point_no, name, description,"
        "  point_type, ioa, asdu, remark"
        " FROM master_point ORDER BY master_point_no"
    );

    while (query.next()) {
        MasterPointRecord r;
        r.id            = query.value(0).toInt();
        r.projectId     = query.value(1).toInt();
        r.masterPointNo = query.value(2).toInt();
        r.name          = query.value(3).toString();
        r.description   = query.value(4).toString();
        r.pointType     = query.value(5).toInt();
        r.ioa           = query.value(6).toInt();
        r.asdu          = query.value(7).toInt();
        r.remark        = query.value(8).toString();
        result.append(r);
    }
    return result;
}

MasterPointRecord DBManager::loadMasterPointByIoa(int projectId, int ioa)
{
    MasterPointRecord r;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT id, project_id, master_point_no, name, description,"
        "  point_type, ioa, asdu, remark"
        " FROM master_point WHERE project_id = ? AND ioa = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(ioa);

    if (query.exec() && query.next()) {
        r.id            = query.value(0).toInt();
        r.projectId     = query.value(1).toInt();
        r.masterPointNo = query.value(2).toInt();
        r.name          = query.value(3).toString();
        r.description   = query.value(4).toString();
        r.pointType     = query.value(5).toInt();
        r.ioa           = query.value(6).toInt();
        r.asdu          = query.value(7).toInt();
        r.remark        = query.value(8).toString();
    }
    return r;
}

void DBManager::deleteMasterPoints(int /*projectId*/)
{
    QSqlQuery q(m_projectDb);
    q.exec("DELETE FROM master_point");
    q.exec("DELETE FROM sqlite_sequence WHERE name='master_point'");
}

// ====================================================================
// CIME Records CRUD
// ====================================================================

int DBManager::saveCimeRecord(const QString &cimeType, const QString &mrid,
                               const QString &name, const QString &pathName,
                               const QString &substationId, const QString &voltageLevelId,
                               const QString &bayId, const QString &fileMd5)
{
    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT OR REPLACE INTO cime_records "
        "  (cime_type, mrid, name, path_name, substation_id, voltage_level_id,"
        "   bay_id, file_md5, updated_at)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
    );
    query.addBindValue(cimeType);
    query.addBindValue(mrid);
    query.addBindValue(name);
    query.addBindValue(pathName);
    query.addBindValue(substationId);
    query.addBindValue(voltageLevelId);
    query.addBindValue(bayId);
    query.addBindValue(fileMd5);

    if (!query.exec()) {
        qWarning() << "Save cime_record failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<CimeRecord> DBManager::loadCimeRecords(const QString &fileMd5)
{
    QVector<CimeRecord> result;
    QSqlQuery query(m_projectDb);
    QString sql = "SELECT id, cime_type, mrid, name, path_name, substation_id,"
                  "  voltage_level_id, bay_id, p_measure, q_measure, i_measure,"
                  "  file_md5, updated_at FROM cime_records";
    if (!fileMd5.isEmpty())
        sql += " WHERE file_md5 = ?";
    sql += " ORDER BY name";

    query.prepare(sql);
    if (!fileMd5.isEmpty())
        query.addBindValue(fileMd5);
    if (query.exec())
        while (query.next()) {
            CimeRecord r;
            r.id              = query.value(0).toInt();
            r.cimeType        = query.value(1).toString();
            r.mrid            = query.value(2).toString();
            r.name            = query.value(3).toString();
            r.pathName        = query.value(4).toString();
            r.substationId    = query.value(5).toString();
            r.voltageLevelId  = query.value(6).toString();
            r.bayId           = query.value(7).toString();
            r.pMeasure        = query.value(8).toDouble();
            r.qMeasure        = query.value(9).toDouble();
            r.iMeasure        = query.value(10).toDouble();
            r.fileMd5         = query.value(11).toString();
            r.updatedAt       = query.value(12).toString();
            result.append(r);
        }
    return result;
}

// ====================================================================
// Point Mapping CRUD
// ====================================================================

int DBManager::savePointMapping(int projectId,
                                 int scdPointId, int rcdPointId,
                                 int masterPointId, int cimeRecordId,
                                 double similarity, const QString &mappingStatus)
{
    // 检查是否已存在（相同三元组，NULL 字段用 IS NULL 匹配）
    QSqlQuery check(m_projectDb);
    QString checkSql = "SELECT id FROM point_mapping WHERE project_id = ?"
                       "  AND scd_point_id IS ? AND rcd_point_id IS ? AND master_point_id IS ?";
    check.prepare(checkSql);
    check.addBindValue(projectId);
    check.addBindValue(scdPointId > 0 ? scdPointId : QVariant());
    check.addBindValue(rcdPointId > 0 ? rcdPointId : QVariant());
    check.addBindValue(masterPointId > 0 ? masterPointId : QVariant());
    if (check.exec() && check.next())
        return check.value(0).toInt();  // 已存在

    QSqlQuery query(m_projectDb);
    query.prepare(
        "INSERT INTO point_mapping "
        "  (project_id, scd_point_id, rcd_point_id, master_point_id,"
        "   cime_record_id, similarity, mapping_status)"
        " VALUES (?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(scdPointId > 0 ? scdPointId : QVariant());
    query.addBindValue(rcdPointId > 0 ? rcdPointId : QVariant());
    query.addBindValue(masterPointId > 0 ? masterPointId : QVariant());
    query.addBindValue(cimeRecordId > 0 ? cimeRecordId : QVariant());
    query.addBindValue(similarity);
    query.addBindValue(mappingStatus);

    if (!query.exec()) {
        qWarning() << "Save point_mapping failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<PointMappingRecord> DBManager::loadPointMappings(int projectId)
{
    QVector<PointMappingRecord> result;
    QSqlQuery query(m_projectDb);
    query.prepare(
        "SELECT m.id, m.project_id,"
        "  m.scd_point_id, m.rcd_point_id, m.master_point_id, m.cime_record_id,"
        "  m.similarity, m.mapping_status, m.operator_name, m.updated_at,"
        "  m.check_status, m.last_test_time, m.test_value_sent, m.test_value_recv,"
        "  m.test_error, m.notes,"
        "  s.reference AS scd_ref, s.name AS scd_name, s.point_type AS scd_type,"
        "  r.description AS rcd_name, r.point_no AS rcd_no,"
        "  mp.name AS master_name, mp.master_point_no AS master_no,"
        "  s.ied_name"
        " FROM point_mapping m"
        " LEFT JOIN scd_point s ON m.scd_point_id = s.id"
        " LEFT JOIN rcd_point r ON m.rcd_point_id = r.id"
        " LEFT JOIN master_point mp ON m.master_point_id = mp.id"
        " WHERE m.project_id = ?"
        " ORDER BY COALESCE(mp.master_point_no, r.point_no, s.id)"
    );
    query.addBindValue(projectId);
    if (query.exec())
        while (query.next()) {
            PointMappingRecord r;
            r.id             = query.value(0).toInt();
            r.projectId      = query.value(1).toInt();
            r.scdPointId     = query.value(2).toInt();
            r.rcdPointId     = query.value(3).toInt();
            r.masterPointId  = query.value(4).toInt();
            r.cimeRecordId   = query.value(5).toInt();
            r.similarity     = query.value(6).toDouble();
            r.mappingStatus  = query.value(7).toString();
            r.operatorName   = query.value(8).toString();
            r.updatedAt      = query.value(9).toString();
            r.checkStatus    = query.value(10).toString();
            r.lastTestTime   = query.value(11).toString();
            r.testValueSent  = query.value(12).toString();
            r.testValueRecv  = query.value(13).toString();
            r.testError      = query.value(14).toDouble();
            r.notes          = query.value(15).toString();
            // JOIN 填充的展示信息
            r.scdReference   = query.value(16).toString();
            r.scdPointName   = query.value(17).toString();
            r.scdPointType   = query.value(18).toInt();
            r.rcdPointName   = query.value(19).toString();
            r.rcdPointNo     = query.value(20).toInt();
            r.masterPointName= query.value(21).toString();
            r.masterPointNo  = query.value(22).toInt();
            r.iedName        = query.value(23).toString();
            result.append(r);
        }
    return result;
}

bool DBManager::updateMappingCheckStatus(int mappingId, const QString &status)
{
    QSqlQuery query(m_projectDb);
    query.prepare("UPDATE point_mapping SET check_status = ? WHERE id = ?");
    query.addBindValue(status);
    query.addBindValue(mappingId);
    return query.exec();
}

bool DBManager::updateMappingNotes(int mappingId, const QString &notes)
{
    QSqlQuery query(m_projectDb);
    query.prepare("UPDATE point_mapping SET notes = ? WHERE id = ?");
    query.addBindValue(notes);
    query.addBindValue(mappingId);
    return query.exec();
}

void DBManager::deletePointMappings(int /*projectId*/)
{
    QSqlQuery q(m_projectDb);
    q.exec("DELETE FROM point_mapping");
    q.exec("DELETE FROM sqlite_sequence WHERE name='point_mapping'");
}

void DBManager::clearAllProjectData()
{
    QSqlQuery q(m_projectDb);
    // 按外键约束顺序删除：先删有外键引用的表
    q.exec("DELETE FROM point_mapping");
    q.exec("DELETE FROM scd_point");
    q.exec("DELETE FROM rcd_point");
    q.exec("DELETE FROM master_point");
    q.exec("DELETE FROM cime_records");
    q.exec("DELETE FROM ied");
    // 重置自增计数器
    q.exec("DELETE FROM sqlite_sequence");
}

// ====================================================================
// 引用格式归一化（RCD → SCD）
// ====================================================================

QString DBManager::normalizeRcdRef(const QString &ref) const
{
    if (!ref.contains('$'))
        return ref;
    int dollarCount = ref.count('$');
    if (dollarCount <= 3)
        return ref;
    int pos = -1;
    for (int i = 0; i < 3; ++i)
        pos = ref.indexOf('$', pos + 1);
    QString prefix = ref.left(pos);
    QString suffix = ref.mid(pos + 1);
    suffix.replace('$', '.');
    return prefix + '$' + suffix;
}

QString DBManager::extractLikePrefix(const QString &ref) const
{
    if (!ref.contains('$')) return {};
    QStringList parts = ref.split('$');
    if (parts.size() < 4) return {};
    QString base = parts[0] + '$' + parts[1] + '$' + parts[2];
    if (!parts[3].isEmpty())
        base += '.' + parts[3];
    return base;
}

// ====================================================================
// 自动映射
// ====================================================================

int DBManager::buildRcdToScdMapping(int projectId)
{
    auto scdPoints = loadAllScdPoints();
    auto rcdPoints = loadAllRcdPoints();
    return buildRcdToScdMapping(projectId, scdPoints, rcdPoints);
}

int DBManager::buildRcdToScdMapping(int projectId,
                                     const QVector<ScdPointRecord> &scdPoints,
                                     const QVector<RcdPointRecord> &rcdPoints)
{
    // 建立 SCD reference → id 索引
    QMap<QString, int> scdRefMap;
    for (const auto &sp : scdPoints)
        scdRefMap[sp.reference] = sp.id;

    int count = 0;
    for (const auto &rp : rcdPoints) {
        if (rp.reference.isEmpty()) continue;

        int scdId = 0;

        // 策略 1: 精确匹配
        auto it = scdRefMap.find(rp.reference);
        if (it != scdRefMap.end()) {
            scdId = it.value();
        }

        // 策略 2: 归一化后匹配
        if (scdId == 0) {
            QString norm = normalizeRcdRef(rp.reference);
            if (norm != rp.reference) {
                it = scdRefMap.find(norm);
                if (it != scdRefMap.end())
                    scdId = it.value();
            }
        }

        // 策略 3: LIKE 前缀匹配
        if (scdId == 0) {
            QString prefix = extractLikePrefix(rp.reference);
            if (!prefix.isEmpty()) {
                auto matched = loadScdPointsByRefPrefix(projectId, prefix);
                if (!matched.isEmpty())
                    scdId = matched.first().id;
            }
        }

        if (scdId > 0) {
            int mid = savePointMapping(projectId, scdId, rp.id, 0, 0, 1.0, "AUTO");
            if (mid > 0) count++;
        }
    }
    return count;
}

int DBManager::buildMasterToRcdMapping(int projectId)
{
    auto masterPoints = loadMasterPoints(projectId);
    auto rcdPoints = loadAllRcdPoints();
    return buildMasterToRcdMapping(projectId, masterPoints, rcdPoints);
}

int DBManager::buildMasterToRcdMapping(int projectId,
                                        const QVector<MasterPointRecord> &masterPoints,
                                        const QVector<RcdPointRecord> &rcdPoints)
{
    // 建立 RCD point_no → id 索引
    QMap<int, int> rcdNoMap;
    for (const auto &rp : rcdPoints)
        rcdNoMap[rp.pointNo] = rp.id;

    int count = 0;
    for (const auto &mp : masterPoints) {
        int rcdId = rcdNoMap.value(mp.ioa, 0);
        if (rcdId == 0) continue;

        // 查找该 RCD 点已有的映射（不按 project_id 过滤）
        QSqlQuery query(m_projectDb);
        query.prepare("SELECT id FROM point_mapping WHERE rcd_point_id = ? LIMIT 1");
        query.addBindValue(rcdId);

        if (query.exec() && query.next()) {
            // 已有映射，关联主站点
            int mappingId = query.value(0).toInt();
            QSqlQuery upd(m_projectDb);
            upd.prepare("UPDATE point_mapping SET master_point_id = ? WHERE id = ?");
            upd.addBindValue(mp.id);
            upd.addBindValue(mappingId);
            if (upd.exec()) count++;
        } else {
            int mid = savePointMapping(projectId, 0, rcdId, mp.id, 0, 0.0, "AUTO");
            if (mid > 0) count++;
        }
    }
    return count;
}

