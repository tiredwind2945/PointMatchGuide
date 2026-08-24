#include "validationstore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>

void ValidationStore::createTables()
{
    QSqlQuery query(m_db);
    query.exec(
        "CREATE TABLE IF NOT EXISTS validation_record ("
        "  id           INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id   INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        "  check_type   TEXT    NOT NULL,"
        "  err_count    INTEGER NOT NULL DEFAULT 0,"
        "  warn_count   INTEGER NOT NULL DEFAULT 0,"
        "  info_count   INTEGER NOT NULL DEFAULT 0,"
        "  total_count  INTEGER NOT NULL DEFAULT 0,"
        "  pass_count   INTEGER NOT NULL DEFAULT 0,"
        "  fail_count   INTEGER NOT NULL DEFAULT 0,"
        "  rate         REAL    NOT NULL DEFAULT 0,"
        "  created_at   DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
    query.exec(
        "CREATE INDEX IF NOT EXISTS idx_validation_project"
        " ON validation_record(project_id, id)"
    );
}

int ValidationStore::saveRecord(int projectId, const ValidationRecord &rec)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO validation_record"
        "  (project_id, check_type, err_count, warn_count, info_count,"
        "   total_count, pass_count, fail_count, rate)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(rec.checkType);
    query.addBindValue(rec.errCount);
    query.addBindValue(rec.warnCount);
    query.addBindValue(rec.infoCount);
    query.addBindValue(rec.totalCount);
    query.addBindValue(rec.passCount);
    query.addBindValue(rec.failCount);
    query.addBindValue(rec.rate);
    if (!query.exec()) {
        qWarning() << "Save validation_record failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

ValidationRecord ValidationStore::loadLastRecord(int projectId)
{
    ValidationRecord rec;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id, check_type, err_count, warn_count, info_count,"
        "  total_count, pass_count, fail_count, rate, created_at"
        " FROM validation_record WHERE project_id = ?"
        " ORDER BY id DESC LIMIT 1"
    );
    query.addBindValue(projectId);
    if (query.exec() && query.next()) {
        rec.id = query.value(0).toInt();
        rec.checkType = query.value(1).toString();
        rec.errCount = query.value(2).toInt();
        rec.warnCount = query.value(3).toInt();
        rec.infoCount = query.value(4).toInt();
        rec.totalCount = query.value(5).toInt();
        rec.passCount = query.value(6).toInt();
        rec.failCount = query.value(7).toInt();
        rec.rate = query.value(8).toDouble();
        rec.createdAt = query.value(9).toString();
    }
    return rec;
}

ValidationRecord ValidationStore::loadLastRecord(int projectId, const QString &checkType)
{
    ValidationRecord rec;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id, check_type, err_count, warn_count, info_count,"
        "  total_count, pass_count, fail_count, rate, created_at"
        " FROM validation_record WHERE project_id = ? AND check_type = ?"
        " ORDER BY id DESC LIMIT 1"
    );
    query.addBindValue(projectId);
    query.addBindValue(checkType);
    if (query.exec() && query.next()) {
        rec.id = query.value(0).toInt();
        rec.checkType = query.value(1).toString();
        rec.errCount = query.value(2).toInt();
        rec.warnCount = query.value(3).toInt();
        rec.infoCount = query.value(4).toInt();
        rec.totalCount = query.value(5).toInt();
        rec.passCount = query.value(6).toInt();
        rec.failCount = query.value(7).toInt();
        rec.rate = query.value(8).toDouble();
        rec.createdAt = query.value(9).toString();
    }
    return rec;
}
