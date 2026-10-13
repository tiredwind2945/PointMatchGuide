#include "projectdata/pointtypes.h"
#include "sequenceforwardingstore.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"

#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include "store/metadata/storeschema.h"

namespace {

/// 将查询中的运行摘要还原为领域对象，确保各报告入口读取相同的参数快照。
void readRunRecord(const QSqlQuery &query, SequenceForwardingRunRecord &run)
{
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
    run.transferMode = sequenceForwardingTransferModeFromCode(query.value(11).toString());
    // 运行记录固化了当次任务的全局转发方式，用于报告还原执行参数。
    run.config.transferMode = run.transferMode;
    run.operatorName = query.value(12).toString();
    run.startedAt = query.value(13).toDateTime();
    run.finishedAt = query.value(14).toDateTime();
}

/// 手动运行在任务创建时即持久化设置值，停止前也能从报告查看原始发送计划。
QString pendingManualSentValue(const SequenceForwardingItem &item,
                               const SequenceForwardingConfig &config)
{
    if (config.transferMode != SequenceForwardingTransferMode::Manual
        || !item.testValue.isValid()) {
        return {};
    }
    if (item.pointType == PointType::YX && item.testValue.type() == QVariant::Bool)
        return item.testValue.toBool() ? QStringLiteral("合") : QStringLiteral("分");
    bool ok = false;
    const double value = item.testValue.toDouble(&ok);
    return ok ? SequenceForwardingPolicy::formatYcValue(value) : QString();
}


const QMap<QString,QString>& sequenceTables()
{
    static const QMap<QString,QString> tables{{"sequence_forwarding_config",R"SQL(CREATE TABLE IF NOT EXISTS sequence_forwarding_config ( project_id INTEGER PRIMARY KEY REFERENCES project(id) ON DELETE CASCADE, send_interval_ms INTEGER NOT NULL DEFAULT 200 CHECK(send_interval_ms>=0), yc_value_offset REAL NOT NULL DEFAULT 0.1, retry_count INTEGER NOT NULL DEFAULT 0 CHECK(retry_count>=0), transfer_mode VARCHAR(16) NOT NULL DEFAULT 'MANUAL' CHECK(transfer_mode IN ('MANUAL','AUTOMATIC')), updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP))SQL"},
{"sequence_forwarding_run",R"SQL(CREATE TABLE IF NOT EXISTS sequence_forwarding_run ( id INTEGER PRIMARY KEY AUTOINCREMENT, project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE, point_type INTEGER NOT NULL, state VARCHAR(32) NOT NULL DEFAULT 'RUNNING', total_count INTEGER NOT NULL, processed_count INTEGER NOT NULL DEFAULT 0, succeeded_count INTEGER NOT NULL DEFAULT 0, failed_count INTEGER NOT NULL DEFAULT 0, send_interval_ms INTEGER NOT NULL, yc_value_offset REAL NOT NULL, retry_count INTEGER NOT NULL DEFAULT 0, transfer_mode VARCHAR(16) NOT NULL DEFAULT 'MANUAL' CHECK(transfer_mode IN ('MANUAL','AUTOMATIC')), operator_name TEXT, started_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP, finished_at DATETIME))SQL"},
{"sequence_forwarding_result",R"SQL(CREATE TABLE IF NOT EXISTS sequence_forwarding_result ( id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES sequence_forwarding_run(id) ON DELETE CASCADE, project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE, queue_index INTEGER NOT NULL, mapping_id INTEGER, rcd_point_id INTEGER NOT NULL, scd_point_id INTEGER NOT NULL, order_index INTEGER NOT NULL, point_no INTEGER, point_type INTEGER NOT NULL, point_name TEXT, rcd_reference TEXT, scd_reference TEXT, ied_name TEXT, status VARCHAR(32) NOT NULL, sent_value TEXT, reason TEXT, finished_at DATETIME, UNIQUE(run_id, queue_index)))SQL"},
{"sequence_forwarding_attempt",R"SQL(CREATE TABLE IF NOT EXISTS sequence_forwarding_attempt ( id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL REFERENCES sequence_forwarding_run(id) ON DELETE CASCADE, queue_index INTEGER NOT NULL, rcd_point_id INTEGER NOT NULL, attempt_no INTEGER NOT NULL, action VARCHAR(16) NOT NULL, value TEXT, success INTEGER NOT NULL DEFAULT 0, reason TEXT, started_at DATETIME, finished_at DATETIME NOT NULL))SQL"}};return tables;
}
const QMap<QString,QString>& sequenceTriggers()
{
    static const QMap<QString,QString> triggers{{"sequence_forwarding_attempt_no_update",R"SQL(CREATE TRIGGER sequence_forwarding_attempt_no_update BEFORE UPDATE ON sequence_forwarding_attempt BEGIN SELECT RAISE(ABORT,'sequence attempts are append-only'); END)SQL"},
{"sequence_forwarding_attempt_no_delete",R"SQL(CREATE TRIGGER sequence_forwarding_attempt_no_delete BEFORE DELETE ON sequence_forwarding_attempt BEGIN SELECT RAISE(ABORT,'sequence attempts are append-only'); END)SQL"},
{"sequence_forwarding_run_basis_immutable",R"SQL(CREATE TRIGGER sequence_forwarding_run_basis_immutable BEFORE UPDATE OF id,project_id,point_type,total_count,send_interval_ms,yc_value_offset,retry_count,transfer_mode,operator_name,started_at ON sequence_forwarding_run BEGIN SELECT RAISE(ABORT,'sequence run basis is immutable'); END)SQL"},
{"sequence_forwarding_run_audit_no_delete",R"SQL(CREATE TRIGGER sequence_forwarding_run_audit_no_delete BEFORE DELETE ON sequence_forwarding_run WHEN EXISTS(SELECT 1 FROM sequence_forwarding_attempt WHERE run_id=OLD.id) BEGIN SELECT RAISE(ABORT,'sequence runs with attempts cannot be deleted'); END)SQL"}};return triggers;
}
}  // namespace

bool SequenceForwardingStore::validateSchema(const QSqlDatabase &db,QString *error)
{
    return StoreSchema::validateTables(db,sequenceTables(),false,error)
        && StoreSchema::validateTriggers(db,sequenceTriggers(),error);
}
bool SequenceForwardingStore::createTables(QString *error)
{
    if(!StoreSchema::validateTables(m_db,sequenceTables(),true,error))return false;
    QSqlQuery query(m_db);
    for(const auto &statement:sequenceTables())if(!StoreSchema::execute(query,statement,error))return false;
    if(!StoreSchema::execute(query,R"SQL(CREATE INDEX IF NOT EXISTS idx_sequence_forwarding_run_project ON sequence_forwarding_run(project_id, id))SQL",error))return false;
    if(!StoreSchema::execute(query,R"SQL(CREATE INDEX IF NOT EXISTS idx_sequence_forwarding_attempt_run ON sequence_forwarding_attempt(run_id, queue_index, attempt_no))SQL",error))return false;
    for(auto statement:sequenceTriggers()){statement.replace("CREATE TRIGGER ","CREATE TRIGGER IF NOT EXISTS ");if(!StoreSchema::execute(query,statement,error))return false;}
    return validateSchema(m_db,error);
}

SequenceForwardingConfig SequenceForwardingStore::loadConfig(int projectId, QString *error) const
{
    if(!validateSchema(m_db,error))return {};
    SequenceForwardingConfig config;
    if (projectId <= 0)
        return config;
    QSqlQuery query(m_db);
    query.prepare("SELECT send_interval_ms,yc_value_offset,retry_count,transfer_mode "
                  "FROM sequence_forwarding_config WHERE project_id=?");
    query.addBindValue(projectId);
    if (!query.exec()) { if(error) *error=query.lastError().text(); return config; }
    if (!query.next())
        return config;
    config.sendIntervalMs = query.value(0).toInt();
    config.ycValueOffset = query.value(1).toDouble();
    config.retryCount = query.value(2).toInt();
    config.transferMode = sequenceForwardingTransferModeFromCode(query.value(3).toString());
    return config;
}

bool SequenceForwardingStore::saveConfig(int projectId, const SequenceForwardingConfig &config)
{
    if(!validateSchema(m_db))return false;
    if (projectId <= 0 || config.sendIntervalMs < 0 || config.retryCount < 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_config("
        "project_id,send_interval_ms,yc_value_offset,retry_count,transfer_mode,updated_at) "
        "VALUES(?,?,?,?,?,CURRENT_TIMESTAMP) ON CONFLICT(project_id) DO UPDATE SET "
        "send_interval_ms=excluded.send_interval_ms,"
        "yc_value_offset=excluded.yc_value_offset,retry_count=excluded.retry_count,"
        "transfer_mode=excluded.transfer_mode,"
        "updated_at=CURRENT_TIMESTAMP");
    query.addBindValue(projectId);
    query.addBindValue(config.sendIntervalMs);
    query.addBindValue(config.ycValueOffset);
    query.addBindValue(config.retryCount);
    query.addBindValue(sequenceForwardingTransferModeCode(config.transferMode));
    if (!query.exec())
        qWarning() << "Save sequence forwarding config failed:" << query.lastError().text();
    return query.isActive();
}

int SequenceForwardingStore::beginRun(int projectId, int pointType, int totalCount,
                                      const SequenceForwardingConfig &config,
                                      const QString &operatorName)
{
    if(!validateSchema(m_db))return false;
    const bool supportedType = pointType == PointType::YX || pointType == PointType::YC
        || (pointType == PointType::Unknown
            && config.transferMode == SequenceForwardingTransferMode::Manual);
    if (projectId <= 0 || totalCount <= 0 || config.retryCount < 0
        || !supportedType)
        return 0;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_run("
        "project_id,point_type,total_count,send_interval_ms,yc_value_offset,retry_count,transfer_mode,operator_name) "
        "VALUES(?,?,?,?,?,?,?,?)");
    query.addBindValue(projectId);
    query.addBindValue(pointType);
    query.addBindValue(totalCount);
    query.addBindValue(config.sendIntervalMs);
    query.addBindValue(config.ycValueOffset);
    query.addBindValue(config.retryCount);
    query.addBindValue(sequenceForwardingTransferModeCode(config.transferMode));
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
        record.sentValue = pendingManualSentValue(item, config);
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

bool SequenceForwardingStore::markPointStarted(int runId, int queueIndex)
{
    if(!validateSchema(m_db))return false;
    QSqlQuery query(m_db);
    query.prepare("UPDATE sequence_forwarding_result SET status='IN_PROGRESS',sent_value=NULL,"
                  "reason=NULL,finished_at=NULL WHERE run_id=? AND queue_index=? AND ("
                  "status='PENDING' OR (status IN ('COMPLETED','FAILED','PARTIAL','UNKNOWN') "
                  "AND EXISTS(SELECT 1 FROM sequence_forwarding_run r WHERE r.id=? "
                  "AND r.state='RUNNING' AND r.transfer_mode='MANUAL')))");
    query.addBindValue(runId);
    query.addBindValue(queueIndex);
    query.addBindValue(runId);
    return query.exec() && query.numRowsAffected() == 1;
}

bool SequenceForwardingStore::finishRun(int runId, const QString &state, int processedCount,
                                        int succeededCount, int failedCount)
{
    if(!validateSchema(m_db))return false;
    Q_UNUSED(processedCount)
    Q_UNUSED(succeededCount)
    Q_UNUSED(failedCount)
    if (runId <= 0 || !m_db.transaction())
        return false;
    // 结果写入失败或异常退出时，保守收口在途点；不得用 Engine 内存计数替代审计明细。
    QSqlQuery query(m_db);
    query.prepare("UPDATE sequence_forwarding_result SET status='UNKNOWN',"
                  "reason='写入已派发，但最终结果未可靠保存；请核对实际模型状态',"
                  "finished_at=CURRENT_TIMESTAMP WHERE run_id=? AND status='IN_PROGRESS'");
    query.addBindValue(runId);
    if (!query.exec()) {
        m_db.rollback();
        return false;
    }
    query.prepare("UPDATE sequence_forwarding_run SET state=?,"
        "processed_count=(SELECT COUNT(*) FROM sequence_forwarding_result WHERE run_id=? AND status<>'PENDING'),"
        "succeeded_count=(SELECT COUNT(*) FROM sequence_forwarding_result WHERE run_id=? AND status='COMPLETED'),"
        "failed_count=(SELECT COUNT(*) FROM sequence_forwarding_result WHERE run_id=? AND status NOT IN ('PENDING','COMPLETED')),"
        "finished_at=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(state);
    for (int i = 0; i < 4; ++i)
        query.addBindValue(runId);
    if (!query.exec() || query.numRowsAffected() != 1 || !m_db.commit()) {
        m_db.rollback();
        return false;
    }
    return true;
}

bool SequenceForwardingStore::discardEmptyRun(int runId)
{
    if(!validateSchema(m_db))return false;
    if (runId <= 0 || !m_db.transaction())
        return false;
    // 测试库或外部调用方可能尚未启用 SQLite foreign_keys，不能依赖级联删除。
    // 先确认没有发送尝试，再显式删除快照与运行，整个过程保持原子性。
    QSqlQuery query(m_db);
    query.prepare("SELECT state,EXISTS(SELECT 1 FROM sequence_forwarding_attempt WHERE run_id=?) "
                  "FROM sequence_forwarding_run WHERE id=?");
    query.addBindValue(runId);
    query.addBindValue(runId);
    if (!query.exec() || !query.next() || query.value(0).toString() != QLatin1String("RUNNING")
        || query.value(1).toBool()) {
        m_db.rollback();
        return false;
    }
    query.prepare("DELETE FROM sequence_forwarding_result WHERE run_id=?");
    query.addBindValue(runId);
    if (!query.exec()) {
        m_db.rollback();
        return false;
    }
    query.prepare("DELETE FROM sequence_forwarding_run WHERE id=? AND state='RUNNING'");
    query.addBindValue(runId);
    if (!query.exec() || query.numRowsAffected() != 1 || !m_db.commit()) {
        m_db.rollback();
        return false;
    }
    return true;
}

bool SequenceForwardingStore::saveResult(const SequenceForwardingResultRecord &result)
{
    if(!validateSchema(m_db))return false;
    if (result.runId <= 0 || result.projectId <= 0 || result.queueIndex <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_result("
        "run_id,project_id,queue_index,mapping_id,rcd_point_id,scd_point_id,order_index,point_no,"
        "point_type,point_name,rcd_reference,scd_reference,ied_name,status,sent_value,reason,finished_at) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(run_id,queue_index) DO UPDATE SET "
        "status=excluded.status,sent_value=excluded.sent_value,"
        "reason=excluded.reason,finished_at=excluded.finished_at "
        "WHERE project_id IS excluded.project_id AND mapping_id IS excluded.mapping_id "
        "AND rcd_point_id IS excluded.rcd_point_id AND scd_point_id IS excluded.scd_point_id "
        "AND order_index IS excluded.order_index AND point_no IS excluded.point_no "
        "AND point_type IS excluded.point_type AND point_name IS excluded.point_name "
        "AND rcd_reference IS excluded.rcd_reference AND scd_reference IS excluded.scd_reference "
        "AND ied_name IS excluded.ied_name");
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
    return query.isActive() && query.numRowsAffected() == 1;
}

bool SequenceForwardingStore::hasRunningRun(int projectId, QString *error) const
{
    if (!validateSchema(m_db, error) || projectId <= 0)
        return true;
    QSqlQuery query(m_db);
    query.prepare("SELECT EXISTS(SELECT 1 FROM sequence_forwarding_run "
                  "WHERE project_id=? AND state='RUNNING')");
    query.addBindValue(projectId);
    if (!query.exec() || !query.next()) {
        if (error)
            *error = query.lastError().text();
        return true;
    }
    return query.value(0).toBool();
}

SequenceForwardingRunRecord SequenceForwardingStore::loadLatestRun(int projectId) const
{
    if(!validateSchema(m_db))return {};
    SequenceForwardingRunRecord run;
    if (projectId <= 0)
        return run;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id,project_id,point_type,state,total_count,processed_count,succeeded_count,failed_count,"
        "send_interval_ms,yc_value_offset,retry_count,transfer_mode,"
        "operator_name,started_at,finished_at "
        "FROM sequence_forwarding_run WHERE project_id=? ORDER BY id DESC LIMIT 1");
    query.addBindValue(projectId);
    if (!query.exec() || !query.next())
        return run;
    readRunRecord(query, run);
    return run;
}

QVector<SequenceForwardingRunRecord> SequenceForwardingStore::loadRuns(int projectId, int limit, QString *error) const
{
    if(!validateSchema(m_db,error))return {};
    QVector<SequenceForwardingRunRecord> runs;
    if (projectId <= 0 || limit <= 0)
        return runs;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id,project_id,point_type,state,total_count,processed_count,succeeded_count,failed_count,"
        "send_interval_ms,yc_value_offset,retry_count,transfer_mode,"
        "operator_name,started_at,finished_at FROM sequence_forwarding_run "
        "WHERE project_id=? AND state<>'RUNNING' ORDER BY id DESC LIMIT ?");
    query.addBindValue(projectId);
    query.addBindValue(limit);
    if (!query.exec()) { if(error) *error=query.lastError().text(); }
    if (!query.isActive())
        return runs;
    while (query.next()) {
        SequenceForwardingRunRecord run;
        readRunRecord(query, run);
        runs.append(run);
    }
    return runs;
}

bool SequenceForwardingStore::recoverInterruptedRuns(int projectId)
{
    if(!validateSchema(m_db))return false;
    if (projectId <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare("SELECT id FROM sequence_forwarding_run WHERE project_id=? AND state='RUNNING'");
    query.addBindValue(projectId);
    if (!query.exec())
        return false;
    QVector<int> ids;
    while (query.next())
        ids.append(query.value(0).toInt());
    query.finish();
    for (int id : ids) {
        if (!finishRun(id, QStringLiteral("INTERRUPTED"), 0, 0, 0))
            return false;
    }
    return true;
}

QVector<SequenceForwardingResultRecord> SequenceForwardingStore::loadResults(int runId, QString *error) const
{
    if(!validateSchema(m_db,error))return {};
    QVector<SequenceForwardingResultRecord> results;
    if (runId <= 0)
        return results;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT run_id,project_id,queue_index,mapping_id,rcd_point_id,scd_point_id,order_index,point_no,"
        "point_type,point_name,rcd_reference,scd_reference,ied_name,status,sent_value,reason,finished_at "
        "FROM sequence_forwarding_result WHERE run_id=? ORDER BY queue_index");
    query.addBindValue(runId);
    if (!query.exec()) { if(error) *error=query.lastError().text(); }
    if (!query.isActive())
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
    if(!validateSchema(m_db))return false;
    if (attempt.runId <= 0 || attempt.queueIndex <= 0 || attempt.attemptNo <= 0)
        return false;
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO sequence_forwarding_attempt("
        "run_id,queue_index,rcd_point_id,attempt_no,action,value,success,reason,"
        "started_at,finished_at) SELECT ?,?,?,?,?,?,?,?,?,? "
        "WHERE EXISTS(SELECT 1 FROM sequence_forwarding_result "
        "WHERE run_id=? AND queue_index=? AND rcd_point_id=?)");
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
    query.addBindValue(attempt.runId);
    query.addBindValue(attempt.queueIndex);
    query.addBindValue(attempt.rcdPointId);
    if (!query.exec())
        qWarning() << "Save sequence forwarding attempt failed:" << query.lastError().text();
    return query.isActive() && query.numRowsAffected() == 1;
}

QVector<SequenceForwardingAttemptRecord> SequenceForwardingStore::loadAttempts(int runId, QString *error) const
{
    if(!validateSchema(m_db,error))return {};
    QVector<SequenceForwardingAttemptRecord> attempts;
    if (runId <= 0)
        return attempts;
    QSqlQuery query(m_db);
    query.prepare("SELECT id,run_id,queue_index,rcd_point_id,attempt_no,action,value,success,"
                  "reason,started_at,finished_at FROM sequence_forwarding_attempt "
                  "WHERE run_id=? ORDER BY id");
    query.addBindValue(runId);
    if (!query.exec()) { if(error) *error=query.lastError().text(); }
    if (!query.isActive())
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

SequenceForwardingAcceptanceByTarget
SequenceForwardingStore::loadAcceptanceProgress(int projectId, QString *error) const
{
    if(!validateSchema(m_db,error))return {};
    SequenceForwardingAcceptanceByTarget progressByPoint;
    if (projectId <= 0)
        return progressByPoint;

    QSqlQuery query(m_db);
    query.prepare(
        "SELECT a.rcd_point_id,s.scd_reference,"
        "MAX(CASE WHEN a.action='YX_OFF' OR (a.action='YX_WRITE' AND TRIM(a.value)='分') "
        "THEN 1 ELSE 0 END),"
        "MAX(CASE WHEN a.action='YX_ON' OR (a.action='YX_WRITE' AND TRIM(a.value)='合') "
        "THEN 1 ELSE 0 END),"
        "MAX(CASE WHEN a.action='YC_WRITE' THEN 1 ELSE 0 END) "
        "FROM sequence_forwarding_attempt a "
        "INNER JOIN sequence_forwarding_run r ON r.id=a.run_id "
        "INNER JOIN sequence_forwarding_result s ON s.run_id=a.run_id "
        "AND s.queue_index=a.queue_index AND s.rcd_point_id=a.rcd_point_id "
        "WHERE r.project_id=? AND a.success=1 GROUP BY a.rcd_point_id,s.scd_reference");
    query.addBindValue(projectId);
    if (!query.exec()) { if(error) *error=query.lastError().text(); }
    if (!query.isActive())
        return progressByPoint;
    while (query.next()) {
        const int rcdPointId = query.value(0).toInt();
        if (rcdPointId <= 0)
            continue;
        SequenceForwardingAcceptanceProgress progress;
        progress.yxOffSucceeded = query.value(2).toBool();
        progress.yxOnSucceeded = query.value(3).toBool();
        progress.ycSucceeded = query.value(4).toBool();
        progressByPoint[rcdPointId].insert(query.value(1).toString(), progress);
    }
    return progressByPoint;
}
