-- =====================================================
-- PointMatchTool Config Database
-- 软件配置数据库（~/.config/PointMatchTool/config.db）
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
-- 最近打开的工程
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS recent_projects
(
    id                  INTEGER PRIMARY KEY AUTOINCREMENT,

    name                TEXT NOT NULL,
    path                TEXT NOT NULL UNIQUE,
    station_name        TEXT,
    last_open_time      DATETIME DEFAULT CURRENT_TIMESTAMP
);
