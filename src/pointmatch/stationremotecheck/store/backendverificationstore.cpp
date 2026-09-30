#include "backendverificationstore.h"

#include <QSqlQuery>
#include <QVariant>
#include <QSqlError>

namespace {
QString dateText(const QDateTime &value)
{
    return value.isValid() ? value.toString(Qt::ISODateWithMs) : QString();
}

QDateTime dateValue(const QVariant &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}
}

void BackendVerificationStore::createTables()
{
    QSqlQuery query(m_db);
    query.exec("CREATE TABLE IF NOT EXISTS backend_verify_run ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, project_id INTEGER NOT NULL,"
               "state TEXT NOT NULL DEFAULT 'RUNNING', source_file TEXT,"
               "started_at TEXT NOT NULL, finished_at TEXT,"
               "FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_backend_run_project "
               "ON backend_verify_run(project_id, id)");
    query.exec("CREATE TABLE IF NOT EXISTS backend_master_yx_event ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL, event_index INTEGER NOT NULL,"
               "ioa INTEGER NOT NULL, value INTEGER NOT NULL, quality INTEGER NOT NULL,"
               "source_time TEXT, received_time TEXT NOT NULL,"
               "FOREIGN KEY(run_id) REFERENCES backend_verify_run(id) ON DELETE CASCADE,"
               "UNIQUE(run_id, event_index))");
    query.exec("CREATE TABLE IF NOT EXISTS backend_history_event ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL, event_index INTEGER NOT NULL,"
               "seq INTEGER, level TEXT, event_time TEXT NOT NULL, station TEXT, bay TEXT, device TEXT,"
               "object TEXT NOT NULL, action TEXT,"
               "FOREIGN KEY(run_id) REFERENCES backend_verify_run(id) ON DELETE CASCADE,"
               "UNIQUE(run_id, event_index))");
    query.exec("CREATE TABLE IF NOT EXISTS backend_verify_result ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, run_id INTEGER NOT NULL, result_index INTEGER NOT NULL,"
               "mapping_id INTEGER, master_event_index INTEGER, backend_event_index INTEGER,"
               "master_name TEXT, ioa INTEGER, master_value TEXT, source_time TEXT, received_time TEXT,"
               "backend_time TEXT, backend_station TEXT, backend_bay TEXT, backend_device TEXT,"
               "backend_object TEXT, backend_action TEXT, status TEXT NOT NULL, note TEXT,"
               "FOREIGN KEY(run_id) REFERENCES backend_verify_run(id) ON DELETE CASCADE,"
               "UNIQUE(run_id, result_index))");
}

int BackendVerificationStore::beginRun(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO backend_verify_run(project_id,state,started_at) VALUES(?,'RUNNING',?)");
    query.addBindValue(projectId);
    query.addBindValue(dateText(QDateTime::currentDateTime()));
    return query.exec() ? query.lastInsertId().toInt() : -1;
}

bool BackendVerificationStore::finishRun(int runId)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE backend_verify_run SET state='CAPTURED',finished_at=? WHERE id=?");
    query.addBindValue(dateText(QDateTime::currentDateTime()));
    query.addBindValue(runId);
    return query.exec();
}

bool BackendVerificationStore::appendMasterEvent(int runId, const MasterStationYxEvent &event)
{
    QSqlQuery count(m_db);
    count.prepare("SELECT COUNT(*) FROM backend_master_yx_event WHERE run_id=?");
    count.addBindValue(runId);
    if (!count.exec() || !count.next()) return false;
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO backend_master_yx_event"
                  "(run_id,event_index,ioa,value,quality,source_time,received_time) VALUES(?,?,?,?,?,?,?)");
    query.addBindValue(runId); query.addBindValue(count.value(0).toInt());
    query.addBindValue(event.ioa); query.addBindValue(event.value ? 1 : 0);
    query.addBindValue(event.quality); query.addBindValue(dateText(event.sourceTime));
    query.addBindValue(dateText(event.receivedTime));
    return query.exec();
}

bool BackendVerificationStore::replaceHistoryEvents(
    int runId, const QVector<BackendHistoryEventRecord> &events, const QString &sourceFile, bool invalidateResults)
{
    if (!m_db.transaction()) return false;
    QSqlQuery clear(m_db); clear.prepare("DELETE FROM backend_history_event WHERE run_id=?");
    clear.addBindValue(runId);
    if (!clear.exec()) { m_db.rollback(); return false; }
    QSqlQuery insert(m_db);
    insert.prepare("INSERT INTO backend_history_event"
                   "(run_id,event_index,seq,level,event_time,station,bay,device,object,action)"
                   " VALUES(?,?,?,?,?,?,?,?,?,?)");
    for (int i = 0; i < events.size(); ++i) {
        const auto &event = events.at(i);
        insert.bindValue(0, runId); insert.bindValue(1, i); insert.bindValue(2, event.seq);
        insert.bindValue(3, event.level); insert.bindValue(4, dateText(event.time));
        insert.bindValue(5, event.station); insert.bindValue(6, event.bay);
        insert.bindValue(7, event.device); insert.bindValue(8, event.object);
        insert.bindValue(9, event.action);
        if (!insert.exec()) { m_db.rollback(); return false; }
    }
    if (invalidateResults) {
        QSqlQuery results(m_db); results.prepare("DELETE FROM backend_verify_result WHERE run_id=?"); results.addBindValue(runId);
        if (!results.exec()) { m_db.rollback(); return false; }
    }
    QSqlQuery update(m_db);
    update.prepare(invalidateResults ? "UPDATE backend_verify_run SET source_file=?,state='CAPTURED' WHERE id=?"
                                     : "UPDATE backend_verify_run SET source_file=? WHERE id=?");
    update.addBindValue(sourceFile); update.addBindValue(runId);
    if (!update.exec()) { m_db.rollback(); return false; }
    return m_db.commit();
}

bool BackendVerificationStore::replaceResults(int runId, const QVector<BackendVerifyResult> &results)
{
    if (!m_db.transaction()) return false;
    QSqlQuery clear(m_db); clear.prepare("DELETE FROM backend_verify_result WHERE run_id=?");
    clear.addBindValue(runId);
    if (!clear.exec()) { m_db.rollback(); return false; }
    QSqlQuery insert(m_db);
    insert.prepare("INSERT INTO backend_verify_result"
                   "(run_id,result_index,mapping_id,master_event_index,backend_event_index,master_name,ioa,"
                   "master_value,source_time,received_time,backend_time,backend_station,backend_bay,"
                   "backend_device,backend_object,backend_action,status,note)"
                   " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    for (int i = 0; i < results.size(); ++i) {
        const auto &r = results.at(i);
        insert.bindValue(0, runId); insert.bindValue(1, i); insert.bindValue(2, r.mappingId);
        insert.bindValue(3, r.masterEventIndex); insert.bindValue(4, r.backendEventIndex);
        insert.bindValue(5, r.name); insert.bindValue(6, r.ioa); insert.bindValue(7, r.sent);
        insert.bindValue(8, dateText(r.sourceTime)); insert.bindValue(9, dateText(r.receivedTime));
        insert.bindValue(10, dateText(r.backendTime)); insert.bindValue(11, r.backendStation);
        insert.bindValue(12, r.backendBay); insert.bindValue(13, r.backendDevice);
        insert.bindValue(14, r.backendObject); insert.bindValue(15, r.backendAction);
        insert.bindValue(16, r.status); insert.bindValue(17, r.note);
        if (!insert.exec()) { m_db.rollback(); return false; }
    }
    QSqlQuery update(m_db); update.prepare("UPDATE backend_verify_run SET state='VERIFIED' WHERE id=?");
    update.addBindValue(runId);
    if (!update.exec()) { m_db.rollback(); return false; }
    return m_db.commit();
}

int BackendVerificationStore::latestRunId(int projectId, QString *error) const
{
    if (error) error->clear();
    QSqlQuery query(m_db);
    query.prepare("SELECT id FROM backend_verify_run WHERE project_id=? ORDER BY id DESC LIMIT 1");
    query.addBindValue(projectId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return -1; }
    return query.next() ? query.value(0).toInt() : -1;
}

QString BackendVerificationStore::sourceFile(int runId, QString *error) const
{
    if (error) error->clear();
    QSqlQuery query(m_db);
    query.prepare("SELECT source_file FROM backend_verify_run WHERE id=?");
    query.addBindValue(runId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return {}; }
    return query.next() ? query.value(0).toString() : QString();
}

QVector<MasterStationYxEvent> BackendVerificationStore::loadMasterEvents(int runId, QString *error) const
{
    if (error) error->clear();
    QVector<MasterStationYxEvent> values;
    QSqlQuery query(m_db);
    query.prepare("SELECT ioa,value,quality,source_time,received_time FROM backend_master_yx_event "
                  "WHERE run_id=? ORDER BY event_index");
    query.addBindValue(runId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return values; }
    while (query.next()) {
        MasterStationYxEvent value;
        value.ioa = query.value(0).toUInt(); value.value = query.value(1).toBool();
        value.quality = static_cast<quint8>(query.value(2).toUInt());
        value.sourceTime = dateValue(query.value(3)); value.receivedTime = dateValue(query.value(4));
        values.append(value);
    }
    return values;
}

QVector<BackendHistoryEventRecord> BackendVerificationStore::loadHistoryEvents(int runId, QString *error) const
{
    if (error) error->clear();
    QVector<BackendHistoryEventRecord> values;
    QSqlQuery query(m_db);
    query.prepare("SELECT seq,level,event_time,station,bay,device,object,action FROM backend_history_event "
                  "WHERE run_id=? ORDER BY event_index");
    query.addBindValue(runId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return values; }
    while (query.next()) {
        BackendHistoryEventRecord value;
        value.seq=query.value(0).toInt(); value.level=query.value(1).toString();
        value.time=dateValue(query.value(2)); value.station=query.value(3).toString();
        value.bay=query.value(4).toString(); value.device=query.value(5).toString();
        value.object=query.value(6).toString(); value.action=query.value(7).toString();
        values.append(value);
    }
    return values;
}

QVector<BackendVerifyResult> BackendVerificationStore::loadResults(int runId, QString *error) const
{
    if (error) error->clear();
    QVector<BackendVerifyResult> values;
    QSqlQuery query(m_db);
    query.prepare("SELECT mapping_id,master_event_index,backend_event_index,master_name,ioa,master_value,"
                  "source_time,received_time,backend_time,backend_station,backend_bay,backend_device,"
                  "backend_object,backend_action,status,note FROM backend_verify_result "
                  "WHERE run_id=? ORDER BY result_index");
    query.addBindValue(runId);
    if (!query.exec()) { if (error) *error = query.lastError().text(); return values; }
    while (query.next()) {
        BackendVerifyResult r;
        r.mappingId=query.value(0).toInt(); r.masterEventIndex=query.value(1).toInt();
        r.backendEventIndex=query.value(2).toInt(); r.name=query.value(3).toString();
        r.ioa=query.value(4).toInt(); r.sent=query.value(5).toString();
        r.sourceTime=dateValue(query.value(6)); r.receivedTime=dateValue(query.value(7));
        r.backendTime=dateValue(query.value(8)); r.backendStation=query.value(9).toString();
        r.backendBay=query.value(10).toString(); r.backendDevice=query.value(11).toString();
        r.backendObject=query.value(12).toString(); r.backendAction=query.value(13).toString();
        r.status=query.value(14).toString(); r.note=query.value(15).toString();
        values.append(r);
    }
    return values;
}

QString BackendVerificationStore::runState(int runId, QString *error) const
{
    if (error) error->clear();
    QSqlQuery query(m_db); query.prepare("SELECT state FROM backend_verify_run WHERE id=?"); query.addBindValue(runId);
    if (!query.exec()) { if (error) *error=query.lastError().text(); return {}; }
    if (!query.next()) { if (error) *error=QStringLiteral("后台验证轮次不存在"); return {}; }
    return query.value(0).toString();
}
