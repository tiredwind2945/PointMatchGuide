#include "store/metadata/storeschema.h"
#include "store/metadata/reacceptancestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/baystore.h"

#include "projectdata/pointtypes.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QVariant>

bool MappingStore::createTables(QString *error)
{
    const QVector<StoreSchema::TableColumns> tables = {
        {"point_mapping", {
            "id", "project_id", "scd_point_id", "rcd_point_id",
            "master_point_id", "cime_record_id", "similarity", "mapping_status",
            "manual_confirmed", "operator_name", "updated_at", "check_status",
            "last_test_time", "test_value_sent", "test_value_recv", "test_error",
            "test_reason", "action_time", "reset_time", "acceptance_time",
            "acceptor_name", "channel_results", "notes"}},
        {"point_acceptance_record", {
            "id", "project_id", "mapping_id", "rcd_point_no",
            "point_type", "point_name", "scd_reference", "status",
            "sent_value", "received_value", "test_error", "reason",
            "action_time", "reset_time", "acceptance_time", "acceptor_name",
            "channel_results", "created_at"}},
    };
    if (!StoreSchema::validateColumns(m_db, tables, true, error)) return false;
    QSqlQuery query(m_db);
    // ---- 点映射 ----
    if (!StoreSchema::execute(query,
        "CREATE TABLE IF NOT EXISTS point_mapping ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id      INTEGER NOT NULL,"
        "  scd_point_id    INTEGER,"
        "  rcd_point_id    INTEGER NOT NULL,"
        "  master_point_id INTEGER,"
        "  cime_record_id  INTEGER,"
        "  similarity      REAL DEFAULT 0.0,"
        "  mapping_status  VARCHAR(32) NOT NULL DEFAULT 'UNMAPPED',"
        "  manual_confirmed INTEGER DEFAULT 0,"
        "  operator_name   VARCHAR(64),"
        "  updated_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        "  check_status    VARCHAR(32) DEFAULT 'UNTESTED',"
        "  last_test_time  TIMESTAMP,"
        "  test_value_sent VARCHAR(64),"
        "  test_value_recv VARCHAR(64),"
        "  test_error      REAL,"
        "  test_reason     TEXT,"
        "  action_time     TIMESTAMP,"
        "  reset_time      TIMESTAMP,"
        "  acceptance_time TIMESTAMP,"
        "  acceptor_name   VARCHAR(64),"
        "  channel_results TEXT,"
        "  notes           TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(scd_point_id) REFERENCES scd_point(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(rcd_point_id) REFERENCES rcd_point(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(master_point_id) REFERENCES master_point(id) ON DELETE SET NULL,"
        "  FOREIGN KEY(cime_record_id) REFERENCES cime_records(id) ON DELETE SET NULL"
        ")", error)) return false;
    if (!StoreSchema::execute(query, "CREATE INDEX IF NOT EXISTS idx_map_project ON point_mapping(project_id)", error)) return false;
    if (!StoreSchema::execute(query, "CREATE INDEX IF NOT EXISTS idx_map_scd ON point_mapping(scd_point_id)", error)) return false;
    if (!StoreSchema::execute(query, "CREATE INDEX IF NOT EXISTS idx_map_rcd ON point_mapping(rcd_point_id)", error)) return false;
    if (!StoreSchema::execute(query, "CREATE INDEX IF NOT EXISTS idx_map_master ON point_mapping(master_point_id)", error)) return false;
    if (!StoreSchema::execute(query, "CREATE UNIQUE INDEX IF NOT EXISTS idx_map_project_rcd_unique "
               "ON point_mapping(project_id, rcd_point_id) WHERE rcd_point_id IS NOT NULL", error)) return false;

    if (!StoreSchema::execute(query,
        "CREATE TABLE IF NOT EXISTS point_acceptance_record ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id      INTEGER NOT NULL,"
        "  mapping_id      INTEGER NOT NULL,"
        "  rcd_point_no    INTEGER,"
        "  point_type      INTEGER,"
        "  point_name      TEXT,"
        "  scd_reference   TEXT,"
        "  status          VARCHAR(32) NOT NULL,"
        "  sent_value      VARCHAR(64),"
        "  received_value  VARCHAR(64),"
        "  test_error      REAL,"
        "  reason          TEXT,"
        "  action_time     TIMESTAMP,"
        "  reset_time      TIMESTAMP,"
        "  acceptance_time TIMESTAMP NOT NULL,"
        "  acceptor_name   VARCHAR(64) NOT NULL,"
        "  channel_results TEXT,"
        "  created_at      TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")", error)) return false;
    if (!StoreSchema::execute(query, "CREATE INDEX IF NOT EXISTS idx_point_acceptance_project "
               "ON point_acceptance_record(project_id, id)", error)) return false;
    if (!StoreSchema::execute(query, "CREATE TRIGGER IF NOT EXISTS point_acceptance_no_update "
               "BEFORE UPDATE ON point_acceptance_record "
               "BEGIN SELECT RAISE(ABORT, 'acceptance record is append-only'); END", error)) return false;
    if (!StoreSchema::execute(query, "CREATE TRIGGER IF NOT EXISTS point_acceptance_no_delete "
               "BEFORE DELETE ON point_acceptance_record "
               "BEGIN SELECT RAISE(ABORT, 'acceptance record is append-only'); END", error)) return false;

    return validateProtection(m_db,error);
}

bool MappingStore::validateProtection(const QSqlDatabase &db,QString *error)
{
    return StoreSchema::validateTriggers(db,{
        {"point_acceptance_no_update","CREATE TRIGGER point_acceptance_no_update BEFORE UPDATE ON point_acceptance_record BEGIN SELECT RAISE(ABORT,'acceptance record is append-only'); END"},
        {"point_acceptance_no_delete","CREATE TRIGGER point_acceptance_no_delete BEFORE DELETE ON point_acceptance_record BEGIN SELECT RAISE(ABORT,'acceptance record is append-only'); END"}},error);
}

bool MappingStore::setMappingManualConfirmed(int mappingId, bool confirmed,
                                             const QString &operatorName)
{
    QSqlQuery query(m_db);
    query.prepare(
        "UPDATE point_mapping SET manual_confirmed=?, operator_name=?,"
        " updated_at=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(confirmed ? 1 : 0);
    query.addBindValue(operatorName);
    query.addBindValue(mappingId);
    return query.exec();
}

int MappingStore::savePointMapping(int projectId,
                                 int scdPointId, int rcdPointId,
                                 int masterPointId, int cimeRecordId,
                                 double similarity, const QString &mappingStatus)
{
    // RCD 是映射聚合根，不允许创建缺少 RCD 的映射记录。
    if (projectId <= 0 || rcdPointId <= 0) {
        qWarning() << "Reject point mapping without RCD core, project=" << projectId;
        return -1;
    }
    // 检查是否已存在（相同三元组，NULL 字段用 IS NULL 匹配）
    QSqlQuery check(m_db);
    const auto nullableId = [](int value) {
        return value > 0 ? QVariant(value) : QVariant(QVariant::Int);
    };
    const QString checkSql =
        "SELECT id FROM point_mapping WHERE project_id = :project_id"
        "  AND scd_point_id IS :scd_point_id AND rcd_point_id IS :rcd_point_id"
        "  AND master_point_id IS :master_point_id";
    check.prepare(checkSql);
    check.bindValue(":project_id", projectId);
    check.bindValue(":scd_point_id", nullableId(scdPointId));
    check.bindValue(":rcd_point_id", nullableId(rcdPointId));
    check.bindValue(":master_point_id", nullableId(masterPointId));
    if (check.exec() && check.next())
        return check.value(0).toInt();  // 已存在

    QSqlQuery query(m_db);
    if (!query.prepare(
        "INSERT INTO point_mapping "
        "  (project_id, scd_point_id, rcd_point_id, master_point_id,"
        "   cime_record_id, similarity, mapping_status)"
        " VALUES (:project_id, :scd_point_id, :rcd_point_id, :master_point_id,"
        "         :cime_record_id, :similarity, :mapping_status)"
    )) {
        qWarning() << "Prepare point_mapping insert failed:" << query.lastError().text();
        return -1;
    }
    query.bindValue(":project_id", projectId);
    query.bindValue(":scd_point_id", nullableId(scdPointId));
    query.bindValue(":rcd_point_id", nullableId(rcdPointId));
    query.bindValue(":master_point_id", nullableId(masterPointId));
    query.bindValue(":cime_record_id", nullableId(cimeRecordId));
    query.bindValue(":similarity", similarity);
    query.bindValue(":mapping_status", mappingStatus);

    if (!query.exec()) {
        qWarning() << "Save point_mapping failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}


QVector<PointMappingRecord> MappingStore::loadPointMappings(int projectId, QString *error)
{
    if (error) error->clear();
    QVector<PointMappingRecord> result;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT m.id, m.project_id,"
        "  m.scd_point_id, m.rcd_point_id, m.master_point_id, m.cime_record_id,"
        "  m.similarity, m.mapping_status, m.operator_name, m.updated_at,"
        "  m.check_status, m.last_test_time, m.test_value_sent, m.test_value_recv,"
        "  m.test_error, m.test_reason, m.action_time, m.reset_time,"
        "  m.acceptance_time, m.acceptor_name, m.channel_results, m.notes,"
        "  s.reference AS scd_ref, s.name AS scd_name, s.point_type AS scd_type,"
        "  r.description AS rcd_name, r.point_no AS rcd_no, r.point_type AS rcd_type,"
        "  mp.name AS master_name, mp.master_point_no AS master_no,"
        "  s.ied_name, mp.point_type AS master_type,"
        "  mp.ioa AS master_ioa, r.reference AS rcd_ref, mp.ratio AS master_ratio,"
        "  m.manual_confirmed, mp.asdu AS master_asdu,"
        "  (EXISTS(SELECT 1 FROM rcd_merged_member rm WHERE rm.rcd_point_id=r.id)"
        "   OR (r.merged_errors IS NOT NULL AND r.merged_errors <> '[]')) AS rcd_composite,"
        "  r.negative AS rcd_negative"
        " FROM point_mapping m"
        " LEFT JOIN scd_point s ON m.scd_point_id = s.id"
        " LEFT JOIN rcd_point r ON m.rcd_point_id = r.id"
        " LEFT JOIN master_point mp ON m.master_point_id = mp.id"
        " WHERE m.project_id = ?"
        " ORDER BY r.point_type, r.point_no, m.id"
    );
    query.addBindValue(projectId);
    if (query.exec())
        while (query.next()) {
            PointMappingRecord r;
            r.id             = query.value(0).toInt();
            r.projectId      = query.value(1).toInt();
            r.scdPointId     = query.value(2).toInt();
            r.rcdPointId     = query.value(3).toInt();
            r.masterPointId  = query.value(4).toInt();
            r.cimeRecordId   = query.value(5).toInt();
            r.similarity     = query.value(6).toDouble();
            r.mappingStatus  = query.value(7).toString();
            r.operatorName   = query.value(8).toString();
            r.updatedAt      = query.value(9).toString();
            r.checkStatus    = query.value(10).toString();
            r.lastTestTime   = query.value(11).toString();
            r.testValueSent  = query.value(12).toString();
            r.testValueRecv  = query.value(13).toString();
            r.testError      = query.value(14).toDouble();
            r.testReason     = query.value(15).toString();
            r.actionTime     = query.value(16).toString();
            r.resetTime      = query.value(17).toString();
            r.acceptanceTime = query.value(18).toString();
            r.acceptorName   = query.value(19).toString();
            r.channelResults = query.value(20).toString();
            r.notes          = query.value(21).toString();
            // JOIN 填充的展示信息
            r.scdReference   = query.value(22).toString();
            r.scdPointName   = query.value(23).toString();
            r.scdPointType   = query.value(24).toInt();
            r.rcdPointName   = query.value(25).toString();
            r.rcdPointNo     = query.value(26).toInt();
            r.rcdPointType   = query.value(27).toInt();
            r.masterPointName= query.value(28).toString();
            r.masterPointNo  = query.value(29).toInt();
            r.iedName        = query.value(30).toString();
            r.masterPointType= query.value(31).toInt();
            r.masterIoa      = normalize104Ioa(r.masterPointType, query.value(32).toInt());
            r.rcdReference   = query.value(33).toString();
            r.masterRatio    = query.value(34).toDouble();
            r.manualConfirmed = query.value(35).toInt() != 0;
            r.masterAsdu      = query.value(36).toInt();
            r.rcdComposite   = query.value(37).toBool();
            r.rcdNegative    = query.value(38).toInt();
            result.append(r);
        }
    if (query.lastError().isValid() && error) *error = query.lastError().text();
    BayStore bays; bays.setDatabase(m_db);
    if ((!error || error->isEmpty()) && !bays.hydrate(result, error)) return {};
    return result;
}

QVector<MasterStationPointRecord> MappingStore::loadMasterStationPointTable(int projectId)
{
    QVector<MasterStationPointRecord> result;
    QSqlQuery query(m_db);
    // 每个主站点只返回一行。mappingCount 用于显式标记歧义；存在多条映射时
    // 取最小 id 仅供展示关联信息，业务引擎仍会拒绝非唯一映射。
    query.prepare(
        "SELECT mp.id, mp.master_point_no, mp.name, mp.point_type, mp.ioa,"
        "  mp.asdu, mp.ratio,"
        "  m.id, m.mapping_status,"
        // mappingCount 表示已经建立的完整三表关联，不等同于最终可执行性。
        // 类型、Reference、变比等由控制器/引擎继续校验，这样有映射但类型冲突的点
        // 会显示明确阻断原因，而不会被误报成“尚未建立三表映射”。
        "  (SELECT COUNT(*) FROM point_mapping mc"
        "    WHERE mc.project_id=mp.project_id AND mc.master_point_id=mp.id"
        "      AND mc.mapping_status IN ('AUTO','MANUAL')"
        "      AND mc.rcd_point_id>0 AND mc.scd_point_id>0),"
        "  r.id, r.description, r.reference, r.point_type,"
        "  s.id, s.name, s.point_type, s.reference, s.ied_name"
        " FROM master_point mp"
        " LEFT JOIN point_mapping m ON m.id = ("
        "   SELECT MIN(mm.id) FROM point_mapping mm"
        "    WHERE mm.project_id=mp.project_id AND mm.master_point_id=mp.id"
        "      AND mm.mapping_status IN ('AUTO','MANUAL')"
        "      AND mm.rcd_point_id>0 AND mm.scd_point_id>0)"
        " LEFT JOIN rcd_point r ON r.id = m.rcd_point_id"
        " LEFT JOIN scd_point s ON s.id = m.scd_point_id"
        " WHERE mp.project_id = ?"
        " ORDER BY mp.master_point_no, mp.id");
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Load master-station point table failed:" << query.lastError().text();
        return result;
    }
    while (query.next()) {
        MasterStationPointRecord record;
        record.masterPointId = query.value(0).toInt();
        record.masterPointNo = query.value(1).toInt();
        record.masterPointName = query.value(2).toString();
        record.masterPointType = query.value(3).toInt();
        record.masterIoa = normalize104Ioa(record.masterPointType, query.value(4).toInt());
        record.masterAsdu = query.value(5).toInt();
        record.masterRatio = query.value(6).toDouble();
        record.mappingId = query.value(7).toInt();
        record.mappingStatus = query.value(8).toString();
        record.mappingCount = query.value(9).toInt();
        record.rcdPointId = query.value(10).toInt();
        record.rcdPointName = query.value(11).toString();
        record.rcdReference = query.value(12).toString();
        record.rcdPointType = query.value(13).toInt();
        record.scdPointId = query.value(14).toInt();
        record.scdPointName = query.value(15).toString();
        record.scdPointType = query.value(16).toInt();
        record.scdReference = query.value(17).toString();
        record.iedName = query.value(18).toString();
        result.append(record);
    }
    BayStore bays; bays.setDatabase(m_db);
    if (!bays.hydrate(result, projectId)) return {};
    return result;
}

bool MappingStore::hasPointMappings(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT 1 FROM point_mapping WHERE project_id = ? LIMIT 1");
    query.addBindValue(projectId);
    return query.exec() && query.next();
}

bool MappingStore::updateMappingLinks(int mappingId, int scdPointId, int rcdPointId, int masterPointId)
{
    return writeMappingLinks(mappingId, scdPointId, rcdPointId, masterPointId, nullptr);
}

bool MappingStore::updateMappingRecord(int mappingId,
                                       int scdPointId,
                                       int rcdPointId,
                                       int masterPointId,
                                       const QString &status)
{
    return writeMappingLinks(mappingId, scdPointId, rcdPointId, masterPointId, &status);
}

bool MappingStore::writeMappingLinks(int mappingId, int scdPointId, int rcdPointId,
                                     int masterPointId, const QString *status)
{
    if (mappingId <= 0 || rcdPointId <= 0) {
        qWarning() << "Reject mapping update without RCD core, mapping=" << mappingId;
        return false;
    }

    const auto toVar = [](int id) {
        return id > 0 ? QVariant(id) : QVariant(QVariant::Int);
    };
    QSqlQuery query(m_db);
    QString sql = QStringLiteral(
        "UPDATE point_mapping SET"
        " manual_confirmed=CASE WHEN scd_point_id IS ? AND rcd_point_id IS ? AND master_point_id IS ?"
        " THEN manual_confirmed ELSE 0 END,"
        " operator_name=CASE WHEN scd_point_id IS ? AND rcd_point_id IS ? AND master_point_id IS ?"
        " THEN operator_name ELSE NULL END,"
        " scd_point_id=?, rcd_point_id=?, master_point_id=?");
    if (status) sql += QStringLiteral(", mapping_status=?");
    sql += QStringLiteral(", updated_at=CURRENT_TIMESTAMP WHERE id=?");
    query.prepare(sql);
    // NULL 安全比较：只有实际关联变化才撤销确认，单独改状态不会撤销。
    for (int comparison = 0; comparison < 2; ++comparison) {
        query.addBindValue(toVar(scdPointId));
        query.addBindValue(toVar(rcdPointId));
        query.addBindValue(toVar(masterPointId));
    }
    query.addBindValue(toVar(scdPointId));
    query.addBindValue(toVar(rcdPointId));
    query.addBindValue(toVar(masterPointId));
    if (status) query.addBindValue(*status);
    query.addBindValue(mappingId);
    if (!query.exec()) {
        qWarning() << (status ? "Update mapping record failed:" : "Update mapping links failed:")
                   << query.lastError().text();
        return false;
    }
    return true;
}

bool MappingStore::updateMappingStatus(int mappingId, const QString &status)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE point_mapping SET mapping_status=?, updated_at=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(status);
    query.addBindValue(mappingId);
    return query.exec();
}

bool MappingStore::updateMappingNotes(int mappingId, const QString &notes)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE point_mapping SET notes = ? WHERE id = ?");
    query.addBindValue(notes);
    query.addBindValue(mappingId);
    return query.exec();
}

bool MappingStore::updateMappingTestResult(int mappingId, const QString &status,
                                           const QString &sent, const QString &recv,
                                           double error, const QString &reason,
                                           const PointAcceptanceMetadata &metadata, bool ownTransaction)
{
    if(!validateProtection(m_db))return false;
    if (ownTransaction && !m_db.transaction()) {
        qWarning() << "Start mapping result transaction failed:" << m_db.lastError().text();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare("UPDATE point_mapping SET check_status=?, test_value_sent=?,"
                  " test_value_recv=?, test_error=?, test_reason=?,"
                  " action_time=?, reset_time=?, acceptance_time=?, acceptor_name=?,"
                  " channel_results=?, last_test_time=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(status);
    query.addBindValue(sent);
    query.addBindValue(recv);
    query.addBindValue(error);
    query.addBindValue(reason);
    query.addBindValue(metadata.actionTime.isEmpty() ? QVariant() : metadata.actionTime);
    query.addBindValue(metadata.resetTime.isEmpty() ? QVariant() : metadata.resetTime);
    query.addBindValue(metadata.acceptanceTime);
    query.addBindValue(metadata.acceptorName);
    query.addBindValue(metadata.channelResults);
    query.addBindValue(mappingId);
    if (!query.exec()) {
        qWarning() << "Update mapping test result failed:" << query.lastError().text();
        m_db.rollback();
        return false;
    }
    QSqlQuery archive(m_db);
    archive.prepare(
        "INSERT INTO point_acceptance_record "
        "(project_id, mapping_id, rcd_point_no, point_type, point_name, scd_reference,"
        " status, sent_value, received_value, test_error, reason, action_time, reset_time,"
        " acceptance_time, acceptor_name, channel_results) "
        "SELECT m.project_id, m.id, r.point_no, r.point_type, r.description, s.reference,"
        " ?, ?, ?, ?, ?, ?, ?, ?, ?, ? FROM point_mapping m "
        "LEFT JOIN rcd_point r ON r.id=m.rcd_point_id "
        "LEFT JOIN scd_point s ON s.id=m.scd_point_id WHERE m.id=?");
    archive.addBindValue(status);
    archive.addBindValue(sent);
    archive.addBindValue(recv);
    archive.addBindValue(error);
    archive.addBindValue(reason);
    archive.addBindValue(metadata.actionTime.isEmpty() ? QVariant() : metadata.actionTime);
    archive.addBindValue(metadata.resetTime.isEmpty() ? QVariant() : metadata.resetTime);
    archive.addBindValue(metadata.acceptanceTime);
    archive.addBindValue(metadata.acceptorName);
    archive.addBindValue(metadata.channelResults);
    archive.addBindValue(mappingId);
    if (!archive.exec()) {
        qWarning() << "Archive mapping test result failed:" << archive.lastError().text();
        m_db.rollback();
        return false;
    }
    QSqlQuery changed(m_db);
    if (!changed.exec("SELECT changes()") || !changed.next() || changed.value(0).toInt() != 1) {
        qWarning() << "Archive mapping test result did not append exactly one row";
        m_db.rollback();
        return false;
    }
    if (!ReacceptanceStore::recordMapping(m_db, archive.lastInsertId().toLongLong())) { m_db.rollback(); return false; }
    return !ownTransaction || m_db.commit();
}


bool MappingStore::deletePointMappings(int projectId, QString *error)
{
    if (error)
        error->clear();
    if (projectId <= 0) {
        if (error)
            *error = QStringLiteral("清理点映射时工程 ID 无效。");
        return false;
    }
    QSqlQuery q(m_db);
    if (!q.prepare("DELETE FROM point_mapping WHERE project_id=?")) {
        if (error)
            *error = QStringLiteral("准备清理工程点映射失败：%1").arg(q.lastError().text());
        return false;
    }
    q.addBindValue(projectId);
    if (!q.exec()) {
        if (error)
            *error = QStringLiteral("清理工程点映射失败：%1").arg(q.lastError().text());
        return false;
    }
    return true;
}


// 清空本表族数据
void MappingStore::clearAll()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM point_mapping");
}

bool MappingStore::resetMappingTestResult(int mappingId)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE point_mapping SET check_status='UNTESTED',last_test_time=NULL,test_value_sent=NULL,"
                  "test_value_recv=NULL,test_error=NULL,test_reason=NULL,action_time=NULL,reset_time=NULL,"
                  "acceptance_time=NULL,acceptor_name=NULL,channel_results=NULL WHERE id=?");
    query.addBindValue(mappingId);
    return query.exec() && query.numRowsAffected()==1;
}
