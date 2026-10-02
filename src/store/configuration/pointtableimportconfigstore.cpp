#include "store/configuration/pointtableimportconfigstore.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>

void PointTableImportConfigStore::createTables()
{
    QSqlQuery query(m_db);
    if (!query.exec(
            "CREATE TABLE IF NOT EXISTS point_table_import_config ("
            " project_id INTEGER NOT NULL,"
            " file_type INTEGER NOT NULL,"
            " yx_offset INTEGER NOT NULL DEFAULT 0,"
            " yc_offset INTEGER NOT NULL DEFAULT 0,"
            " yk_offset INTEGER NOT NULL DEFAULT 0,"
            " yt_offset INTEGER NOT NULL DEFAULT 0,"
            " updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            " PRIMARY KEY(project_id, file_type),"
            " FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE"
            ")")) {
        qWarning() << "Create point_table_import_config failed:" << query.lastError().text();
    }
}

PointTableImportConfig PointTableImportConfigStore::load(int projectId, int fileType, QString *error) const
{
    PointTableImportConfig config;
    config.fileType = fileType;
    QSqlQuery query(m_db);
    query.prepare("SELECT yx_offset, yc_offset, yk_offset, yt_offset "
                  "FROM point_table_import_config WHERE project_id=? AND file_type=?");
    query.addBindValue(projectId);
    query.addBindValue(fileType);
    if (!query.exec()) { if(error) *error=query.lastError().text(); return config; }
    if (query.next()) {
        config.yxOffset = query.value(0).toInt();
        config.ycOffset = query.value(1).toInt();
        config.ykOffset = query.value(2).toInt();
        config.ytOffset = query.value(3).toInt();
    }
    return config;
}

bool PointTableImportConfigStore::save(int projectId, const PointTableImportConfig &config)
{
    if (projectId <= 0 || config.fileType <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO point_table_import_config "
        "(project_id, file_type, yx_offset, yc_offset, yk_offset, yt_offset, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP) "
        "ON CONFLICT(project_id, file_type) DO UPDATE SET "
        "yx_offset=excluded.yx_offset, yc_offset=excluded.yc_offset, "
        "yk_offset=excluded.yk_offset, yt_offset=excluded.yt_offset, "
        "updated_at=CURRENT_TIMESTAMP");
    query.addBindValue(projectId);
    query.addBindValue(config.fileType);
    query.addBindValue(config.yxOffset);
    query.addBindValue(config.ycOffset);
    query.addBindValue(config.ykOffset);
    query.addBindValue(config.ytOffset);
    if (!query.exec()) {
        qWarning() << "Save point table import config failed:" << query.lastError().text();
        return false;
    }
    return true;
}
