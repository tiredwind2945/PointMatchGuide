#include "channelconfigstore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>

void ChannelConfigStore::createTables()
{
    QSqlQuery query(m_db);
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
        "  sco_format  INTEGER DEFAULT 0,"
        "  update_time DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(project_id, channel_no)"
        ")"
    );

    // 旧库迁移：早期版本无 sco_format 列，ALTER TABLE 补列（历史配置保持默认国标格式）
    {
        QSqlQuery chk(m_db);
        if (!chk.exec("SELECT sco_format FROM channel_104_config LIMIT 1"))
            query.exec("ALTER TABLE channel_104_config ADD COLUMN sco_format INTEGER DEFAULT 0");
    }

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

    // ---- IEC61850 协议配置 ----
    // 旧版 protocol_61850_config 表缺 A/B 网本机配置列，不做数据迁移：
    // 检测到旧结构（缺 netcard_b 列）时 DROP 重建，历史配置数据全部丢弃。
    {
        QSqlQuery chk(m_db);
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

bool ChannelConfigStore::saveChannel104Config(int projectId, int channelNo, const Channel104Config &cfg)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO channel_104_config"
        "  (project_id, channel_no, netcard, ip, mask, gateway,"
        "   remote_ip, remote_port, timeout, asdu, sco_format, update_time)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(project_id, channel_no) DO UPDATE SET"
        "  netcard=excluded.netcard, ip=excluded.ip, mask=excluded.mask,"
        "  gateway=excluded.gateway, remote_ip=excluded.remote_ip,"
        "  remote_port=excluded.remote_port, timeout=excluded.timeout,"
        "  asdu=excluded.asdu, sco_format=excluded.sco_format,"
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
    query.addBindValue(cfg.asdu);
    query.addBindValue(cfg.scoFormat);

    if (!query.exec()) {
        qWarning() << "Save channel_104_config failed:" << query.lastError().text();
        return false;
    }
    return true;
}


Channel104Config ChannelConfigStore::loadChannel104Config(int projectId, int channelNo)
{
    Channel104Config cfg;
    cfg.channelNo = channelNo;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT netcard, ip, mask, gateway, remote_ip, remote_port,"
        "  timeout, asdu, sco_format"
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
        cfg.scoFormat  = query.value(8).toInt();
    }
    return cfg;
}

// ====================================================================
// channel_backend_config 表操作
// ====================================================================


bool ChannelConfigStore::saveChannelBackendConfig(int projectId, int channelNo, const ChannelBackendConfig &cfg)
{
    QSqlQuery query(m_db);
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


ChannelBackendConfig ChannelConfigStore::loadChannelBackendConfig(int projectId, int channelNo)
{
    ChannelBackendConfig cfg;
    cfg.channelNo = channelNo;
    QSqlQuery query(m_db);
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


bool ChannelConfigStore::saveChannel61850Config(int projectId, int channelNo, const Channel61850Config &cfg)
{
    QSqlQuery query(m_db);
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


Channel61850Config ChannelConfigStore::loadChannel61850Config(int projectId, int channelNo)
{
    Channel61850Config cfg;
    cfg.channelNo = channelNo;
    QSqlQuery query(m_db);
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


bool ChannelConfigStore::saveProtocol61850Config(int projectId, const Protocol61850Config &cfg)
{
    QSqlQuery query(m_db);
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


Protocol61850Config ChannelConfigStore::loadProtocol61850Config(int projectId)
{
    Protocol61850Config cfg;
    cfg.projectId = projectId;
    QSqlQuery query(m_db);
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
