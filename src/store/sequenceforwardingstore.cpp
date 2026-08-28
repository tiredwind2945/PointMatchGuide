#include "sequenceforwardingstore.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QVariant>

void SequenceForwardingStore::createTables()
{
    QSqlQuery query(m_db);
    query.exec(
        "CREATE TABLE IF NOT EXISTS sequence_forwarding_config ("
        " project_id INTEGER PRIMARY KEY REFERENCES project(id) ON DELETE CASCADE,"
        " send_interval_ms INTEGER NOT NULL DEFAULT 200 CHECK(send_interval_ms>=0),"
        " yc_value_offset REAL NOT NULL DEFAULT 0,"
        " retry_count INTEGER NOT NULL DEFAULT 0 CHECK(retry_count>=0),"
        " updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP)");
    query.exec(
        "CREATE TABLE IF NOT EXISTS sequence_forwarding_run ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        " point_type INTEGER NOT NULL, state VARCHAR(32) NOT NULL DEFAULT 'RUNNING',"
        " total_count INTEGER NOT NULL, processed_count INTEGER NOT NULL DEFAULT 0,"
        " succeeded_count INTEGER NOT NULL DEFAULT 0, failed_count INTEGER NOT NULL DEFAULT 0,"
        " send_interval_ms INTEGER NOT NULL, yc_value_offset REAL NOT NULL,"
        " retry_count INTEGER NOT NULL DEFAULT 0,"
        " operator_name TEXT,"
        " started_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP, finished_at DATETIME)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_sequence_forwarding_run_project "
               "ON sequence_forwarding_run(project_id, id)");
    query.exec(
        "CREATE TABLE IF NOT EXISTS sequence_forwarding_result ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " run_id INTEGER NOT NULL REFERENCES sequence_forwarding_run(id) ON DELETE CASCADE,"
        " project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        " queue_index INTEGER NOT NULL, mapping_id INTEGER, rcd_point_id INTEGER NOT NULL,"
        " scd_point_id INTEGER NOT NULL, order_index INTEGER NOT NULL, point_no INTEGER,"
        " point_type INTEGER NOT NULL, point_name TEXT, rcd_reference TEXT, scd_reference TEXT,"
        " ied_name TEXT, status VARCHAR(32) NOT NULL, sent_value TEXT, reason TEXT,"
        " finished_at DATETIME, UNIQUE(run_id, queue_index))");
    query.exec(
        "CREATE TABLE IF NOT EXISTS sequence_forwarding_attempt ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " run_id INTEGER NOT NULL REFERENCES sequence_forwarding_run(id) ON DELETE CASCADE,"
        " queue_index INTEGER NOT NULL, rcd_point_id INTEGER NOT NULL,"
        " attempt_no INTEGER NOT NULL, action VARCHAR(16) NOT NULL, value TEXT,"
        " success INTEGER NOT NULL DEFAULT 0, reason TEXT,"
        " started_at DATETIME, finished_at DATETIME NOT NULL)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_sequence_forwarding_attempt_run "
               "ON sequence_forwarding_attempt(run_id, queue_index, attempt_no)");
}

SequenceForwardingConfig SequenceForwardingStore::loadConfig(int projectId) const
{
    SequenceForwardingConfig config;
    if (projectId <= 0)
        return config;
    QSqlQuery query(m_db);
    query.prepare("SELECT send_interval_ms,yc_value_offset,retry_count "
                  "FROM sequence_forwarding_config WHERE project_id=?");
    query.addBindValue(projectId);
    if (!query.exec() || !query.next())
        return config;
    config.sendIntervalMs = query.value(0).toInt();
    config.ycValueOffset = query.value(1).toDouble();
    config.retryCount = query.value(2).toInt();
    return config;
}

bool SequenceForwardingStore::saveConfig(int projectId, const SequenceForwardingConfig &config)
{
    if (projectId <= 0 || config.sendIntervalMs < 0 || config.retryCount < 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_config("
        "project_id,send_interval_ms,yc_value_offset,retry_count,updated_at) "
        "VALUES(?,?,?,?,CURRENT_TIMESTAMP) ON CONFLICT(project_id) DO UPDATE SET "
        "send_interval_ms=excluded.send_interval_ms,"
        "yc_value_offset=excluded.yc_value_offset,retry_count=excluded.retry_count,"
        "updated_at=CURRENT_TIMESTAMP");
    query.addBindValue(projectId);
    query.addBindValue(config.sendIntervalMs);
    query.addBindValue(config.ycValueOffset);
    query.addBindValue(config.retryCount);
    if (!query.exec())
        qWarning() << "Save sequence forwarding config failed:" << query.lastError().text();
    return query.isActive();
}

int SequenceForwardingStore::beginRun(int projectId, int pointType, int totalCount,
                                      const SequenceForwardingConfig &config,
                                      const QString &operatorName)
{
    if (projectId <= 0 || totalCount <= 0 || config.retryCount < 0
        || (pointType != PointType::YX && pointType != PointType::YC))
        return 0;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_run("
        "project_id,point_type,total_count,send_interval_ms,yc_value_offset,retry_count,operator_name) "
        "VALUES(?,?,?,?,?,?,?)");
    query.addBindValue(projectId);
    query.addBindValue(pointType);
    query.addBindValue(totalCount);
    query.addBindValue(config.sendIntervalMs);
    query.addBindValue(config.ycValueOffset);
    query.addBindValue(config.retryCount);
    query.addBindValue(operatorName);
    if (!query.exec()) {
        qWarning() << "Begin sequence forwarding run failed:" << query.lastError().text();
        return 0;
    }
    return query.lastInsertId().toInt();
}

int SequenceForwardingStore::beginRunWithSnapshot(
    int projectId, int pointType, const QVector<SequenceForwardingItem> &items,
    const SequenceForwardingConfig &config, const QString &operatorName)
{
    if (items.isEmpty() || !m_db.transaction())
        return 0;
    const int runId = beginRun(projectId, pointType, items.size(), config, operatorName);
    if (runId <= 0) {
        m_db.rollback();
        return 0;
    }
    for (int index = 0; index < items.size(); ++index) {
        const auto &item = items.at(index);
        SequenceForwardingResultRecord record;
        record.runId = runId;
        record.projectId = projectId;
        record.queueIndex = index + 1;
        record.mappingId = item.mappingId;
        record.rcdPointId = item.rcdPointId;
        record.scdPointId = item.scdPointId;
        record.orderIndex = item.orderIndex;
        record.pointNo = item.pointNo;
        record.pointType = item.pointType;
        record.pointName = item.pointName;
        record.rcdReference = item.rcdReference;
        record.scdReference = item.scdReference;
        record.iedName = item.iedName;
        record.status = QStringLiteral("PENDING");
        if (!saveResult(record)) {
            m_db.rollback();
            return 0;
        }
    }
    if (!m_db.commit()) {
        m_db.rollback();
        return 0;
    }
    return runId;
}

bool SequenceForwardingStore::finishRun(int runId, const QString &state, int processedCount,
                                        int succeededCount, int failedCount)
{
    if (runId <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare("UPDATE sequence_forwarding_run SET state=?,processed_count=?,"
                  "succeeded_count=?,failed_count=?,finished_at=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(state);
    query.addBindValue(processedCount);
    query.addBindValue(succeededCount);
    query.addBindValue(failedCount);
    query.addBindValue(runId);
    return query.exec();
}

bool SequenceForwardingStore::saveResult(const SequenceForwardingResultRecord &result)
{
    if (result.runId <= 0 || result.projectId <= 0 || result.queueIndex <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_result("
        "run_id,project_id,queue_index,mapping_id,rcd_point_id,scd_point_id,order_index,point_no,"
        "point_type,point_name,rcd_reference,scd_reference,ied_name,status,sent_value,reason,finished_at) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(run_id,queue_index) DO UPDATE SET "
        "mapping_id=excluded.mapping_id,rcd_point_id=excluded.rcd_point_id,"
        "scd_point_id=excluded.scd_point_id,order_index=excluded.order_index,"
        "point_no=excluded.point_no,point_type=excluded.point_type,point_name=excluded.point_name,"
        "rcd_reference=excluded.rcd_reference,scd_reference=excluded.scd_reference,"
        "ied_name=excluded.ied_name,status=excluded.status,sent_value=excluded.sent_value,"
        "reason=excluded.reason,finished_at=excluded.finished_at");
    query.addBindValue(result.runId);
    query.addBindValue(result.projectId);
    query.addBindValue(result.queueIndex);
    query.addBindValue(result.mappingId > 0 ? QVariant(result.mappingId) : QVariant());
    query.addBindValue(result.rcdPointId);
    query.addBindValue(result.scdPointId);
    query.addBindValue(result.orderIndex);
    query.addBindValue(result.pointNo);
    query.addBindValue(result.pointType);
    query.addBindValue(result.pointName);
    query.addBindValue(result.rcdReference);
    query.addBindValue(result.scdReference);
    query.addBindValue(result.iedName);
    query.addBindValue(result.status);
    query.addBindValue(result.sentValue);
    query.addBindValue(result.reason);
    query.addBindValue(result.finishedAt.isValid() ? QVariant(result.finishedAt) : QVariant());
    if (!query.exec())
        qWarning() << "Save sequence forwarding result failed:" << query.lastError().text();
    return query.isActive();
}

SequenceForwardingRunRecord SequenceForwardingStore::loadLatestRun(int projectId) const
{
    SequenceForwardingRunRecord run;
    if (projectId <= 0)
        return run;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id,project_id,point_type,state,total_count,processed_count,succeeded_count,failed_count,"
        "send_interval_ms,yc_value_offset,retry_count,"
        "operator_name,started_at,finished_at "
        "FROM sequence_forwarding_run WHERE project_id=? ORDER BY id DESC LIMIT 1");
    query.addBindValue(projectId);
    if (!query.exec() || !query.next())
        return run;
    run.id = query.value(0).toInt();
    run.projectId = query.value(1).toInt();
    run.pointType = query.value(2).toInt();
    run.state = query.value(3).toString();
    run.totalCount = query.value(4).toInt();
    run.processedCount = query.value(5).toInt();
    run.succeededCount = query.value(6).toInt();
    run.failedCount = query.value(7).toInt();
    run.config.sendIntervalMs = query.value(8).toInt();
    run.config.ycValueOffset = query.value(9).toDouble();
    run.config.retryCount = query.value(10).toInt();
    run.operatorName = query.value(11).toString();
    run.startedAt = query.value(12).toDateTime();
    run.finishedAt = query.value(13).toDateTime();
    return run;
}

QVector<SequenceForwardingRunRecord> SequenceForwardingStore::loadRuns(int projectId, int limit) const
{
    QVector<SequenceForwardingRunRecord> runs;
    if (projectId <= 0 || limit <= 0)
        return runs;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id,project_id,point_type,state,total_count,processed_count,succeeded_count,failed_count,"
        "send_interval_ms,yc_value_offset,retry_count,"
        "operator_name,started_at,finished_at FROM sequence_forwarding_run "
        "WHERE project_id=? ORDER BY id DESC LIMIT ?");
    query.addBindValue(projectId);
    query.addBindValue(limit);
    if (!query.exec())
        return runs;
    while (query.next()) {
        SequenceForwardingRunRecord run;
        run.id = query.value(0).toInt();
        run.projectId = query.value(1).toInt();
        run.pointType = query.value(2).toInt();
        run.state = query.value(3).toString();
        run.totalCount = query.value(4).toInt();
        run.processedCount = query.value(5).toInt();
        run.succeededCount = query.value(6).toInt();
        run.failedCount = query.value(7).toInt();
        run.config.sendIntervalMs = query.value(8).toInt();
        run.config.ycValueOffset = query.value(9).toDouble();
        run.config.retryCount = query.value(10).toInt();
        run.operatorName = query.value(11).toString();
        run.startedAt = query.value(12).toDateTime();
        run.finishedAt = query.value(13).toDateTime();
        runs.append(run);
    }
    return runs;
}

bool SequenceForwardingStore::recoverInterruptedRuns(int projectId)
{
    if (projectId <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "UPDATE sequence_forwarding_run SET "
        "state='INTERRUPTED',"
        "processed_count=(SELECT COUNT(*) FROM sequence_forwarding_result r "
        " WHERE r.run_id=sequence_forwarding_run.id AND r.status<>'PENDING'),"
        "succeeded_count=(SELECT COUNT(*) FROM sequence_forwarding_result r "
        " WHERE r.run_id=sequence_forwarding_run.id AND r.status='COMPLETED'),"
        "failed_count=(SELECT COUNT(*) FROM sequence_forwarding_result r "
        " WHERE r.run_id=sequence_forwarding_run.id "
        " AND r.status<>'PENDING' AND r.status<>'COMPLETED'),"
        "finished_at=CURRENT_TIMESTAMP WHERE project_id=? AND state='RUNNING'");
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Recover interrupted sequence forwarding runs failed:" << query.lastError().text();
        return false;
    }
    return true;
}

QVector<SequenceForwardingRunRecord> SequenceForwardingStore::loadLatestRuns(int projectId) const
{
    QVector<SequenceForwardingRunRecord> runs;
    if (projectId <= 0)
        return runs;

    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id,project_id,point_type,state,total_count,processed_count,succeeded_count,failed_count,"
        "send_interval_ms,yc_value_offset,retry_count,"
        "operator_name,started_at,finished_at FROM sequence_forwarding_run "
        "WHERE project_id=? AND point_type IN (?,?) ORDER BY id DESC");
    query.addBindValue(projectId);
    query.addBindValue(PointType::YX);
    query.addBindValue(PointType::YC);
    if (!query.exec())
        return runs;

    QSet<int> loadedTypes;
    while (query.next() && loadedTypes.size() < 2) {
        const int pointType = query.value(2).toInt();
        if (loadedTypes.contains(pointType))
            continue;
        loadedTypes.insert(pointType);
        SequenceForwardingRunRecord run;
        run.id = query.value(0).toInt();
        run.projectId = query.value(1).toInt();
        run.pointType = pointType;
        run.state = query.value(3).toString();
        run.totalCount = query.value(4).toInt();
        run.processedCount = query.value(5).toInt();
        run.succeededCount = query.value(6).toInt();
        run.failedCount = query.value(7).toInt();
        run.config.sendIntervalMs = query.value(8).toInt();
        run.config.ycValueOffset = query.value(9).toDouble();
        run.config.retryCount = query.value(10).toInt();
        run.operatorName = query.value(11).toString();
        run.startedAt = query.value(12).toDateTime();
        run.finishedAt = query.value(13).toDateTime();
        runs.append(run);
    }
    return runs;
}

QVector<SequenceForwardingResultRecord> SequenceForwardingStore::loadResults(int runId) const
{
    QVector<SequenceForwardingResultRecord> results;
    if (runId <= 0)
        return results;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT run_id,project_id,queue_index,mapping_id,rcd_point_id,scd_point_id,order_index,point_no,"
        "point_type,point_name,rcd_reference,scd_reference,ied_name,status,sent_value,reason,finished_at "
        "FROM sequence_forwarding_result WHERE run_id=? ORDER BY queue_index");
    query.addBindValue(runId);
    if (!query.exec())
        return results;
    while (query.next()) {
        SequenceForwardingResultRecord result;
        result.runId = query.value(0).toInt();
        result.projectId = query.value(1).toInt();
        result.queueIndex = query.value(2).toInt();
        result.mappingId = query.value(3).toInt();
        result.rcdPointId = query.value(4).toInt();
        result.scdPointId = query.value(5).toInt();
        result.orderIndex = query.value(6).toInt();
        result.pointNo = query.value(7).toInt();
        result.pointType = query.value(8).toInt();
        result.pointName = query.value(9).toString();
        result.rcdReference = query.value(10).toString();
        result.scdReference = query.value(11).toString();
        result.iedName = query.value(12).toString();
        result.status = query.value(13).toString();
        result.sentValue = query.value(14).toString();
        result.reason = query.value(15).toString();
        result.finishedAt = query.value(16).toDateTime();
        results.append(result);
    }
    return results;
}

bool SequenceForwardingStore::saveAttempt(const SequenceForwardingAttemptRecord &attempt)
{
    if (attempt.runId <= 0 || attempt.queueIndex <= 0 || attempt.attemptNo <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_attempt("
        "run_id,queue_index,rcd_point_id,attempt_no,action,value,success,reason,"
        "started_at,finished_at) VALUES(?,?,?,?,?,?,?,?,?,?)");
    query.addBindValue(attempt.runId);
    query.addBindValue(attempt.queueIndex);
    query.addBindValue(attempt.rcdPointId);
    query.addBindValue(attempt.attemptNo);
    query.addBindValue(attempt.action);
    query.addBindValue(attempt.value);
    query.addBindValue(attempt.success ? 1 : 0);
    query.addBindValue(attempt.reason);
    query.addBindValue(attempt.startedAt);
    query.addBindValue(attempt.finishedAt);
    if (!query.exec())
        qWarning() << "Save sequence forwarding attempt failed:" << query.lastError().text();
    return query.isActive();
}

QVector<SequenceForwardingAttemptRecord> SequenceForwardingStore::loadAttempts(int runId) const
{
    QVector<SequenceForwardingAttemptRecord> attempts;
    if (runId <= 0)
        return attempts;
    QSqlQuery query(m_db);
    query.prepare("SELECT id,run_id,queue_index,rcd_point_id,attempt_no,action,value,success,"
                  "reason,started_at,finished_at FROM sequence_forwarding_attempt "
                  "WHERE run_id=? ORDER BY queue_index,attempt_no");
    query.addBindValue(runId);
    if (!query.exec())
        return attempts;
    while (query.next()) {
        SequenceForwardingAttemptRecord attempt;
        attempt.id = query.value(0).toInt();
        attempt.runId = query.value(1).toInt();
        attempt.queueIndex = query.value(2).toInt();
        attempt.rcdPointId = query.value(3).toInt();
        attempt.attemptNo = query.value(4).toInt();
        attempt.action = query.value(5).toString();
        attempt.value = query.value(6).toString();
        attempt.success = query.value(7).toBool();
        attempt.reason = query.value(8).toString();
        attempt.startedAt = query.value(9).toDateTime();
        attempt.finishedAt = query.value(10).toDateTime();
        attempts.append(attempt);
    }
    return attempts;
}
