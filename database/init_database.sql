-- =====================================================
-- PointMatchGuide Database Schema
-- SQLite v2.0（与 src/ 下各 Store::createTables 完全对齐）
--
-- 应用程序使用两个独立的 SQLite 数据库：
--   1. config.db  — 全局配置（用户、最近工程）
--   2. project.db — 工程数据（IED、点表、映射、通道配置）
--
-- 运行时会自动建表，本文件作为权威结构参考与初始化种子。
-- 本文件只描述当前目标结构，不定义或承担历史数据库迁移。
-- =====================================================

PRAGMA foreign_keys = ON;

-- =====================================================
-- 配置库 (config.db)  —— ConfigStore
-- =====================================================

--------------------------------------------------------
-- 用户表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS users
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    username        TEXT NOT NULL UNIQUE,
    password        TEXT NOT NULL,
    role            TEXT NOT NULL DEFAULT 'operator',
    enable          INTEGER NOT NULL DEFAULT 1,
    last_login_time DATETIME,
    created_at      DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 最近工程
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS recent_projects
(
    id             INTEGER PRIMARY KEY AUTOINCREMENT,
    name           TEXT NOT NULL,
    path           TEXT NOT NULL UNIQUE,
    station_name   TEXT,
    last_open_time DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 初始用户（与 ConfigStore::seedSampleUsers 一致）
--------------------------------------------------------
INSERT OR IGNORE INTO users (username, password, role) VALUES
    ('admin',    'admin123', '管理员'),
    ('operator', 'op123',    '操作员'),
    ('viewer',   'view123',  '只读用户');

-- =====================================================
-- 工程库 (project.db)
-- =====================================================

--------------------------------------------------------
-- 工程（ProjectStore）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project
(
    id          INTEGER PRIMARY KEY CHECK(id = 1), -- 每个 project.db 只允许一个工程
    name        TEXT NOT NULL,
    description TEXT,
    point_match_mode TEXT NOT NULL DEFAULT 'station_remote_check',
    -- station_remote_check/master_station_simulation/master_station_point_match
    created_at  DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 工程文件（导入文件的拷贝记录，1 SCD / 2 RCD / 3 CIME /
-- 4 主站点表 / 5 告警文件 / 6 测试报告）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project_file
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    file_type   INTEGER NOT NULL,

    version     TEXT NOT NULL,       -- 文件版本

    file_name   TEXT NOT NULL,
    file_path   TEXT NOT NULL,
    md5         TEXT,
    file_size   INTEGER,

    is_current  INTEGER NOT NULL DEFAULT 1
                CHECK(is_current IN (0,1)),

    remark      TEXT,

    scd_edition   TEXT,              -- IEC 61850 Edition（Edition 1/2），仅 SCD 适用
    scd_version   TEXT,              -- Header.version，仅 SCD 适用
    scd_revision  TEXT,              -- Header.revision，仅 SCD 适用
    scd_tool_id   TEXT,              -- SCD 生成工具，仅 SCD 适用

    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,

    UNIQUE(file_type, version)
);

--------------------------------------------------------
-- IED 设备（IedStore，含 A/B 双网字段）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS ied
(
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    name         TEXT NOT NULL,
    description  TEXT,
    manufacturer TEXT,
    access_point TEXT,
    ip           TEXT,
    subnet       TEXT,
    gateway      TEXT,
    ip_b         TEXT,
    subnet_b     TEXT,
    gateway_b    TEXT
);

--------------------------------------------------------
-- SCD 点表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS scd_point
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id  INTEGER NOT NULL,
    ied_id      INTEGER,
    name        TEXT,
    description TEXT,
    point_type  INTEGER,
    fc          TEXT,
    ld_inst     TEXT,
    ln_class    TEXT,
    ln_inst     TEXT,
    do_name     TEXT,
    da_name     TEXT,
    reference   TEXT,
    ied_name    TEXT,
    remark      TEXT,
    FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,
    FOREIGN KEY(ied_id) REFERENCES ied(id) ON DELETE CASCADE,
    UNIQUE(project_id, reference)
);

CREATE INDEX IF NOT EXISTS idx_scd_ref ON scd_point(reference);
CREATE INDEX IF NOT EXISTS idx_scd_project ON scd_point(project_id);
CREATE INDEX IF NOT EXISTS idx_scd_ied ON scd_point(ied_id);

--------------------------------------------------------
-- RCD 点表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS rcd_point
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id  INTEGER NOT NULL,
    order_index INTEGER NOT NULL,
    point_no    INTEGER,
    point_type  INTEGER,
    name        TEXT,
    description TEXT,
    alias       TEXT,
    reference   TEXT,
    negative    INTEGER,
    time_tag    INTEGER,
    private_info TEXT,
    merged_errors TEXT NOT NULL DEFAULT '[]', -- 公式静态诊断，JSON字符串数组
    remark      TEXT,
    FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_rcd_project ON rcd_point(project_id);
CREATE UNIQUE INDEX IF NOT EXISTS idx_rcd_project_type_order
    ON rcd_point(project_id, point_type, order_index);
CREATE INDEX IF NOT EXISTS idx_rcd_ref ON rcd_point(reference);
CREATE INDEX IF NOT EXISTS idx_rcd_point_no ON rcd_point(point_no);

-- 合成遥信/遥测的递归展开叶子信号；顺序转发页面从中选择实际下发目标。
CREATE TABLE IF NOT EXISTS rcd_merged_member
(
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id    INTEGER NOT NULL,
    rcd_point_id  INTEGER NOT NULL,
    sequence_no   INTEGER NOT NULL,
    reference     TEXT NOT NULL,
    is_selected   INTEGER NOT NULL DEFAULT 0,
    description   TEXT, -- RCD 参与量 des，禁止用 SCD 描述替代
    alias         TEXT, -- RCD 参与量别名
    FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,
    FOREIGN KEY(rcd_point_id) REFERENCES rcd_point(id) ON DELETE CASCADE,
    UNIQUE(project_id, rcd_point_id, sequence_no)
);
CREATE INDEX IF NOT EXISTS idx_rcd_merged_member_point
    ON rcd_merged_member(project_id, rcd_point_id, sequence_no);
CREATE UNIQUE INDEX IF NOT EXISTS idx_rcd_merged_member_selected
    ON rcd_merged_member(rcd_point_id) WHERE is_selected = 1;

--------------------------------------------------------
-- 主站点表（ratio 为遥测变比，对点换算用）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS master_point
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id      INTEGER NOT NULL,
    master_point_no INTEGER NOT NULL,
    name            TEXT,
    description     TEXT,
    point_type      INTEGER,
    ioa             INTEGER,
    asdu            INTEGER,
    ratio           REAL DEFAULT 1.0,
    remark          TEXT,
    FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_master_project ON master_point(project_id);
CREATE INDEX IF NOT EXISTS idx_master_no ON master_point(master_point_no);
CREATE INDEX IF NOT EXISTS idx_master_ioa ON master_point(ioa);

--------------------------------------------------------
-- 点表导入偏移参数（按工程和文件类型区分，2 RCD / 4 主站点表）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS point_table_import_config
(
    project_id INTEGER NOT NULL,
    file_type  INTEGER NOT NULL,
    yx_offset  INTEGER NOT NULL DEFAULT 0,
    yc_offset  INTEGER NOT NULL DEFAULT 0,
    yk_offset  INTEGER NOT NULL DEFAULT 0,
    yt_offset  INTEGER NOT NULL DEFAULT 0,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY(project_id, file_type),
    FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE
);

--------------------------------------------------------
-- CIME 数据表（一次模型侧）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS cime_records
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    cime_type       VARCHAR(64) NOT NULL,
    mrid            VARCHAR(64) NOT NULL UNIQUE,
    name            VARCHAR(128),
    path_name       VARCHAR(255) NOT NULL,
    substation_id   VARCHAR(64),
    voltage_level_id VARCHAR(64),
    bay_id          VARCHAR(64),
    p_measure       REAL,
    q_measure       REAL,
    i_measure       REAL,
    file_md5        VARCHAR(32) NOT NULL,
    updated_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 点映射（master 删除时映射保留为 NULL，人工关联优先）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS point_mapping
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id      INTEGER NOT NULL,
    scd_point_id    INTEGER,
    rcd_point_id    INTEGER NOT NULL,
    master_point_id INTEGER,
    cime_record_id  INTEGER,
    similarity      REAL DEFAULT 0.0,
    mapping_status  VARCHAR(32) NOT NULL DEFAULT 'UNMAPPED',
    manual_confirmed INTEGER DEFAULT 0,
    operator_name   VARCHAR(64),
    updated_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    check_status    VARCHAR(32) DEFAULT 'UNTESTED',
    last_test_time  TIMESTAMP,
    test_value_sent VARCHAR(64),
    test_value_recv VARCHAR(64),
    test_error      REAL,
    test_reason     TEXT,
    notes           TEXT,
    FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,
    FOREIGN KEY(scd_point_id) REFERENCES scd_point(id) ON DELETE CASCADE,
    FOREIGN KEY(rcd_point_id) REFERENCES rcd_point(id) ON DELETE CASCADE,
    FOREIGN KEY(master_point_id) REFERENCES master_point(id) ON DELETE SET NULL,
    FOREIGN KEY(cime_record_id) REFERENCES cime_records(id) ON DELETE SET NULL
);

CREATE INDEX IF NOT EXISTS idx_map_project ON point_mapping(project_id);
CREATE INDEX IF NOT EXISTS idx_map_scd ON point_mapping(scd_point_id);
CREATE INDEX IF NOT EXISTS idx_map_rcd ON point_mapping(rcd_point_id);
CREATE INDEX IF NOT EXISTS idx_map_master ON point_mapping(master_point_id);
CREATE UNIQUE INDEX IF NOT EXISTS idx_map_project_rcd_unique
    ON point_mapping(project_id, rcd_point_id) WHERE rcd_point_id IS NOT NULL;

--------------------------------------------------------
-- 站内后台验证（模拟主站实收、后台日志和事件级结果）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS backend_verify_run
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id  INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    state       TEXT NOT NULL DEFAULT 'RUNNING',
    source_file TEXT,
    started_at  TEXT NOT NULL,
    finished_at TEXT
);
CREATE INDEX IF NOT EXISTS idx_backend_run_project ON backend_verify_run(project_id, id);

CREATE TABLE IF NOT EXISTS backend_master_yx_event
(
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id        INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
    event_index   INTEGER NOT NULL,
    ioa           INTEGER NOT NULL,
    value         INTEGER NOT NULL,
    quality       INTEGER NOT NULL,
    source_time   TEXT,
    received_time TEXT NOT NULL,
    UNIQUE(run_id, event_index)
);

CREATE TABLE IF NOT EXISTS backend_history_event
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id      INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
    event_index INTEGER NOT NULL,
    seq         INTEGER,
    level       TEXT,
    event_time  TEXT NOT NULL,
    station     TEXT,
    bay         TEXT,
    device      TEXT,
    object      TEXT NOT NULL,
    action      TEXT,
    UNIQUE(run_id, event_index)
);

CREATE TABLE IF NOT EXISTS backend_verify_result
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id              INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
    result_index        INTEGER NOT NULL,
    mapping_id          INTEGER,
    master_event_index  INTEGER,
    backend_event_index INTEGER,
    master_name         TEXT,
    ioa                 INTEGER,
    master_value        TEXT,
    source_time         TEXT,
    received_time       TEXT,
    backend_time        TEXT,
    backend_station     TEXT,
    backend_bay         TEXT,
    backend_device      TEXT,
    backend_object      TEXT,
    backend_action      TEXT,
    status              TEXT NOT NULL,
    note                TEXT,
    UNIQUE(run_id, result_index)
);

--------------------------------------------------------
-- IEC104 客户端配置（每工程一组）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS iec104_config
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id  INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    netcard     TEXT DEFAULT '',
    ip          TEXT DEFAULT '',
    mask        TEXT DEFAULT '',
    gateway     TEXT DEFAULT '',
    remote_ip   TEXT DEFAULT '',
    remote_port INTEGER DEFAULT 2404,
    timeout     INTEGER DEFAULT 3000,
    asdu        INTEGER DEFAULT 1,
    cot         INTEGER DEFAULT 5000,
    sco_format  INTEGER DEFAULT 0,
    update_time DATETIME DEFAULT CURRENT_TIMESTAMP,
    UNIQUE(project_id)
);

--------------------------------------------------------
-- IEC61850 协议级配置（版本/MMS端口/GOOSE/SV、A/B 网、IED 选择）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS protocol_61850_config
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id      INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    version         TEXT DEFAULT 'Edition 1',
    mms_port        INTEGER DEFAULT 102,
    timesync        TEXT DEFAULT '本地时钟',
    sntp_server     TEXT DEFAULT '',
    sntp_interface  TEXT DEFAULT '',
    goose_enabled   INTEGER DEFAULT 1,
    sv_enabled      INTEGER DEFAULT 1,
    scd_file        TEXT DEFAULT '',
    subnet          TEXT DEFAULT '',
    netcard         TEXT DEFAULT '',
    net_type        TEXT DEFAULT 'A',
    dual_network_enabled INTEGER DEFAULT 0,
    local_ip        TEXT DEFAULT '',
    local_mask      TEXT DEFAULT '',
    local_gateway   TEXT DEFAULT '',
    netcard_b       TEXT DEFAULT '',
    local_ip_b      TEXT DEFAULT '',
    local_mask_b    TEXT DEFAULT '',
    local_gateway_b TEXT DEFAULT '',
    selected_ieds   TEXT DEFAULT '',
    remote_device_client_ip TEXT DEFAULT '',
    monitoring_backend_client_ip TEXT DEFAULT '',
    remote_device_interface TEXT DEFAULT '',
    monitoring_backend_interface TEXT DEFAULT '',
    receiver_network_json TEXT DEFAULT '', -- 接收方列表及接入方案 JSON；不是网络应用状态
    update_time     DATETIME DEFAULT CURRENT_TIMESTAMP,
    UNIQUE(project_id)
);

--------------------------------------------------------
-- 自动对点参数（每工程一行）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS point_match_config
(
    project_id             INTEGER PRIMARY KEY REFERENCES project(id) ON DELETE CASCADE,
    yc_error_threshold_pct REAL DEFAULT 0.5,
    time_tolerance_sec     INTEGER DEFAULT 2,
    require_quality_good   INTEGER DEFAULT 1,
    timeout_ms             INTEGER DEFAULT 5000,
    retry_count            INTEGER DEFAULT 1,
    send_interval_ms       INTEGER DEFAULT 200,
    updated_at             DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 主厂站自动对点运行与点级处理记录
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS master_station_point_match_run
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id  INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    started_at  DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    finished_at DATETIME,
    state       VARCHAR(32) NOT NULL DEFAULT 'RUNNING'
);

CREATE INDEX IF NOT EXISTS idx_master_station_run_project
ON master_station_point_match_run(project_id, started_at);

CREATE TABLE IF NOT EXISTS master_station_point_match_result
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id          INTEGER NOT NULL REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,
    project_id      INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    sequence        INTEGER NOT NULL,
    mapping_id      INTEGER,
    ioa             INTEGER NOT NULL,
    point_type      INTEGER NOT NULL,
    point_name      TEXT,
    ied_name        TEXT,
    reference       TEXT,
    received_value  TEXT,
    converted_value TEXT,
    quality         INTEGER NOT NULL DEFAULT 0,
    point_timestamp DATETIME,
    status          VARCHAR(32) NOT NULL,
    reason          TEXT,
    created_at      DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
);

CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_result_sequence
ON master_station_point_match_result(run_id, sequence);

--------------------------------------------------------
-- 顺序转发参数、运行与点级结果
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS sequence_forwarding_config
(
    project_id       INTEGER PRIMARY KEY REFERENCES project(id) ON DELETE CASCADE,
    send_interval_ms INTEGER NOT NULL DEFAULT 200 CHECK(send_interval_ms >= 0),
    yc_value_offset  REAL NOT NULL DEFAULT 0.1,
    retry_count      INTEGER NOT NULL DEFAULT 0 CHECK(retry_count >= 0),
    transfer_mode    VARCHAR(16) NOT NULL DEFAULT 'MANUAL'
        CHECK(transfer_mode IN ('MANUAL', 'AUTOMATIC')),
    updated_at       DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
);

-- state: RUNNING 运行中；COMPLETED 完成；COMPLETED_WITH_ERRORS 完成但含失败；
-- STOPPED 用户停止；MANUALLY_ENDED_INCOMPLETE 手动确认结束但覆盖不完整；
-- INTERRUPTED 通信/工程/程序关闭导致中断；PERSISTENCE_FAILED 记录保存失败；
-- START_FAILED 启动失败。手动空批次直接删除，不保留运行记录。
CREATE TABLE IF NOT EXISTS sequence_forwarding_run
(
    id               INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id       INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    point_type       INTEGER NOT NULL,
    state            VARCHAR(32) NOT NULL DEFAULT 'RUNNING',
    total_count      INTEGER NOT NULL,
    processed_count  INTEGER NOT NULL DEFAULT 0,
    succeeded_count  INTEGER NOT NULL DEFAULT 0,
    failed_count     INTEGER NOT NULL DEFAULT 0,
    send_interval_ms INTEGER NOT NULL,
    yc_value_offset  REAL NOT NULL,
    retry_count      INTEGER NOT NULL DEFAULT 0,
    transfer_mode    VARCHAR(16) NOT NULL DEFAULT 'MANUAL'
        CHECK(transfer_mode IN ('MANUAL', 'AUTOMATIC')),
    operator_name    TEXT,
    started_at       DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    finished_at      DATETIME
);

CREATE INDEX IF NOT EXISTS idx_sequence_forwarding_run_project
ON sequence_forwarding_run(project_id, id);

-- status: PENDING 未执行；IN_PROGRESS 已写入派发标记；COMPLETED 成功；
-- FAILED 失败；PARTIAL 部分完成；UNKNOWN 已派发但最终结果未可靠保存。
-- 终态统计以逐点记录为准：PARTIAL/UNKNOWN 计入异常，PENDING 不计入已处理。
CREATE TABLE IF NOT EXISTS sequence_forwarding_result
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id          INTEGER NOT NULL REFERENCES sequence_forwarding_run(id) ON DELETE CASCADE,
    project_id      INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    queue_index     INTEGER NOT NULL,
    mapping_id      INTEGER,
    rcd_point_id    INTEGER NOT NULL,
    scd_point_id    INTEGER NOT NULL,
    order_index     INTEGER NOT NULL,
    point_no        INTEGER,
    point_type      INTEGER NOT NULL,
    point_name      TEXT,
    rcd_reference   TEXT,
    scd_reference   TEXT,
    ied_name        TEXT,
    status          VARCHAR(32) NOT NULL,
    sent_value      TEXT,
    reason          TEXT,
    finished_at     DATETIME,
    UNIQUE(run_id, queue_index)
);

CREATE TABLE IF NOT EXISTS sequence_forwarding_attempt
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id      INTEGER NOT NULL REFERENCES sequence_forwarding_run(id) ON DELETE CASCADE,
    queue_index INTEGER NOT NULL,
    rcd_point_id INTEGER NOT NULL,
    attempt_no  INTEGER NOT NULL,
    action      VARCHAR(16) NOT NULL,
    value       TEXT,
    success     INTEGER NOT NULL DEFAULT 0,
    reason      TEXT,
    started_at  DATETIME,
    finished_at DATETIME NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_sequence_forwarding_attempt_run
ON sequence_forwarding_attempt(run_id, queue_index, attempt_no);

--------------------------------------------------------
-- IEC103 点表（IEC103 保护装置串行点表，FUN+INF 寻址）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS iec103_point
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    device_id   INTEGER NOT NULL DEFAULT 0,   -- 装置编号（保护/测控装置）
    fun         INTEGER NOT NULL DEFAULT 0,   -- 功能类型（0-255）
    inf         INTEGER NOT NULL DEFAULT 0,   -- 信息序号（0-255）
    name        TEXT    DEFAULT '',
    type        INTEGER DEFAULT 0,            -- 点类型（PointType：1遥信 2遥测 3遥控 4遥调）
    unit        TEXT    DEFAULT '',
    scale       REAL    DEFAULT 1.0,          -- 倍率（测量值原始值×scale=工程值）
    remark      TEXT    DEFAULT '',
    UNIQUE(device_id, fun, inf)
);

CREATE INDEX IF NOT EXISTS idx_iec103_device ON iec103_point(device_id);
CREATE INDEX IF NOT EXISTS idx_iec103_funinf ON iec103_point(fun, inf);
