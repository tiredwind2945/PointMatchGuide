-- =====================================================
-- PointMatchTool Database
-- SQLite v1.0
-- =====================================================

PRAGMA foreign_keys = ON;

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
-- 工程表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    -- 工程名称
    name                TEXT NOT NULL UNIQUE,

    -- 变电站名称（解析SCD获得）
    station_name        TEXT NOT NULL,

    -- 电压等级
    voltage_level       TEXT,

    -- 厂商（从各 IED 的 manufacturer 合并去重）
    manufacturer        TEXT,

    -- 工程描述
    description         TEXT,

    ----------------------------------------------------
    -- 工程文件（建议保存相对路径）
    ----------------------------------------------------

    -- SCD文件
    scd_path            TEXT NOT NULL,

    -- RCD文件（可为空）
    rcd_path            TEXT,

    -- CIME文件（可为空）
    cime_path           TEXT,

    -- 主站点表
    point_table_path    TEXT,

    ----------------------------------------------------

    create_time         DATETIME DEFAULT CURRENT_TIMESTAMP,

    update_time         DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 通信配置
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS communication_config
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    project_id          INTEGER NOT NULL UNIQUE,

    ----------------------------------------------------
    -- A网口（模拟调度主站）
    ----------------------------------------------------

    master_protocol     INTEGER DEFAULT 1,

    master_local_ip     TEXT,

    master_local_port   INTEGER,

    master_remote_ip    TEXT,

    master_remote_port  INTEGER,

    ----------------------------------------------------
    -- B网口（模拟保护测控）
    ----------------------------------------------------

    device_protocol     INTEGER DEFAULT 2,

    device_local_ip     TEXT,

    device_local_port   INTEGER,

    device_remote_ip    TEXT,

    device_remote_port  INTEGER,

    ----------------------------------------------------
    -- C网口（监控后台）
    ----------------------------------------------------

    monitor_ip          TEXT,

    ----------------------------------------------------

    update_time         DATETIME DEFAULT CURRENT_TIMESTAMP,

    FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE
);

--------------------------------------------------------
-- IED设备
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS ied
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    project_id          INTEGER NOT NULL,

    name                TEXT NOT NULL,

    description         TEXT,

    manufacturer        TEXT,

    access_point        TEXT,

    ip                  TEXT,

    FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE
);

--------------------------------------------------------
-- 点表（统一点模型）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS point
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    project_id          INTEGER NOT NULL,

    ied_id              INTEGER,

    ----------------------------------------------------
    -- 基本信息
    ----------------------------------------------------

    name                TEXT,

    description         TEXT,

    point_type          INTEGER,

    fc                  TEXT,

    ----------------------------------------------------
    -- IEC61850引用
    ----------------------------------------------------

    ld_inst             TEXT,

    ln_class            TEXT,

    ln_inst             TEXT,

    do_name             TEXT,

    da_name             TEXT,

    reference           TEXT,

    ----------------------------------------------------
    -- 对点信息
    ----------------------------------------------------

    ioa                 INTEGER,

    master_name         TEXT,

    ----------------------------------------------------
    -- 扩展信息
    ----------------------------------------------------

    remark              TEXT,

    FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE,

    FOREIGN KEY(ied_id)
        REFERENCES ied(id)
        ON DELETE CASCADE
);

--------------------------------------------------------
-- 索引
--------------------------------------------------------

CREATE UNIQUE INDEX IF NOT EXISTS idx_project_name
ON project(name);

CREATE INDEX IF NOT EXISTS idx_communication_project
ON communication_config(project_id);

CREATE INDEX IF NOT EXISTS idx_ied_project
ON ied(project_id);

CREATE INDEX IF NOT EXISTS idx_point_project
ON point(project_id);

CREATE INDEX IF NOT EXISTS idx_point_ied
ON point(ied_id);

CREATE INDEX IF NOT EXISTS idx_point_reference
ON point(reference);

CREATE INDEX IF NOT EXISTS idx_point_ioa
ON point(ioa);

CREATE INDEX IF NOT EXISTS idx_point_type
ON point(point_type);