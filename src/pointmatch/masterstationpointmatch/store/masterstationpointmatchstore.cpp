#include "masterstationpointmatchstore.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>

namespace {
QDateTime utcDateTime(const QVariant &value)
{
    // SQLite CURRENT_TIMESTAMP stores UTC without an explicit offset.
    return QDateTime::fromString(value.toString() + QLatin1Char('Z'), Qt::ISODate);
}
}

void MasterStationPointMatchStore::createTables()
{
    QSqlQuery query(m_db);
    query.exec(
        "CREATE TABLE IF NOT EXISTS master_station_child_binding ("
        " master_point_id INTEGER PRIMARY KEY REFERENCES master_point(id) ON DELETE CASCADE,"
        " project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        " rcd_merged_member_id INTEGER NOT NULL REFERENCES rcd_merged_member(id) ON DELETE CASCADE)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_station_child_binding_project "
               "ON master_station_child_binding(project_id)");
    query.exec(
        "CREATE TABLE IF NOT EXISTS master_station_point_match_run ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT, project_id INTEGER NOT NULL,"
        " started_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        " finished_at DATETIME, state VARCHAR(32) NOT NULL DEFAULT 'RUNNING',"
        " FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_station_run_project "
               "ON master_station_point_match_run(project_id, started_at)");
    query.exec(
        "CREATE TABLE IF NOT EXISTS master_station_point_match_result ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL,"
        " project_id INTEGER NOT NULL, sequence INTEGER NOT NULL, mapping_id INTEGER,"
        " master_point_id INTEGER, child_member_id INTEGER,"
        " ioa INTEGER NOT NULL, point_type INTEGER NOT NULL, point_name TEXT,"
        " ied_name TEXT, reference TEXT, received_value TEXT, converted_value TEXT,"
        " quality INTEGER NOT NULL DEFAULT 0, point_timestamp DATETIME,"
        " status VARCHAR(32) NOT NULL, reason TEXT,"
        " created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        " FOREIGN KEY(run_id) REFERENCES master_station_point_match_run(id) ON DELETE CASCADE,"
        " FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE)");
    query.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_master_station_result_sequence "
               "ON master_station_point_match_result(run_id, sequence)");
}

QHash<int, int> MasterStationPointMatchStore::loadChildBindings(int projectId, QString *error) const
{
    QHash<int, int> bindings;
    QSqlQuery query(m_db);
    query.prepare("SELECT master_point_id,rcd_merged_member_id "
                  "FROM master_station_child_binding WHERE project_id=?");
    query.addBindValue(projectId);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return bindings;
    }
    while (query.next())
        bindings.insert(query.value(0).toInt(), query.value(1).toInt());
    return bindings;
}

bool MasterStationPointMatchStore::selectChild(int projectId, int masterPointId, int memberId)
{
    if (projectId <= 0 || masterPointId <= 0 || memberId < 0)
        return false;
    if (memberId == 0) {
        QSqlQuery remove(m_db);
        remove.prepare("DELETE FROM master_station_child_binding WHERE project_id=? AND master_point_id=?");
        remove.addBindValue(projectId);
        remove.addBindValue(masterPointId);
        return remove.exec();
    }
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO master_station_child_binding"
                  "(master_point_id,project_id,rcd_merged_member_id) "
                  "SELECT mp.id,mp.project_id,mm.id FROM master_point mp,rcd_merged_member mm "
                  "WHERE mp.id=? AND mp.project_id=? AND mm.id=? AND mm.project_id=mp.project_id "
                  "AND (NOT EXISTS (SELECT 1 FROM point_mapping pm WHERE pm.master_point_id=mp.id) "
                  "OR EXISTS (SELECT 1 FROM point_mapping pm WHERE pm.master_point_id=mp.id "
                  "AND pm.rcd_point_id=mm.rcd_point_id)) "
                  "ON CONFLICT(master_point_id) DO UPDATE SET "
                  "rcd_merged_member_id=excluded.rcd_merged_member_id");
    query.addBindValue(masterPointId);
    query.addBindValue(projectId);
    query.addBindValue(memberId);
    return query.exec() && query.numRowsAffected() == 1;
}

int MasterStationPointMatchStore::beginRun(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO master_station_point_match_run(project_id) VALUES(?)");
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Begin master-station point match run failed:" << query.lastError().text();
        return 0;
    }
    return query.lastInsertId().toInt();
}

bool MasterStationPointMatchStore::finishRun(int runId, const QString &state)
{
    if (runId <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare("UPDATE master_station_point_match_run SET state=?, finished_at=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(state);
    query.addBindValue(runId);
    return query.exec();
}

bool MasterStationPointMatchStore::saveResult(int runId, int projectId,
                                       const MasterStationPointMatchResult &result)
{
    if (runId <= 0 || projectId <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO master_station_point_match_result("
        "run_id,project_id,sequence,mapping_id,master_point_id,child_member_id,"
        "ioa,point_type,point_name,ied_name,reference,"
        "received_value,converted_value,quality,point_timestamp,status,reason) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    query.addBindValue(runId);
    query.addBindValue(projectId);
    query.addBindValue(static_cast<qulonglong>(result.sequence));
    query.addBindValue(result.mappingId > 0 ? QVariant(result.mappingId) : QVariant());
    query.addBindValue(result.masterPointId > 0 ? QVariant(result.masterPointId) : QVariant());
    query.addBindValue(result.childMemberId > 0 ? QVariant(result.childMemberId) : QVariant());
    query.addBindValue(result.ioa);
    query.addBindValue(result.pointType);
    query.addBindValue(result.pointName);
    query.addBindValue(result.iedName);
    query.addBindValue(result.reference);
    query.addBindValue(result.receivedValue);
    query.addBindValue(result.convertedValue);
    query.addBindValue(result.quality);
    query.addBindValue(result.timestamp);
    query.addBindValue(result.status);
    query.addBindValue(result.reason);
    if (!query.exec())
        qWarning() << "Save master-station point match result failed:" << query.lastError().text();
    return query.isActive();
}

MasterStationPointMatchRunRecord MasterStationPointMatchStore::loadLatestRun(int projectId, QString *error) const
{
    MasterStationPointMatchRunRecord run;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id,project_id,started_at,finished_at,state "
        "FROM master_station_point_match_run WHERE project_id=? ORDER BY id DESC LIMIT 1");
    query.addBindValue(projectId);
    if (!query.exec()) { if(error) *error=query.lastError().text(); return run; }
    if (!query.next())
        return run;
    run.id = query.value(0).toInt();
    run.projectId = query.value(1).toInt();
    run.startedAt = utcDateTime(query.value(2));
    run.finishedAt = utcDateTime(query.value(3));
    run.state = query.value(4).toString();
    return run;
}

QVector<MasterStationPointMatchResult> MasterStationPointMatchStore::loadLatestResults(int projectId, QString *error) const
{
    QVector<MasterStationPointMatchResult> results;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT sequence,mapping_id,master_point_id,child_member_id,ioa,point_type,point_name,ied_name,reference,"
        "received_value,converted_value,quality,point_timestamp,status,reason "
        "FROM master_station_point_match_result WHERE run_id=("
        " SELECT MAX(id) FROM master_station_point_match_run WHERE project_id=?) ORDER BY sequence");
    query.addBindValue(projectId);
    if (!query.exec()) { if(error) *error=query.lastError().text(); }
    if (!query.isActive())
        return results;
    while (query.next()) {
        MasterStationPointMatchResult result;
        result.sequence = query.value(0).toULongLong();
        result.mappingId = query.value(1).toInt();
        result.masterPointId = query.value(2).toInt();
        result.childMemberId = query.value(3).toInt();
        result.ioa = query.value(4).toUInt();
        result.pointType = query.value(5).toInt();
        result.pointName = query.value(6).toString();
        result.iedName = query.value(7).toString();
        result.reference = query.value(8).toString();
        result.receivedValue = query.value(9).toString();
        result.convertedValue = query.value(10).toString();
        result.quality = static_cast<quint8>(query.value(11).toUInt());
        result.timestamp = query.value(12).toDateTime();
        result.status = query.value(13).toString();
        result.reason = query.value(14).toString();
        results.append(result);
    }
    return results;
}

bool MasterStationPointMatchStore::recoverInterruptedRuns(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE master_station_point_match_run SET state='INTERRUPTED',finished_at=CURRENT_TIMESTAMP WHERE project_id=? AND state='RUNNING'");
    query.addBindValue(projectId);return query.exec();
}
