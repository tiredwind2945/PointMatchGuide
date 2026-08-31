#include "mappingstore.h"

#include "dbtypes.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QMap>
#include <QSet>
#include <QVariant>

void MappingStore::createTables()
{
    QSqlQuery query(m_db);
    // ---- 点映射 ----
    query.exec(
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
        "  notes           TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(scd_point_id) REFERENCES scd_point(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(rcd_point_id) REFERENCES rcd_point(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(master_point_id) REFERENCES master_point(id) ON DELETE SET NULL,"
        "  FOREIGN KEY(cime_record_id) REFERENCES cime_records(id) ON DELETE SET NULL"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_project ON point_mapping(project_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_scd ON point_mapping(scd_point_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_rcd ON point_mapping(rcd_point_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_map_master ON point_mapping(master_point_id)");
    query.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_map_project_rcd_unique "
               "ON point_mapping(project_id, rcd_point_id) WHERE rcd_point_id IS NOT NULL");

    // 旧库迁移：point_mapping 缺 manual_confirmed 列时补列
    {
        QSqlQuery chk(m_db);
        if (!chk.exec("SELECT manual_confirmed FROM point_mapping LIMIT 1")) {
            QSqlQuery alter(m_db);
            alter.exec("ALTER TABLE point_mapping ADD COLUMN manual_confirmed INTEGER DEFAULT 0");
        }
    }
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
    QString checkSql = "SELECT id FROM point_mapping WHERE project_id = ?"
                       "  AND scd_point_id IS ? AND rcd_point_id IS ? AND master_point_id IS ?";
    check.prepare(checkSql);
    check.addBindValue(projectId);
    check.addBindValue(scdPointId > 0 ? scdPointId : QVariant());
    check.addBindValue(rcdPointId > 0 ? rcdPointId : QVariant());
    check.addBindValue(masterPointId > 0 ? masterPointId : QVariant());
    if (check.exec() && check.next())
        return check.value(0).toInt();  // 已存在

    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO point_mapping "
        "  (project_id, scd_point_id, rcd_point_id, master_point_id,"
        "   cime_record_id, similarity, mapping_status)"
        " VALUES (?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(scdPointId > 0 ? scdPointId : QVariant());
    query.addBindValue(rcdPointId > 0 ? rcdPointId : QVariant());
    query.addBindValue(masterPointId > 0 ? masterPointId : QVariant());
    query.addBindValue(cimeRecordId > 0 ? cimeRecordId : QVariant());
    query.addBindValue(similarity);
    query.addBindValue(mappingStatus);

    if (!query.exec()) {
        qWarning() << "Save point_mapping failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}


QVector<PointMappingRecord> MappingStore::loadPointMappings(int projectId)
{
    QVector<PointMappingRecord> result;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT m.id, m.project_id,"
        "  m.scd_point_id, m.rcd_point_id, m.master_point_id, m.cime_record_id,"
        "  m.similarity, m.mapping_status, m.operator_name, m.updated_at,"
        "  m.check_status, m.last_test_time, m.test_value_sent, m.test_value_recv,"
        "  m.test_error, m.test_reason, m.notes,"
        "  s.reference AS scd_ref, s.name AS scd_name, s.point_type AS scd_type,"
        "  r.description AS rcd_name, r.point_no AS rcd_no, r.point_type AS rcd_type,"
        "  mp.name AS master_name, mp.master_point_no AS master_no,"
        "  s.ied_name, mp.point_type AS master_type,"
        "  mp.ioa AS master_ioa, r.reference AS rcd_ref, mp.ratio AS master_ratio,"
        "  m.manual_confirmed, mp.asdu AS master_asdu"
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
            r.notes          = query.value(16).toString();
            // JOIN 填充的展示信息
            r.scdReference   = query.value(17).toString();
            r.scdPointName   = query.value(18).toString();
            r.scdPointType   = query.value(19).toInt();
            r.rcdPointName   = query.value(20).toString();
            r.rcdPointNo     = query.value(21).toInt();
            r.rcdPointType   = query.value(22).toInt();
            r.masterPointName= query.value(23).toString();
            r.masterPointNo  = query.value(24).toInt();
            r.iedName        = query.value(25).toString();
            r.masterPointType= query.value(26).toInt();
            r.masterIoa      = normalize104Ioa(r.masterPointType, query.value(27).toInt());
            r.rcdReference   = query.value(28).toString();
            r.masterRatio    = query.value(29).toDouble();
            r.manualConfirmed = query.value(30).toInt() != 0;
            r.masterAsdu      = query.value(31).toInt();
            result.append(r);
        }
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
    return result;
}

bool MappingStore::hasPointMappings(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT 1 FROM point_mapping WHERE project_id = ? LIMIT 1");
    query.addBindValue(projectId);
    return query.exec() && query.next();
}

bool MappingStore::updateMappingCheckStatus(int mappingId, const QString &status)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE point_mapping SET check_status = ? WHERE id = ?");
    query.addBindValue(status);
    query.addBindValue(mappingId);
    return query.exec();
}

bool MappingStore::updateMappingLinks(int mappingId, int scdPointId, int rcdPointId, int masterPointId)
{
    if (mappingId <= 0 || rcdPointId <= 0) {
        qWarning() << "Reject mapping update without RCD core, mapping=" << mappingId;
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(
        "UPDATE point_mapping SET"
        " manual_confirmed=CASE WHEN scd_point_id IS ? AND rcd_point_id IS ? AND master_point_id IS ?"
        " THEN manual_confirmed ELSE 0 END,"
        " operator_name=CASE WHEN scd_point_id IS ? AND rcd_point_id IS ? AND master_point_id IS ?"
        " THEN operator_name ELSE NULL END,"
        " scd_point_id=?, rcd_point_id=?, master_point_id=?,"
        " updated_at=CURRENT_TIMESTAMP WHERE id=?");
    const auto toVar = [](int id) {
        return id > 0 ? QVariant(id) : QVariant(QVariant::Int);   // 0/负值 → SQL NULL
    };
    // NULL安全比较：仅实际关联变化时撤销人工确认，无修改的保存保留确认。
    for (int comparison = 0; comparison < 2; ++comparison) {
        query.addBindValue(toVar(scdPointId));
        query.addBindValue(toVar(rcdPointId));
        query.addBindValue(toVar(masterPointId));
    }
    query.addBindValue(toVar(scdPointId));
    query.addBindValue(toVar(rcdPointId));
    query.addBindValue(toVar(masterPointId));
    query.addBindValue(mappingId);
    if (!query.exec()) {
        qWarning() << "Update mapping links failed:" << query.lastError().text();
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

bool MappingStore::deletePointMapping(int mappingId)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM point_mapping WHERE id=?");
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
                                           double error, const QString &reason)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE point_mapping SET check_status=?, test_value_sent=?,"
                  " test_value_recv=?, test_error=?, test_reason=?,"
                  " last_test_time=CURRENT_TIMESTAMP WHERE id=?");
    query.addBindValue(status);
    query.addBindValue(sent);
    query.addBindValue(recv);
    query.addBindValue(error);
    query.addBindValue(reason);
    query.addBindValue(mappingId);
    if (!query.exec()) {
        qWarning() << "Update mapping test result failed:" << query.lastError().text();
        return false;
    }
    return true;
}


void MappingStore::deletePointMappings(int /*projectId*/)
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM point_mapping");
    q.exec("DELETE FROM sqlite_sequence WHERE name='point_mapping'");
}


// ====================================================================
// 自动映射
// ====================================================================


int MappingStore::buildRcdToScdMapping(int projectId,
                                     const QVector<ScdPointRecord> &scdPoints,
                                     const QVector<RcdPointRecord> &rcdPoints,
                                     const std::function<void(int, int)> &progress)
{
    // 保留重复候选，禁止覆盖成最后一条或选择第一个前缀。
    QVector<RefMatcher::Entry> entries;
    for (const auto &sp : scdPoints)
        entries.append({sp.reference, sp.fc, sp.iedName, sp.ldInst, sp.id, !sp.daName.isEmpty()});
    const RefMatcher::Index index(entries);

    // 自动重建不允许保留无 RCD 的派生占位行；MANUAL 行由用户显式维护，
    // 但也必须关联 RCD 才符合当前模型。
    QSqlQuery cleanup(m_db);
    cleanup.prepare("DELETE FROM point_mapping WHERE project_id=?"
                    " AND rcd_point_id IS NULL AND mapping_status!='MANUAL'");
    cleanup.addBindValue(projectId);
    cleanup.exec();

    int count = 0;
    const int total = rcdPoints.size();
    for (int i = 0; i < total; ++i) {
        const auto &rp = rcdPoints.at(i);
        int scdId = 0;

        if (RefMatcher::signalKind(rp.reference, !rp.mergedReferences.isEmpty())
            == RefMatcher::SignalKind::Standard) {
            const auto match = index.match(rp.reference);
            if (match.complete())
                scdId = match.candidates.first().id;
        }

        // 每个 RCD 点必须恰好有一条核心映射行。人工映射优先，自动重建不覆盖。
        QSqlQuery existing(m_db);
        existing.prepare("SELECT id, mapping_status FROM point_mapping"
                         " WHERE project_id=? AND rcd_point_id=? LIMIT 1");
        existing.addBindValue(projectId);
        existing.addBindValue(rp.id);
        if (existing.exec() && existing.next()) {
            if (existing.value(1).toString() != QStringLiteral("MANUAL")) {
                QSqlQuery update(m_db);
                update.prepare("UPDATE point_mapping SET"
                               " manual_confirmed=CASE WHEN scd_point_id IS ? THEN manual_confirmed ELSE 0 END,"
                               " operator_name=CASE WHEN scd_point_id IS ? THEN operator_name ELSE NULL END,"
                               " scd_point_id=?,"
                               " mapping_status='UNMAPPED', updated_at=CURRENT_TIMESTAMP"
                               " WHERE id=?");
                for (int binding = 0; binding < 3; ++binding)
                    update.addBindValue(scdId > 0 ? QVariant(scdId) : QVariant(QVariant::Int));
                update.addBindValue(existing.value(0).toInt());
                if (update.exec())
                    ++count;
            }
        } else {
            const int mid = savePointMapping(projectId, scdId, rp.id, 0, 0,
                                             scdId > 0 ? 1.0 : 0.0, "UNMAPPED");
            if (mid > 0)
                ++count;
        }
        if (progress) progress(i + 1, total);
    }
    return count;
}

int MappingStore::buildMasterToRcdMapping(int projectId,
                                        const QVector<MasterPointRecord> &masterPoints,
                                        const QVector<RcdPointRecord> &rcdPoints,
                                        const std::function<void(int, int)> &progress)
{
    // 建立 RCD (类型, 类型内点号) → id 索引。四种类型使用同一规则，
    // 不再让遥控/遥调绕过 RCD 直接关联 SCD。
    // RCD 的 point_no 按类型分别编号（如遥信 1..1071、遥测 1..187），
    // 主站点 master_point_no 同样按类型编号；ioa 是协议地址，遥测通常从
    // 0x4001 起，不能拿它和 RCD 的类型内点号比较。必须按
    // (point_type, master_point_no) 匹配，
    // 否则不同类型的同号点会互相串位。
    QMap<QPair<int, int>, int> rcdKeyMap;   // (point_type, point_no) -> rcd_point.id
    for (const auto &rp : rcdPoints)
        if (rp.pointType >= PointType::YX && rp.pointType <= PointType::YT)
            rcdKeyMap[{rp.pointType, rp.pointNo}] = rp.id;

    // 直接比较最终关联，不先清空后恢复，避免无变化的重建丢失人工确认。

    int count = 0;
    const int total = masterPoints.size();
    QSet<int> attachedRcdIds;
    for (int i = 0; i < total; ++i) {
        const auto &mp = masterPoints.at(i);
        if (mp.pointType < PointType::YX || mp.pointType > PointType::YT)
            continue;

        const int rcdId = rcdKeyMap.value({mp.pointType, mp.masterPointNo}, 0);
        // 主站孤立点不生成映射行：一致性校验的行集合严格以 RCD 为准。
        if (rcdId == 0 || attachedRcdIds.contains(rcdId)) {
            if (progress) progress(i + 1, total);
            continue;
        }
        attachedRcdIds.insert(rcdId);

        // RCD 核心行应由 buildRcdToScdMapping 创建；为兼容单独触发本阶段的调用，
        // 若缺失则补建一条 RCD 行，但绝不创建无 RCD 的主站占位。
        QSqlQuery query(m_db);
        query.prepare("SELECT id, scd_point_id, mapping_status FROM point_mapping"
                      " WHERE project_id=? AND rcd_point_id=? LIMIT 1");
        query.addBindValue(projectId);
        query.addBindValue(rcdId);

        if (query.exec() && query.next()) {
            if (query.value(2).toString() != QStringLiteral("MANUAL")) {
                const bool hasScd = query.value(1).toInt() > 0;
                QSqlQuery update(m_db);
                update.prepare("UPDATE point_mapping SET"
                               " manual_confirmed=CASE WHEN master_point_id IS ? THEN manual_confirmed ELSE 0 END,"
                               " operator_name=CASE WHEN master_point_id IS ? THEN operator_name ELSE NULL END,"
                               " master_point_id=?, mapping_status=?,"
                               " updated_at=CURRENT_TIMESTAMP WHERE id=?");
                for (int binding = 0; binding < 3; ++binding) update.addBindValue(mp.id);
                update.addBindValue(hasScd ? QStringLiteral("AUTO")
                                           : QStringLiteral("UNMAPPED"));
                update.addBindValue(query.value(0).toInt());
                if (update.exec())
                    ++count;
            }
        } else {
            const int mid = savePointMapping(projectId, 0, rcdId, mp.id, 0, 0.0,
                                             "UNMAPPED");
            if (mid > 0)
                ++count;
        }
        if (progress) progress(i + 1, total);
    }
    // 新主站点表未覆盖的自动行撤销旧关联及其确认。
    QSqlQuery stale(m_db);
    stale.prepare("SELECT id, scd_point_id, rcd_point_id FROM point_mapping"
                  " WHERE project_id=? AND mapping_status!='MANUAL'");
    stale.addBindValue(projectId);
    if (stale.exec()) while (stale.next()) {
        if (attachedRcdIds.contains(stale.value(2).toInt())) continue;
        updateMappingLinks(stale.value(0).toInt(), stale.value(1).toInt(), stale.value(2).toInt(), 0);
        updateMappingStatus(stale.value(0).toInt(), QStringLiteral("UNMAPPED"));
    }
    return count;
}

// 清空本表族数据
void MappingStore::clearAll()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM point_mapping");
}
