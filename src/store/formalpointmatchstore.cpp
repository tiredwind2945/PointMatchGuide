#include "formalpointmatchstore.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>

void FormalPointMatchStore::createTables()
{
    QSqlQuery query(m_db);
    query.exec(
        "CREATE TABLE IF NOT EXISTS formal_point_match_run ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT, project_id INTEGER NOT NULL,"
        " started_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        " finished_at DATETIME, state VARCHAR(32) NOT NULL DEFAULT 'RUNNING',"
        " FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_formal_run_project "
               "ON formal_point_match_run(project_id, started_at)");
    query.exec(
        "CREATE TABLE IF NOT EXISTS formal_point_match_result ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL,"
        " project_id INTEGER NOT NULL, sequence INTEGER NOT NULL, mapping_id INTEGER,"
        " ioa INTEGER NOT NULL, point_type INTEGER NOT NULL, point_name TEXT,"
        " ied_name TEXT, reference TEXT, received_value TEXT, converted_value TEXT,"
        " quality INTEGER NOT NULL DEFAULT 0, point_timestamp DATETIME,"
        " status VARCHAR(32) NOT NULL, reason TEXT,"
        " created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        " FOREIGN KEY(run_id) REFERENCES formal_point_match_run(id) ON DELETE CASCADE,"
        " FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE)");
    query.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_formal_result_sequence "
               "ON formal_point_match_result(run_id, sequence)");
}

int FormalPointMatchStore::beginRun(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO formal_point_match_run(project_id) VALUES(?)");
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Begin formal point match run failed:" << query.lastError().text();
        return 0;
    }
    return query.lastInsertId().toInt();
}

bool FormalPointMatchStore::finishRun(int runId, const QString &state)
{
    if (runId <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare("UPDATE formal_point_match_run SET state=?, finished_at=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(state);
    query.addBindValue(runId);
    return query.exec();
}

bool FormalPointMatchStore::saveResult(int runId, int projectId,
                                       const FormalPointMatchResult &result)
{
    if (runId <= 0 || projectId <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO formal_point_match_result("
        "run_id,project_id,sequence,mapping_id,ioa,point_type,point_name,ied_name,reference,"
        "received_value,converted_value,quality,point_timestamp,status,reason) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    query.addBindValue(runId);
    query.addBindValue(projectId);
    query.addBindValue(static_cast<qulonglong>(result.sequence));
    query.addBindValue(result.mappingId > 0 ? QVariant(result.mappingId) : QVariant());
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
        qWarning() << "Save formal point match result failed:" << query.lastError().text();
    return query.isActive();
}

FormalPointMatchRunRecord FormalPointMatchStore::loadLatestRun(int projectId) const
{
    FormalPointMatchRunRecord run;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id,project_id,started_at,finished_at,state "
        "FROM formal_point_match_run WHERE project_id=? ORDER BY id DESC LIMIT 1");
    query.addBindValue(projectId);
    if (!query.exec() || !query.next())
        return run;
    run.id = query.value(0).toInt();
    run.projectId = query.value(1).toInt();
    run.startedAt = query.value(2).toDateTime();
    run.finishedAt = query.value(3).toDateTime();
    run.state = query.value(4).toString();
    return run;
}

QVector<FormalPointMatchResult> FormalPointMatchStore::loadLatestResults(int projectId) const
{
    QVector<FormalPointMatchResult> results;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT sequence,mapping_id,ioa,point_type,point_name,ied_name,reference,"
        "received_value,converted_value,quality,point_timestamp,status,reason "
        "FROM formal_point_match_result WHERE run_id=("
        " SELECT MAX(id) FROM formal_point_match_run WHERE project_id=?) ORDER BY sequence");
    query.addBindValue(projectId);
    if (!query.exec())
        return results;
    while (query.next()) {
        FormalPointMatchResult result;
        result.sequence = query.value(0).toULongLong();
        result.mappingId = query.value(1).toInt();
        result.ioa = query.value(2).toUInt();
        result.pointType = query.value(3).toInt();
        result.pointName = query.value(4).toString();
        result.iedName = query.value(5).toString();
        result.reference = query.value(6).toString();
        result.receivedValue = query.value(7).toString();
        result.convertedValue = query.value(8).toString();
        result.quality = static_cast<quint8>(query.value(9).toUInt());
        result.timestamp = query.value(10).toDateTime();
        result.status = query.value(11).toString();
        result.reason = query.value(12).toString();
        results.append(result);
    }
    return results;
}
