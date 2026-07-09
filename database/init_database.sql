-- =====================================================
-- PointMatchTool Database
-- SQLite v1.0
-- 完全遵循新架构设计，不保留旧表/旧字段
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

    -- 工程名称（唯一）
    name                TEXT NOT NULL UNIQUE,

    -- 变电站名称
    station_name        TEXT NOT NULL,

    -- 电压等级（如：500kV、220kV）
    voltage_level       TEXT,

    -- 厂商（从各 IED 的 manufacturer 合并去重后写入）
    manufacturer        TEXT,

    -- 工程描述
    description         TEXT,

    -- 当前工程版本（不是SCD版本）
    version             TEXT DEFAULT '1.0',

    create_time         DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,

    update_time         DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 工程文件
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project_file
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    ----------------------------------------------------
    -- 所属工程
    ----------------------------------------------------
    project_id          INTEGER NOT NULL,

    ----------------------------------------------------
    -- 文件类型
    --
    -- 1 SCD
    -- 2 RCD
    -- 3 CIME
    -- 4 主站点表
    -- 5 告警文件
    -- 6 测试报告
    ----------------------------------------------------
    file_type           INTEGER NOT NULL,

    ----------------------------------------------------
    -- 文件版本
    ----------------------------------------------------
    version             TEXT NOT NULL,

    ----------------------------------------------------
    -- 文件信息
    ----------------------------------------------------
    file_name           TEXT NOT NULL,

    file_path           TEXT NOT NULL,

    md5                 TEXT,

    file_size           INTEGER,

    ----------------------------------------------------
    -- 是否当前版本
    ----------------------------------------------------
    is_current          INTEGER NOT NULL DEFAULT 1
                            CHECK(is_current IN (0,1)),

    remark              TEXT,

    create_time         DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,

    ----------------------------------------------------
    -- 外键
    ----------------------------------------------------
    ----------------------------------------------------
    -- 同一工程下，相同文件类型和版本不能重复
    ----------------------------------------------------
    UNIQUE(project_id, file_type, version),

    ----------------------------------------------------
    -- 外键
    ----------------------------------------------------
    CONSTRAINT fk_project_file_project
        FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE
        ON UPDATE CASCADE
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

CREATE INDEX IF NOT EXISTS idx_project_file_project
ON project_file(project_id);

CREATE INDEX IF NOT EXISTS idx_project_file_type
ON project_file(project_id, file_type);

CREATE INDEX IF NOT EXISTS idx_point_type
ON point(point_type);