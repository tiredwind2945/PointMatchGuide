-- =====================================================
-- PointMatchGuide project.db 目标表结构
-- SQLite v2.0（与工程 Store::createTables 完全对齐）
--
-- 运行时由各工程 Store 自动建表；本文件是 project.db 当前目标结构的权威参考，
-- 并由 Schema 契约测试校验与运行时建表结果的一致性。
-- 本文件不定义或承担历史数据库迁移。
-- =====================================================

PRAGMA foreign_keys = ON;

--------------------------------------------------------
-- 工程（ProjectStore）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project
(
    id          INTEGER PRIMARY KEY CHECK(id = 1), -- 每个 project.db 只允许一个工程
    name        TEXT NOT NULL,
    description TEXT,
    point_match_mode TEXT NOT NULL DEFAULT 'station_remote_check',
    -- station_remote_check/master_station_simulation/master_station_point_match/sequence_forwarding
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
-- 工程间隔身份及显式点归属（BayStore）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project_bay (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    name TEXT NOT NULL CHECK(length(name) BETWEEN 1 AND 255 AND name=trim(name)),
    UNIQUE(project_id,name),
    UNIQUE(project_id,id)
);
CREATE TABLE IF NOT EXISTS point_bay_binding (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    bay_id INTEGER NOT NULL,
    rcd_point_id INTEGER REFERENCES rcd_point(id) ON DELETE CASCADE,
    master_point_id INTEGER REFERENCES master_point(id) ON DELETE CASCADE,
    CHECK((rcd_point_id IS NOT NULL AND master_point_id IS NULL) OR
          (rcd_point_id IS NULL AND master_point_id IS NOT NULL)),
    FOREIGN KEY(project_id,bay_id) REFERENCES project_bay(project_id,id) ON DELETE CASCADE
);
CREATE UNIQUE INDEX IF NOT EXISTS idx_point_bay_rcd ON point_bay_binding(project_id,rcd_point_id) WHERE rcd_point_id IS NOT NULL;
CREATE UNIQUE INDEX IF NOT EXISTS idx_point_bay_master ON point_bay_binding(project_id,master_point_id) WHERE master_point_id IS NOT NULL;
CREATE TRIGGER IF NOT EXISTS point_bay_project_insert BEFORE INSERT ON point_bay_binding
    WHEN (NEW.rcd_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM rcd_point WHERE id=NEW.rcd_point_id AND project_id=NEW.project_id))
      OR (NEW.master_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM master_point WHERE id=NEW.master_point_id AND project_id=NEW.project_id))
    BEGIN SELECT RAISE(ABORT,'bay point belongs to another project'); END;
CREATE TRIGGER IF NOT EXISTS point_bay_project_update BEFORE UPDATE ON point_bay_binding
    WHEN (NEW.rcd_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM rcd_point WHERE id=NEW.rcd_point_id AND project_id=NEW.project_id))
      OR (NEW.master_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM master_point WHERE id=NEW.master_point_id AND project_id=NEW.project_id))
    BEGIN SELECT RAISE(ABORT,'bay point belongs to another project'); END;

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
    action_time     TIMESTAMP,
    reset_time      TIMESTAMP,
    acceptance_time TIMESTAMP,
    acceptor_name   VARCHAR(64),
    channel_results TEXT,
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
-- 逐点验收不可变记录（只追加，保留映射重建前的点快照）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS point_acceptance_record
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id      INTEGER NOT NULL,
    mapping_id      INTEGER NOT NULL,
    rcd_point_no    INTEGER,
    point_type      INTEGER,
    point_name      TEXT,
    scd_reference   TEXT,
    status          VARCHAR(32) NOT NULL,
    sent_value      VARCHAR(64),
    received_value  VARCHAR(64),
    test_error      REAL,
    reason          TEXT,
    action_time     TIMESTAMP,
    reset_time      TIMESTAMP,
    acceptance_time TIMESTAMP NOT NULL,
    acceptor_name   VARCHAR(64) NOT NULL,
    channel_results TEXT,
    created_at      TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_point_acceptance_project
ON point_acceptance_record(project_id, id);
CREATE TRIGGER IF NOT EXISTS point_acceptance_no_update
BEFORE UPDATE ON point_acceptance_record
BEGIN SELECT RAISE(ABORT, 'acceptance record is append-only'); END;
CREATE TRIGGER IF NOT EXISTS point_acceptance_no_delete
BEFORE DELETE ON point_acceptance_record
BEGIN SELECT RAISE(ABORT, 'acceptance record is append-only'); END;

--------------------------------------------------------
-- 站内后台验证（模拟主站实收、后台日志和事件级结果）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS backend_verify_run (
id INTEGER PRIMARY KEY AUTOINCREMENT, project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
state TEXT NOT NULL DEFAULT 'RUNNING', source_file TEXT, started_at TEXT NOT NULL, finished_at TEXT,
source_kind TEXT NOT NULL DEFAULT '', source_run_id TEXT NOT NULL DEFAULT '', context_json TEXT NOT NULL DEFAULT '{}',
check_kind TEXT NOT NULL DEFAULT 'LOG', name_threshold REAL NOT NULL DEFAULT 0.5, window_seconds INTEGER NOT NULL DEFAULT 60,
tolerance_ms INTEGER NOT NULL DEFAULT 0, finish_reason TEXT NOT NULL DEFAULT '',
current_history_id INTEGER REFERENCES backend_history_revision(id), current_check_id INTEGER REFERENCES backend_check_revision(id));

CREATE INDEX IF NOT EXISTS idx_backend_run_project ON backend_verify_run(project_id,id);

CREATE TABLE IF NOT EXISTS backend_master_yx_event (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
event_index INTEGER NOT NULL, ioa INTEGER NOT NULL, value INTEGER NOT NULL, quality INTEGER NOT NULL,
source_time TEXT, received_time TEXT NOT NULL, channel INTEGER NOT NULL DEFAULT 0, type_id INTEGER NOT NULL DEFAULT 0,
cause INTEGER NOT NULL DEFAULT 0, has_full_timestamp INTEGER NOT NULL DEFAULT 0, stage TEXT NOT NULL DEFAULT '',
capture_started_at TEXT, UNIQUE(run_id,event_index));

CREATE TABLE IF NOT EXISTS backend_history_revision (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision INTEGER NOT NULL CHECK(revision>0), created_at TEXT NOT NULL, operator_name TEXT NOT NULL,
source_file TEXT NOT NULL, sha256 TEXT NOT NULL, UNIQUE(run_id,revision));

CREATE TABLE IF NOT EXISTS backend_history_event (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision_id INTEGER NOT NULL REFERENCES backend_history_revision(id), event_index INTEGER NOT NULL,
seq INTEGER, level TEXT, event_time TEXT NOT NULL, station TEXT, bay TEXT, device TEXT, object TEXT NOT NULL, action TEXT,
source_line INTEGER NOT NULL DEFAULT 0, evidence_json TEXT NOT NULL DEFAULT '{}',
UNIQUE(run_id,revision_id,event_index));

CREATE TABLE IF NOT EXISTS backend_check_revision (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision INTEGER NOT NULL CHECK(revision>0), history_revision_id INTEGER NOT NULL REFERENCES backend_history_revision(id),
source_event_count INTEGER NOT NULL CHECK(source_event_count>=0), created_at TEXT NOT NULL, operator_name TEXT NOT NULL,
check_kind TEXT NOT NULL, name_threshold REAL NOT NULL, window_seconds INTEGER NOT NULL, tolerance_ms INTEGER NOT NULL,
UNIQUE(run_id,revision));

CREATE TABLE IF NOT EXISTS backend_verify_result (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
revision_id INTEGER NOT NULL REFERENCES backend_check_revision(id), result_index INTEGER NOT NULL,
mapping_id INTEGER, master_event_index INTEGER, backend_event_index INTEGER, master_name TEXT, ioa INTEGER, master_value TEXT,
source_time TEXT, received_time TEXT, backend_time TEXT, backend_station TEXT, backend_bay TEXT, backend_device TEXT,
backend_object TEXT, backend_action TEXT, status TEXT NOT NULL, note TEXT, channel INTEGER NOT NULL DEFAULT 0,
delta_ms INTEGER NOT NULL DEFAULT 0, has_delta INTEGER NOT NULL DEFAULT 0, time_quality TEXT NOT NULL DEFAULT '',
stage TEXT NOT NULL DEFAULT '', UNIQUE(run_id,revision_id,result_index));

CREATE TABLE IF NOT EXISTS backend_lifecycle_event (
id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES backend_verify_run(id) ON DELETE CASCADE,
action TEXT NOT NULL, state TEXT NOT NULL, operator_name TEXT NOT NULL, event_timestamp TEXT NOT NULL,
source_event_count INTEGER NOT NULL CHECK(source_event_count>=0), reason TEXT NOT NULL);

CREATE INDEX IF NOT EXISTS idx_backend_lifecycle_run ON backend_lifecycle_event(run_id,id);

CREATE TRIGGER IF NOT EXISTS backend_run_context_immutable BEFORE UPDATE OF id,project_id,started_at,source_kind,source_run_id,context_json,check_kind ON backend_verify_run BEGIN SELECT RAISE(ABORT,'backend capture context is immutable'); END;

CREATE TRIGGER IF NOT EXISTS backend_run_no_delete BEFORE DELETE ON backend_verify_run BEGIN SELECT RAISE(ABORT,'backend runs cannot be deleted'); END;

CREATE TRIGGER IF NOT EXISTS backend_master_yx_event_no_update BEFORE UPDATE ON backend_master_yx_event BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_master_yx_event_no_delete BEFORE DELETE ON backend_master_yx_event BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_history_revision_no_update BEFORE UPDATE ON backend_history_revision BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_history_revision_no_delete BEFORE DELETE ON backend_history_revision BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_history_event_no_update BEFORE UPDATE ON backend_history_event BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_history_event_no_delete BEFORE DELETE ON backend_history_event BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_check_revision_no_update BEFORE UPDATE ON backend_check_revision BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_check_revision_no_delete BEFORE DELETE ON backend_check_revision BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_verify_result_no_update BEFORE UPDATE ON backend_verify_result BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_verify_result_no_delete BEFORE DELETE ON backend_verify_result BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_lifecycle_event_no_update BEFORE UPDATE ON backend_lifecycle_event BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

CREATE TRIGGER IF NOT EXISTS backend_lifecycle_event_no_delete BEFORE DELETE ON backend_lifecycle_event BEGIN SELECT RAISE(ABORT,'backend process evidence is append-only'); END;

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
    channels_json TEXT DEFAULT '',
    active_channel INTEGER DEFAULT 0,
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
-- 每条主站子信号独立绑定一个 RCD 合成点叶子，不改变共享点映射的一 RCD 一记录约束。
CREATE TABLE IF NOT EXISTS master_station_child_binding (
master_point_id INTEGER PRIMARY KEY REFERENCES master_point(id) ON DELETE CASCADE,
project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
rcd_merged_member_id INTEGER NOT NULL REFERENCES rcd_merged_member(id) ON DELETE CASCADE);

CREATE INDEX IF NOT EXISTS idx_master_station_child_binding_project ON master_station_child_binding(project_id);

CREATE TABLE IF NOT EXISTS master_station_point_match_run (
id INTEGER PRIMARY KEY AUTOINCREMENT,
project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
started_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
finished_at DATETIME, state VARCHAR(32) NOT NULL DEFAULT 'RUNNING',
task_id TEXT NOT NULL, operator_name TEXT NOT NULL, basis_json TEXT NOT NULL);

CREATE INDEX IF NOT EXISTS idx_master_station_run_project ON master_station_point_match_run(project_id, started_at);

CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_task_id ON master_station_point_match_run(task_id);

CREATE TABLE IF NOT EXISTS master_station_task_point (
id INTEGER PRIMARY KEY AUTOINCREMENT,
run_id INTEGER NOT NULL REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,
position INTEGER NOT NULL, master_point_id INTEGER NOT NULL, ioa INTEGER NOT NULL,
point_type INTEGER NOT NULL, point_name TEXT, ied_name TEXT, reference TEXT,
mapping_id INTEGER, child_member_id INTEGER, diagnostic TEXT);

CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_task_point_position ON master_station_task_point(run_id, position);

CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_task_point_identity ON master_station_task_point(run_id, master_point_id);

CREATE TABLE IF NOT EXISTS master_station_task_event (
id INTEGER PRIMARY KEY AUTOINCREMENT,
run_id INTEGER NOT NULL REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,
action TEXT NOT NULL, operator_name TEXT NOT NULL, sequence INTEGER NOT NULL CHECK(sequence >= 0),
event_timestamp DATETIME NOT NULL, reason TEXT);

CREATE INDEX IF NOT EXISTS idx_master_station_task_event_run ON master_station_task_event(run_id, id);

CREATE TABLE IF NOT EXISTS master_station_point_match_result (
id INTEGER PRIMARY KEY AUTOINCREMENT,
run_id INTEGER NOT NULL REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,
project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
sequence INTEGER NOT NULL CHECK(sequence > 0),
retry_of_sequence INTEGER NOT NULL DEFAULT 0 CHECK(retry_of_sequence >= 0 AND retry_of_sequence < sequence),
mapping_id INTEGER, master_point_id INTEGER, child_member_id INTEGER,
ioa INTEGER NOT NULL, point_type INTEGER NOT NULL, point_name TEXT,
ied_name TEXT, reference TEXT, received_value TEXT, converted_value TEXT,
quality INTEGER NOT NULL DEFAULT 0, point_timestamp DATETIME,
status VARCHAR(32) NOT NULL, reason TEXT, created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP);

CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_result_sequence ON master_station_point_match_result(run_id, sequence);

CREATE TRIGGER IF NOT EXISTS master_station_run_basis_immutable BEFORE UPDATE OF id,project_id,started_at,task_id,operator_name,basis_json ON master_station_point_match_run BEGIN SELECT RAISE(ABORT,'station task basis is immutable'); END;

CREATE TRIGGER IF NOT EXISTS master_station_run_no_delete BEFORE DELETE ON master_station_point_match_run BEGIN SELECT RAISE(ABORT,'station tasks cannot be deleted'); END;

CREATE TRIGGER IF NOT EXISTS master_station_task_point_no_update BEFORE UPDATE ON master_station_task_point BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_station_task_point_no_delete BEFORE DELETE ON master_station_task_point BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_station_task_event_no_update BEFORE UPDATE ON master_station_task_event BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_station_task_event_no_delete BEFORE DELETE ON master_station_task_event BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_station_point_match_result_no_update BEFORE UPDATE ON master_station_point_match_result BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_station_point_match_result_no_delete BEFORE DELETE ON master_station_point_match_result BEGIN SELECT RAISE(ABORT,'station task records are append-only'); END;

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

-- 尝试为原始过程，只追加；运行身份/参数冻结。无尝试的空运行可按原流程丢弃。
CREATE TRIGGER IF NOT EXISTS sequence_forwarding_attempt_no_update BEFORE UPDATE ON sequence_forwarding_attempt BEGIN SELECT RAISE(ABORT,'sequence attempts are append-only'); END;
CREATE TRIGGER IF NOT EXISTS sequence_forwarding_attempt_no_delete BEFORE DELETE ON sequence_forwarding_attempt BEGIN SELECT RAISE(ABORT,'sequence attempts are append-only'); END;
CREATE TRIGGER IF NOT EXISTS sequence_forwarding_run_basis_immutable BEFORE UPDATE OF id,project_id,point_type,total_count,send_interval_ms,yc_value_offset,retry_count,transfer_mode,operator_name,started_at ON sequence_forwarding_run BEGIN SELECT RAISE(ABORT,'sequence run basis is immutable'); END;
CREATE TRIGGER IF NOT EXISTS sequence_forwarding_run_audit_no_delete BEFORE DELETE ON sequence_forwarding_run WHEN EXISTS(SELECT 1 FROM sequence_forwarding_attempt WHERE run_id=OLD.id) BEGIN SELECT RAISE(ABORT,'sequence runs with attempts cannot be deleted'); END;


-- 模拟主站预验收：冻结主站点表及文件基准，接收/命令事件和人工确认只追加。
CREATE TABLE IF NOT EXISTS master_simulation_run (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id INTEGER NOT NULL REFERENCES project(id),
    state TEXT NOT NULL CHECK(state IN ('RUNNING','COMPLETED','INCOMPLETE','INTERRUPTED')),
    started_at TEXT NOT NULL,
    finished_at TEXT,
    operator_name TEXT NOT NULL,
    channel INTEGER NOT NULL CHECK(channel BETWEEN 0 AND 3),
    endpoint TEXT NOT NULL,
    points_json TEXT NOT NULL,
    files_json TEXT NOT NULL,
    validation_json TEXT NOT NULL,
    channels_json TEXT NOT NULL,
    comparison_window_ms INTEGER NOT NULL CHECK(comparison_window_ms BETWEEN 10 AND 300000),
    yc_tolerance_pct REAL NOT NULL CHECK(yc_tolerance_pct BETWEEN 0 AND 10)
);

CREATE TABLE IF NOT EXISTS master_simulation_event (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id INTEGER NOT NULL REFERENCES master_simulation_run(id),
    sequence INTEGER NOT NULL CHECK(sequence > 0),
    point_type INTEGER NOT NULL CHECK(point_type BETWEEN 0 AND 4),
    ioa INTEGER NOT NULL CHECK(ioa BETWEEN 0 AND 16777215),
    kind TEXT NOT NULL CHECK(kind IN ('RECEIVE','COMMAND','LIFECYCLE')),
    channel INTEGER NOT NULL CHECK(channel BETWEEN 0 AND 3),
    value TEXT NOT NULL,
    quality INTEGER NOT NULL CHECK(quality BETWEEN 0 AND 255),
    success INTEGER NOT NULL CHECK(success IN (0,1)),
    protocol_time TEXT,
    received_at TEXT NOT NULL,
    note TEXT NOT NULL,
    CHECK((kind='LIFECYCLE' AND point_type=0 AND ioa=0) OR (kind!='LIFECYCLE' AND point_type BETWEEN 1 AND 4 AND ioa>0)),
    UNIQUE(run_id, sequence)
);

CREATE TABLE IF NOT EXISTS master_simulation_confirmation (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id INTEGER NOT NULL REFERENCES master_simulation_run(id),
    point_type INTEGER NOT NULL CHECK(point_type BETWEEN 1 AND 4),
    ioa INTEGER NOT NULL CHECK(ioa BETWEEN 1 AND 16777215),
    sample_sequence INTEGER,
    status TEXT NOT NULL CHECK(status IN ('PASS','FAIL','UNTESTED')),
    note TEXT NOT NULL,
    operator_name TEXT NOT NULL,
    accepted_at TEXT NOT NULL,
    FOREIGN KEY(run_id,sample_sequence) REFERENCES master_simulation_event(run_id,sequence)
);

CREATE INDEX IF NOT EXISTS idx_master_simulation_confirmation ON master_simulation_confirmation(run_id,point_type,ioa,id);

CREATE TRIGGER IF NOT EXISTS master_simulation_basis_immutable BEFORE UPDATE OF id,project_id,points_json,files_json,validation_json,started_at,operator_name,channel,endpoint,channels_json,comparison_window_ms,yc_tolerance_pct ON master_simulation_run BEGIN SELECT RAISE(ABORT,'preacceptance basis is immutable'); END;

CREATE TRIGGER IF NOT EXISTS master_simulation_event_no_update BEFORE UPDATE ON master_simulation_event BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_simulation_event_no_delete BEFORE DELETE ON master_simulation_event BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_simulation_confirmation_no_update BEFORE UPDATE ON master_simulation_confirmation BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END;

CREATE TRIGGER IF NOT EXISTS master_simulation_confirmation_no_delete BEFORE DELETE ON master_simulation_confirmation BEGIN SELECT RAISE(ABORT,'preacceptance audit is append-only'); END;

-- 普通遥信策略检查点，只追加
CREATE TABLE IF NOT EXISTS station_yx_strategy (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id TEXT NOT NULL,
    revision INTEGER NOT NULL CHECK(revision>0),
    mapping_id INTEGER NOT NULL,
    snapshot_json TEXT NOT NULL,
    UNIQUE(run_id,revision)
);
CREATE TRIGGER IF NOT EXISTS station_yx_strategy_no_update BEFORE UPDATE ON station_yx_strategy BEGIN SELECT RAISE(ABORT,'strategy audit is append-only'); END;
CREATE TRIGGER IF NOT EXISTS station_yx_strategy_no_delete BEFORE DELETE ON station_yx_strategy BEGIN SELECT RAISE(ABORT,'strategy audit is append-only'); END;

-- 站内遥信批次检查点：与单点策略及结果原子提交，不修改历史记录。
CREATE TABLE IF NOT EXISTS station_yx_batch (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id TEXT NOT NULL,
    revision INTEGER NOT NULL CHECK(revision>0),
    snapshot_json TEXT NOT NULL,
    UNIQUE(run_id,revision)
);
CREATE TRIGGER IF NOT EXISTS station_yx_batch_no_update BEFORE UPDATE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END;
CREATE TRIGGER IF NOT EXISTS station_yx_batch_no_delete BEFORE DELETE ON station_yx_batch BEGIN SELECT RAISE(ABORT,'batch audit is append-only'); END;

-- 已由公共 RCD 解析门面提取的合成原始公式。
CREATE TABLE IF NOT EXISTS rcd_logic_expression (
    project_id INTEGER NOT NULL,
    alias TEXT NOT NULL,
    expression TEXT NOT NULL,
    PRIMARY KEY(project_id,alias),
    FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE
);

-- Version-bound reacceptance tasks
CREATE TABLE IF NOT EXISTS reacceptance_task (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id INTEGER NOT NULL REFERENCES project_file(id),
    source TEXT NOT NULL CHECK(source IN ('mapping','manual','station_auto')),
    point_type INTEGER NOT NULL CHECK(point_type BETWEEN 1 AND 4),
    ioa INTEGER NOT NULL CHECK(ioa BETWEEN 1 AND 16777215),
    point_name TEXT NOT NULL,
    reference TEXT NOT NULL,
    basis TEXT NOT NULL,
    min_run_id INTEGER NOT NULL,
    min_evidence_id INTEGER NOT NULL,
    status TEXT NOT NULL DEFAULT 'PENDING' CHECK(status IN ('PENDING','PASS','FAIL','SUPERSEDED')),
    evidence_id INTEGER NOT NULL DEFAULT 0,
    created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    completed_at TEXT NOT NULL DEFAULT '',
    UNIQUE(file_id,source,point_type,ioa)
);
CREATE INDEX IF NOT EXISTS idx_reacceptance_source_point ON reacceptance_task(source,point_type,ioa,status);
CREATE TRIGGER IF NOT EXISTS reacceptance_basis_immutable
BEFORE UPDATE OF file_id,source,point_type,ioa,point_name,reference,basis,min_run_id,min_evidence_id,created_at ON reacceptance_task
BEGIN SELECT RAISE(ABORT,'reacceptance basis is immutable'); END;
CREATE TRIGGER IF NOT EXISTS reacceptance_no_delete
BEFORE DELETE ON reacceptance_task
BEGIN SELECT RAISE(ABORT,'reacceptance tasks cannot be deleted'); END;

CREATE TABLE IF NOT EXISTS station_auto_acceptance (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id INTEGER NOT NULL REFERENCES backend_verify_run(id),
    check_id INTEGER NOT NULL REFERENCES backend_check_revision(id),
    point_type INTEGER NOT NULL,
    ioa INTEGER NOT NULL,
    point_name TEXT NOT NULL,
    reference TEXT NOT NULL,
    status TEXT NOT NULL CHECK(status IN ('PASS','FAIL')),
    basis TEXT NOT NULL,
    UNIQUE(check_id,point_type,ioa)
);
CREATE INDEX IF NOT EXISTS idx_station_auto_acceptance_point ON station_auto_acceptance(basis,point_type,ioa,id);
CREATE TRIGGER IF NOT EXISTS station_auto_acceptance_no_update BEFORE UPDATE ON station_auto_acceptance
BEGIN SELECT RAISE(ABORT,'station auto acceptance is append-only'); END;
CREATE TRIGGER IF NOT EXISTS station_auto_acceptance_no_delete BEFORE DELETE ON station_auto_acceptance
BEGIN SELECT RAISE(ABORT,'station auto acceptance is append-only'); END;
