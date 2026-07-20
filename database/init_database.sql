-- =====================================================
-- PointMatchGuide Database Schema
-- SQLite v1.0
--
-- 应用程序使用两个独立的 SQLite 数据库：
--   1. config.db  — 全局配置（用户、最近工程）
--   2. project.db — 工程数据（IED、点表、通信配置）
-- =====================================================

PRAGMA foreign_keys = ON;

-- =====================================================
-- 配置库 (config.db)
-- =====================================================

--------------------------------------------------------
-- 用户表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS users
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    username            TEXT NOT NULL UNIQUE,
    password            TEXT NOT NULL,
    role                TEXT NOT NULL DEFAULT 'operator',
    enable              INTEGER NOT NULL DEFAULT 1,
    last_login_time     DATETIME,
    created_at          DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 最近工程
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS recent_projects
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    name                TEXT NOT NULL,
    path                TEXT NOT NULL UNIQUE,
    station_name        TEXT,
    last_open_time      DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- =====================================================
-- 项目库 (project.db)
-- =====================================================

--------------------------------------------------------
-- 通信配置
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS communication_config
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    -- A网口（模拟调度主站）
    master_protocol     INTEGER DEFAULT 1,
    master_local_ip     TEXT,
    master_local_port   INTEGER,
    master_remote_ip    TEXT,
    master_remote_port  INTEGER,

    -- B网口（模拟保护测控）
    device_protocol     INTEGER DEFAULT 2,
    device_local_ip     TEXT,
    device_local_port   INTEGER,
    device_remote_ip    TEXT,
    device_remote_port  INTEGER,

    -- C网口（监控后台）
    monitor_ip          TEXT,

    update_time         DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 工程文件（导入的文件拷贝到工程目录后的记录）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project
(
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    name         TEXT NOT NULL,
    description  TEXT,
    created_at   DATETIME DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS project_file
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    -- 文件类型：1 SCD / 2 RCD / 3 CIME / 4 主站点表 / 5 告警文件 / 6 测试报告
    file_type           INTEGER NOT NULL,
    version             TEXT NOT NULL,
    file_name           TEXT NOT NULL,
    file_path           TEXT NOT NULL,
    md5                 TEXT,
    file_size           INTEGER,
    is_current          INTEGER NOT NULL DEFAULT 1
                            CHECK(is_current IN (0,1)),
    remark              TEXT,
    create_time         DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,

    UNIQUE(file_type, version)
);

--------------------------------------------------------
-- IED 设备
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS ied
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    name                TEXT NOT NULL,
    description         TEXT,
    manufacturer        TEXT,
    access_point        TEXT,
    ip                  TEXT
);

--------------------------------------------------------
-- SCD点表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS scd_point
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    project_id          INTEGER NOT NULL,
    ied_id              INTEGER,

    -- 基本信息
    name                TEXT,
    description         TEXT,
    point_type          INTEGER,
    fc                  TEXT,

    -- IEC61850 引用
    ld_inst             TEXT,
    ln_class            TEXT,
    ln_inst             TEXT,
    do_name             TEXT,
    da_name             TEXT,
    reference           TEXT,
    ied_name            TEXT,

    -- 扩展信息
    remark              TEXT,

    FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE,

    FOREIGN KEY(ied_id)
        REFERENCES ied(id)
        ON DELETE CASCADE,

    UNIQUE(project_id, reference)
);

--------------------------------------------------------
-- RCD点表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS rcd_point
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id          INTEGER NOT NULL,

    -- 点信息
    point_no            INTEGER,
    point_type          INTEGER,
    name                TEXT,
    description         TEXT,
    alias               TEXT,

    -- IEC61850引用
    reference           TEXT,
    
    -- RCD属性
    negative            INTEGER,
    time_tag            INTEGER,
    private_info        TEXT,
    remark              TEXT,

    FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_rcd_project
ON rcd_point(project_id);

CREATE INDEX IF NOT EXISTS idx_rcd_reference
ON rcd_point(reference);

CREATE INDEX IF NOT EXISTS idx_rcd_point_no
ON rcd_point(point_no);

--------------------------------------------------------
-- 主站点表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS master_point
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id          INTEGER NOT NULL,

    -- 主站信息
    master_point_no     INTEGER NOT NULL,
    name                TEXT,
    description         TEXT,
    point_type          INTEGER,

    -- IEC104
    ioa                 INTEGER,
    asdu                INTEGER,
    remark              TEXT,

    FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_master_project
ON master_point(project_id);

CREATE INDEX IF NOT EXISTS idx_master_no
ON master_point(master_point_no);

CREATE INDEX IF NOT EXISTS idx_master_ioa
ON master_point(ioa);

--------------------------------------------------------
-- CIME数据表
--------------------------------------------------------
CREATE TABLE cime_records (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    cime_type VARCHAR(64) NOT NULL,        -- CIME数据类型，如 "ACLineDot" (交流线路端点)
    mrid VARCHAR(64) NOT NULL UNIQUE,      -- 物理全局唯一标识 (mRID)
    name VARCHAR(128),                     -- 中文原名
    path_name VARCHAR(255) NOT NULL,       -- 标准带路径全名 (如：国调.华新换流站/500kV.华渡5115线)
    substation_id VARCHAR(64),             -- 厂站标识 (Substation mRID)
    voltage_level_id VARCHAR(64),          -- 电压等级标识 (VoltageLevel mRID)
    bay_id VARCHAR(64),                    -- 所属间隔标识 (Bay mRID)
    
    -- 对应量测项的配置或默认值
    p_measure REAL,                        -- 有功量测默认值/实时值
    q_measure REAL,                        -- 无功量测默认值/实时值
    i_measure REAL,                        -- 电流量测默认值/实时值
    
    file_md5 VARCHAR(32) NOT NULL,         -- CIME文件版本MD5
    updated_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 对点关系表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS point_mapping
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id          INTEGER NOT NULL,

    -- 三方关联
    scd_point_id INTEGER,                 -- 关联 scd_point.id (二次侧SCD)
    rcd_point_id INTEGER,                 -- 关联 rcd_point.id (转发RCD)
    master_point_id INTEGER,              -- 关联 master_point.id (主站侧)
    cime_record_id INTEGER,               -- 关联 cime_records.id (一次模型侧，可为空)

    -- 映射元数据
    similarity REAL DEFAULT 0.0,          
    mapping_status VARCHAR(32) NOT NULL,  -- 'AUTO', 'MANUAL', 'UNMAPPED'
    operator_name VARCHAR(64),            
    updated_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,

    -- 对点测试结果
    check_status VARCHAR(32) DEFAULT 'UNTESTED', 
    last_test_time TIMESTAMP,             
    test_value_sent VARCHAR(64),          
    test_value_recv VARCHAR(64),          
    test_error REAL,                      
    notes TEXT,                           
    
    FOREIGN KEY (scd_point_id) REFERENCES scd_point(id) ON DELETE CASCADE,
    FOREIGN KEY (rcd_point_id) REFERENCES rcd_point(id) ON DELETE CASCADE,
    FOREIGN KEY (master_point_id) REFERENCES master_point(id) ON DELETE CASCADE,
    FOREIGN KEY (cime_record_id) REFERENCES cime_records(id) ON DELETE SET NULL
);

CREATE INDEX IF NOT EXISTS idx_mapping_project
ON point_mapping(project_id);

CREATE INDEX IF NOT EXISTS idx_mapping_scd
ON point_mapping(scd_point_id);

CREATE INDEX IF NOT EXISTS idx_mapping_rcd
ON point_mapping(rcd_point_id);

CREATE INDEX IF NOT EXISTS idx_mapping_master
ON point_mapping(master_point_id);

