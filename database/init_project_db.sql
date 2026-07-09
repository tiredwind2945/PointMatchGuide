-- =====================================================
-- PointMatchTool Project Database
-- 每个工程独立的 project.db
-- =====================================================

PRAGMA foreign_keys = ON;

--------------------------------------------------------
-- 通信配置
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS communication_config
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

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

    update_time         DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 工程文件（导入的文件拷贝到工程目录后的记录）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS project_file
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    -- 文件类型：1 SCD / 2 RCD / 3 CIME / 4 主站点表 / 5 告警文件 / 6 测试报告
    file_type           INTEGER NOT NULL,

    -- 文件版本
    version             TEXT NOT NULL,

    -- 文件信息（相对工程目录的路径）
    file_name           TEXT NOT NULL,
    file_path           TEXT NOT NULL,

    md5                 TEXT,
    file_size           INTEGER,

    -- 是否当前版本
    is_current          INTEGER NOT NULL DEFAULT 1
                            CHECK(is_current IN (0,1)),

    remark              TEXT,
    create_time         DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,

    -- 同一文件类型和版本不能重复
    UNIQUE(file_type, version)
);

--------------------------------------------------------
-- IED设备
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
-- 点表（统一点模型）
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS point
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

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

    FOREIGN KEY(ied_id)
        REFERENCES ied(id)
        ON DELETE CASCADE
);

--------------------------------------------------------
-- 索引
--------------------------------------------------------

CREATE INDEX IF NOT EXISTS idx_point_ied
ON point(ied_id);

CREATE INDEX IF NOT EXISTS idx_point_reference
ON point(reference);

CREATE INDEX IF NOT EXISTS idx_point_ioa
ON point(ioa);

CREATE INDEX IF NOT EXISTS idx_point_type
ON point(point_type);
