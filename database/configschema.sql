-- =====================================================
-- PointMatchGuide config.db 目标表结构
-- SQLite v2.0（与 ConfigStore::createTables 完全对齐）
--
-- 运行时由 ConfigStore 自动建表；本文件是 config.db 当前目标结构的权威参考，
-- 并由 Schema 契约测试校验与运行时建表结果的一致性。
-- 本文件不定义或承担历史数据库迁移。
-- =====================================================

PRAGMA foreign_keys = ON;

--------------------------------------------------------
-- 用户表
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS users
(
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    username        TEXT NOT NULL UNIQUE,
    password_hash   TEXT NOT NULL,
    role            TEXT NOT NULL DEFAULT '操作员'
                    CHECK(role IN ('管理员','操作员','只读用户')),
    enable          INTEGER NOT NULL DEFAULT 1,
    must_change_password INTEGER NOT NULL DEFAULT 0,
    last_login_time DATETIME,
    created_at      DATETIME DEFAULT CURRENT_TIMESTAMP
);

--------------------------------------------------------
-- 安全审计日志
--------------------------------------------------------
CREATE TABLE IF NOT EXISTS security_audit_log
(
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id     INTEGER,
    username    TEXT NOT NULL,
    action      TEXT NOT NULL,
    target      TEXT,
    details     TEXT,
    result      TEXT NOT NULL,
    created_at  DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_security_audit_created
ON security_audit_log(created_at, id);
CREATE TRIGGER IF NOT EXISTS security_audit_no_update
BEFORE UPDATE ON security_audit_log
BEGIN SELECT RAISE(ABORT, 'security audit is append-only'); END;
CREATE TRIGGER IF NOT EXISTS security_audit_no_delete
BEFORE DELETE ON security_audit_log
BEGIN SELECT RAISE(ABORT, 'security audit is append-only'); END;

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
