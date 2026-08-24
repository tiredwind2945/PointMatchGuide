#include "mappingstore.h"

#include "powerpointenginepro.h"
#include "powerdictmanager.h"
#include "dbtypes.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QMap>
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
        "  rcd_point_id    INTEGER,"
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
        "  r.description AS rcd_name, r.point_no AS rcd_no,"
        "  mp.name AS master_name, mp.master_point_no AS master_no,"
        "  s.ied_name, mp.point_type AS master_type,"
        "  mp.ioa AS master_ioa, r.reference AS rcd_ref, mp.ratio AS master_ratio,"
        "  m.manual_confirmed, mp.asdu AS master_asdu"
        " FROM point_mapping m"
        " LEFT JOIN scd_point s ON m.scd_point_id = s.id"
        " LEFT JOIN rcd_point r ON m.rcd_point_id = r.id"
        " LEFT JOIN master_point mp ON m.master_point_id = mp.id"
        " WHERE m.project_id = ?"
        " ORDER BY COALESCE(mp.master_point_no, r.point_no, s.id)"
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
            r.masterPointName= query.value(22).toString();
            r.masterPointNo  = query.value(23).toInt();
            r.iedName        = query.value(24).toString();
            r.masterPointType= query.value(25).toInt();
            r.masterIoa      = normalize104Ioa(r.masterPointType, query.value(26).toInt());
            r.rcdReference   = query.value(27).toString();
            r.masterRatio    = query.value(28).toDouble();
            r.manualConfirmed = query.value(29).toInt() != 0;
            r.masterAsdu      = query.value(30).toInt();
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
        "  r.id, r.description, r.reference,"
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
        record.scdPointId = query.value(13).toInt();
        record.scdPointName = query.value(14).toString();
        record.scdPointType = query.value(15).toInt();
        record.scdReference = query.value(16).toString();
        record.iedName = query.value(17).toString();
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
    QSqlQuery query(m_db);
    query.prepare(
        "UPDATE point_mapping SET scd_point_id=?, rcd_point_id=?, master_point_id=?,"
        " updated_at=CURRENT_TIMESTAMP WHERE id=?");
    const auto toVar = [](int id) {
        return id > 0 ? QVariant(id) : QVariant(QVariant::Int);   // 0/负值 → SQL NULL
    };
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
    // 建立 SCD reference → id 索引
    QMap<QString, int> scdRefMap;
    for (const auto &sp : scdPoints)
        scdRefMap[sp.reference] = sp.id;

    int count = 0;
    const int total = rcdPoints.size();
    for (int i = 0; i < total; ++i) {
        const auto &rp = rcdPoints.at(i);
        if (rp.reference.isEmpty()) continue;

        int scdId = 0;

        // 策略 1: 精确匹配
        auto it = scdRefMap.find(rp.reference);
        if (it != scdRefMap.end()) {
            scdId = it.value();
        }

        // 策略 2: 归一化后匹配
        if (scdId == 0) {
            QString norm = RefMatcher::normalizeRcdRef(rp.reference);
            if (norm != rp.reference) {
                it = scdRefMap.find(norm);
                if (it != scdRefMap.end())
                    scdId = it.value();
            }
        }

        // 策略 3: 前缀匹配（与校验器共用 RefMatcher 前缀口径）
        if (scdId == 0) {
            QString prefix = RefMatcher::extractLikePrefix(rp.reference);
            if (!prefix.isEmpty()) {
                for (const auto &sp : scdPoints) {
                    if (sp.reference.startsWith(prefix)) {
                        scdId = sp.id;
                        break;
                    }
                }
            }
        }

        if (scdId > 0) {
            // 保护手动修正：该 RCD 点已有 MANUAL 映射时跳过自动重建，
            // 避免自动生成的 AUTO 行与人工关联并存
            QSqlQuery chk(m_db);
            chk.prepare("SELECT id FROM point_mapping WHERE project_id=? AND rcd_point_id=?"
                        " AND mapping_status='MANUAL' LIMIT 1");
            chk.addBindValue(projectId);
            chk.addBindValue(rp.id);
            if (chk.exec() && chk.next())
                continue;

            int mid = savePointMapping(projectId, scdId, rp.id, 0, 0, 1.0, "AUTO");
            if (mid > 0) count++;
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
    // 建立 RCD point_no → id 索引
    // RCD 的 point_no 按类型（遥信/遥测）分别编号（如遥信 1..1071、遥测 1..187），
    // 主站点 master_point_no 同样按类型编号；ioa 是协议地址，遥测通常从
    // 0x4001 起，不能拿它和 RCD 的类型内点号比较。必须按
    // (point_type, master_point_no) 匹配，
    // 否则遥信/遥测同号点会互相串位；遥控/遥调（类型 3/4）在 RCD 中没有
    // 对应环节，不参与本函数匹配，由 buildControlMappings 处理。
    QMap<QPair<int, int>, int> rcdKeyMap;   // (point_type, point_no) -> rcd_point.id
    for (const auto &rp : rcdPoints)
        if (rp.pointType == PointType::YX || rp.pointType == PointType::YC)
            rcdKeyMap[{rp.pointType, rp.pointNo}] = rp.id;

    // 兼容旧版本产生的错误关联：主站类型与 RCD 类型不一致的链接
    // （如遥控误挂遥测、遥测备用位误挂遥信）一律解除，保留原有 RCD→SCD 关联，
    // 随后按正确规则重建。
    QSqlQuery heal(m_db);
    heal.exec(
        "UPDATE point_mapping SET master_point_id = NULL"
        " WHERE rcd_point_id IS NOT NULL AND master_point_id IS NOT NULL"
        "   AND EXISTS (SELECT 1 FROM master_point mp, rcd_point rp"
        "               WHERE mp.id = point_mapping.master_point_id"
        "                 AND rp.id = point_mapping.rcd_point_id"
        "                 AND mp.point_type != rp.point_type)");

    int count = 0;
    const int total = masterPoints.size();
    for (int i = 0; i < total; ++i) {
        const auto &mp = masterPoints.at(i);
        // 遥控/遥调由 buildControlMappings（名称相似度）处理，这里跳过
        if (mp.pointType != PointType::YX && mp.pointType != PointType::YC)
            continue;

        const int rcdId = rcdKeyMap.value({mp.pointType, mp.masterPointNo}, 0);
        if (rcdId == 0) {
            // 该主站点在 RCD 中没有同类型同号点（如遥测 188..192 备用位），
            // 落一条 UNMAPPED 记录，保证主站点在映射表中可见、可人工关联。
            QSqlQuery chk(m_db);
            chk.prepare("SELECT id FROM point_mapping WHERE project_id=? AND master_point_id=?"
                        " AND mapping_status='MANUAL' LIMIT 1");
            chk.addBindValue(projectId);
            chk.addBindValue(mp.id);
            if (!(chk.exec() && chk.next()))
                savePointMapping(projectId, 0, 0, mp.id, 0, 0.0, "UNMAPPED");
            continue;
        }

        // 该主站之前若以 UNMAPPED 占位（例如先前 RCD 缺此点），现已匹配，先移除占位行
        QSqlQuery delUnmapped(m_db);
        delUnmapped.prepare("DELETE FROM point_mapping WHERE project_id=? AND master_point_id=?"
                            " AND mapping_status='UNMAPPED'");
        delUnmapped.addBindValue(projectId);
        delUnmapped.addBindValue(mp.id);
        delUnmapped.exec();

        // 查找该 RCD 点已有的映射（不按 project_id 过滤；
        // 优先 MANUAL 行，避免把主站挂到自动重建的 AUTO 行上）
        QSqlQuery query(m_db);
        query.prepare("SELECT id FROM point_mapping WHERE rcd_point_id = ?"
                      " ORDER BY CASE WHEN mapping_status='MANUAL' THEN 0 ELSE 1 END, id LIMIT 1");
        query.addBindValue(rcdId);

        if (query.exec() && query.next()) {
            // 已有映射，关联主站点
            int mappingId = query.value(0).toInt();
            QSqlQuery upd(m_db);
            upd.prepare("UPDATE point_mapping SET master_point_id = ? WHERE id = ?");
            upd.addBindValue(mp.id);
            upd.addBindValue(mappingId);
            if (upd.exec()) count++;
        } else {
            int mid = savePointMapping(projectId, 0, rcdId, mp.id, 0, 0.0, "AUTO");
            if (mid > 0) count++;
        }
        if (progress) progress(i + 1, total);
    }
    return count;
}

int MappingStore::buildControlMappings(int projectId,
                                       const QVector<MasterPointRecord> &masterPoints,
                                       const QVector<ScdPointRecord> &scdPoints,
                                       const std::function<void(int, int)> &progress)
{
    // 名称匹配依赖电力词典（幂等，重复加载无副作用）
    PowerDictManager::instance().loadFromResources();
    PowerPointEnginePro::init();

    // SCD 遥控/遥调点（PointType::YK/YT）
    QVector<ScdPointRecord> ctrlScds;
    for (const auto &s : scdPoints)
        if (s.pointType == PointType::YK || s.pointType == PointType::YT)
            ctrlScds.append(s);
    if (ctrlScds.isEmpty())
        return 0;

    int count = 0;
    const int total = masterPoints.size();
    for (int i = 0; i < total; ++i) {
        const auto &mp = masterPoints.at(i);
        if (mp.projectId != projectId) continue;
        if (mp.pointType != PointType::YK && mp.pointType != PointType::YT) continue;
        if (mp.name.isEmpty() && mp.description.isEmpty()) continue;

        // 保护手动修正：该主站已有 MANUAL 映射时跳过
        QSqlQuery chk(m_db);
        chk.prepare("SELECT id FROM point_mapping WHERE project_id=? AND master_point_id=?"
                    " AND mapping_status='MANUAL' LIMIT 1");
        chk.addBindValue(projectId);
        chk.addBindValue(mp.id);
        if (chk.exec() && chk.next())
            continue;

        // 在 SCD 遥控点中找名称相似度最高者
        int bestScd = 0;
        double bestScore = 0.0;
        for (const auto &s : ctrlScds) {
            const double sc = PowerPointEnginePro::match(mp.name, s.description);
            if (sc > bestScore) {
                bestScore = sc;
                bestScd = s.id;
            }
        }
        if (bestScd <= 0 || bestScore < 0.6) {
            // 名称未匹配到 SCD 遥控点：落 UNMAPPED 行保证可见、可人工关联
            // （顶部已跳过 MANUAL 行，savePointMapping 再按相同三元组去重）
            savePointMapping(projectId, 0, 0, mp.id, 0, 0.0, "UNMAPPED");
            continue;
        }

        // 之前若以 UNMAPPED 占位，现已匹配到 SCD 遥控点，移除占位行
        QSqlQuery delUnmapped(m_db);
        delUnmapped.prepare("DELETE FROM point_mapping WHERE project_id=? AND master_point_id=?"
                            " AND mapping_status='UNMAPPED'");
        delUnmapped.addBindValue(projectId);
        delUnmapped.addBindValue(mp.id);
        delUnmapped.exec();

        const int mid = savePointMapping(projectId, bestScd, 0, mp.id, 0, bestScore, "AUTO");
        if (mid > 0) count++;
        if (progress) progress(i + 1, total);
    }
    return count;
}

// 清空本表族数据
void MappingStore::clearAll()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM point_mapping");
}
