-- =====================================================
-- PointMatchTool Database
-- SQLite v1.0
-- =====================================================

PRAGMA foreign_keys =ON;

--------------------------------------------------------
-- 工程表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    -- 工程名称
    name                TEXT NOT NULL,

    -- 变电站名称
    station_name        TEXT NOT NULL,

    -- 电压等级
    voltage_level       TEXT,

    -- 厂家
    manufacturer        TEXT,

    -- 工程描述
    description         TEXT,

    ----------------------------------------------------
    -- 工程文件
    ----------------------------------------------------

    -- SCD文件
    scd_path            TEXT,

    -- RCD文件
    rcd_path            TEXT,

    -- CIME文件
    cime_path           TEXT,

    -- 主站点表
    point_table_path    TEXT,

    ----------------------------------------------------
    -- 创建时间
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
    -- A网口（模拟主站）
    ----------------------------------------------------

    up_protocol         INTEGER DEFAULT 1,

    up_local_ip         TEXT,

    up_local_port       INTEGER,

    up_remote_ip        TEXT,

    up_remote_port      INTEGER,

    ----------------------------------------------------
    -- B网口（模拟保护测控）
    ----------------------------------------------------

    down_protocol       INTEGER DEFAULT 2,

    down_local_ip       TEXT,

    down_local_port     INTEGER,

    down_remote_ip      TEXT,

    down_remote_port    INTEGER,

    ----------------------------------------------------
    -- C网口（监控后台）
    ----------------------------------------------------

    monitor_ip          TEXT,

    ----------------------------------------------------
    -- 更新时间
    ----------------------------------------------------

    update_time         DATETIME DEFAULT CURRENT_TIMESTAMP,

    FOREIGN KEY(project_id)
        REFERENCES project(id)
        ON DELETE CASCADE
);

--------------------------------------------------------
-- 索引
--------------------------------------------------------

CREATE INDEX IF NOT EXISTS idx_project_name
ON project(name);

CREATE INDEX IF NOT EXISTS idx_project_station
ON project(station_name);

CREATE INDEX IF NOT EXISTS idx_comm_project
ON communication_config(project_id);