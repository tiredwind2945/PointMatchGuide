#include "store/configuration/pointmatchconfigstore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>

void PointMatchConfigStore::createTables()
{
    QSqlQuery query(m_db);
    query.exec(
        "CREATE TABLE IF NOT EXISTS point_match_config ("
        "  project_id INTEGER PRIMARY KEY REFERENCES project(id) ON DELETE CASCADE,"
        "  yc_error_threshold_pct REAL DEFAULT 0.5,"
        "  time_tolerance_sec INTEGER DEFAULT 2,"
        "  require_quality_good INTEGER DEFAULT 1,"
        "  timeout_ms INTEGER DEFAULT 5000,"
        "  retry_count INTEGER DEFAULT 1,"
        "  send_interval_ms INTEGER DEFAULT 200,"
        "  updated_at DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
}

PointMatchConfig PointMatchConfigStore::load(int projectId, QString *error) const
{
    if (error) error->clear();
    PointMatchConfig cfg;   // 默认值兜底
    QSqlQuery query(m_db);
    query.prepare("SELECT yc_error_threshold_pct, time_tolerance_sec, require_quality_good,"
                  " timeout_ms, retry_count, send_interval_ms FROM point_match_config WHERE project_id=?");
    query.addBindValue(projectId);
    if (query.exec() && query.next()) {
        cfg.ycErrorThresholdPct = query.value(0).toDouble();
        cfg.timeToleranceSec    = query.value(1).toInt();
        cfg.requireQualityGood  = query.value(2).toInt() != 0;
        cfg.timeoutMs           = query.value(3).toInt();
        cfg.retryCount          = query.value(4).toInt();
        cfg.sendIntervalMs      = query.value(5).toInt();
    }
    if (error && query.lastError().isValid()) *error = query.lastError().text();
    return cfg;
}

bool PointMatchConfigStore::save(int projectId, const PointMatchConfig &cfg)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT OR REPLACE INTO point_match_config"
        " (project_id, yc_error_threshold_pct, time_tolerance_sec, require_quality_good,"
        "  timeout_ms, retry_count, send_interval_ms, updated_at)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)");
    query.addBindValue(projectId);
    query.addBindValue(cfg.ycErrorThresholdPct);
    query.addBindValue(cfg.timeToleranceSec);
    query.addBindValue(cfg.requireQualityGood ? 1 : 0);
    query.addBindValue(cfg.timeoutMs);
    query.addBindValue(cfg.retryCount);
    query.addBindValue(cfg.sendIntervalMs);
    if (!query.exec()) {
        qWarning() << "Save point_match_config failed:" << query.lastError().text();
        return false;
    }
    return true;
}
