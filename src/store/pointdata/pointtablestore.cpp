#include "projectdata/pointtypes.h"
#include "store/pointdata/pointtablestore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QHash>
#include <QJsonDocument>
#include <QJsonArray>

namespace {

// 公式诊断与引用一起作为导入快照保存；损坏的诊断数据不可静默当作无错误。
QStringList decodeMergedErrors(const QString &json)
{
    const auto doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray()) return {QStringLiteral("合成公式诊断数据损坏，请重新导入RCD")};
    QStringList errors;
    for (const auto &value : doc.array()) errors.append(value.toString());
    return errors;
}

/// 将合成信号子量附加到 RCD 点记录；读取顺序就是公式展开顺序。
void hydrateMergedMembers(const QSqlDatabase &db, QVector<RcdPointRecord> &points)
{
    if (points.isEmpty())
        return;

    QHash<int, int> indexByRcdId;
    for (int index = 0; index < points.size(); ++index)
        indexByRcdId.insert(points.at(index).id, index);

    QSqlQuery query(db);
    if (!query.exec("SELECT rcd_point_id, reference, is_selected "
                    "FROM rcd_merged_member ORDER BY rcd_point_id, sequence_no, id")) {
        qWarning() << "Load RCD merged members failed:" << query.lastError().text();
        return;
    }
    while (query.next()) {
        const int rcdPointId = query.value(0).toInt();
        const auto it = indexByRcdId.constFind(rcdPointId);
        if (it == indexByRcdId.constEnd())
            continue;
        RcdPointRecord &point = points[*it];
        const QString reference = query.value(1).toString();
        point.mergedReferences.append(reference);
        if (query.value(2).toInt() != 0)
            point.selectedMergedReference = reference;
    }
}

}  // namespace

void PointTableStore::createTables()
{
    QSqlQuery query(m_db);
    // ---- RCD 点表 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS rcd_point ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id  INTEGER NOT NULL,"
        "  order_index INTEGER NOT NULL,"
        "  point_no    INTEGER,"
        "  point_type  INTEGER,"
        "  name        TEXT,"
        "  description TEXT,"
        "  alias       TEXT,"
        "  reference   TEXT,"
        "  negative    INTEGER,"
        "  time_tag    INTEGER,"
        "  private_info TEXT,"
        "  merged_errors TEXT NOT NULL DEFAULT '[]',"
        "  remark      TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_rcd_project ON rcd_point(project_id)");
    query.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_rcd_project_type_order "
               "ON rcd_point(project_id, point_type, order_index)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_rcd_ref ON rcd_point(reference)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_rcd_point_no ON rcd_point(point_no)");
    query.exec(
        "CREATE TABLE IF NOT EXISTS rcd_merged_member ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id INTEGER NOT NULL,"
        "  rcd_point_id INTEGER NOT NULL,"
        "  sequence_no INTEGER NOT NULL,"
        "  reference TEXT NOT NULL,"
        "  is_selected INTEGER NOT NULL DEFAULT 0,"
        "  description TEXT,"
        "  alias TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(rcd_point_id) REFERENCES rcd_point(id) ON DELETE CASCADE,"
        "  UNIQUE(project_id, rcd_point_id, sequence_no)"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_rcd_merged_member_point "
               "ON rcd_merged_member(project_id, rcd_point_id, sequence_no)");
    query.exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_rcd_merged_member_selected "
               "ON rcd_merged_member(rcd_point_id) WHERE is_selected=1");

    // ---- 主站点表 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS master_point ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id      INTEGER NOT NULL,"
        "  master_point_no INTEGER NOT NULL,"
        "  name            TEXT,"
        "  description     TEXT,"
        "  point_type      INTEGER,"
        "  ioa             INTEGER,"
        "  asdu            INTEGER,"
        "  ratio           REAL DEFAULT 1.0,"
        "  remark          TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_project ON master_point(project_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_no ON master_point(master_point_no)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_master_ioa ON master_point(ioa)");

    // 旧库迁移：master_point 缺 ratio 列时补列（SQLite 不支持 ADD COLUMN IF NOT EXISTS）
    {
        QSqlQuery chk(m_db);
        if (!chk.exec("SELECT ratio FROM master_point LIMIT 1")) {
            QSqlQuery alter(m_db);
            alter.exec("ALTER TABLE master_point ADD COLUMN ratio REAL DEFAULT 1.0");
        }
    }

    // ---- CIME 数据 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS cime_records ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  cime_type       VARCHAR(64) NOT NULL,"
        "  mrid            VARCHAR(64) NOT NULL UNIQUE,"
        "  name            VARCHAR(128),"
        "  path_name       VARCHAR(255) NOT NULL,"
        "  substation_id   VARCHAR(64),"
        "  voltage_level_id VARCHAR(64),"
        "  bay_id          VARCHAR(64),"
        "  p_measure       REAL,"
        "  q_measure       REAL,"
        "  i_measure       REAL,"
        "  file_md5        VARCHAR(32) NOT NULL,"
        "  updated_at      TIMESTAMP DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
}

int PointTableStore::saveRcdPoint(int projectId,
                             int orderIndex, int pointNo, int pointType,
                             const QString &name, const QString &description,
                             const QString &alias, const QString &reference,
                             int negative, bool timeTag,
                             const QString &privateInfo, const QStringList &mergedErrors)
{
    if (projectId <= 0 || orderIndex <= 0) {
        qWarning() << "Reject RCD point with invalid project/order:"
                   << projectId << orderIndex;
        return -1;
    }

    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO rcd_point "
        "  (project_id, order_index, point_no, point_type, name, description, alias,"
        "   reference, negative, time_tag, private_info, merged_errors)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(orderIndex);
    query.addBindValue(pointNo);
    query.addBindValue(pointType);
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(alias);
    query.addBindValue(reference);
    query.addBindValue(negative);
    query.addBindValue(timeTag ? 1 : 0);
    query.addBindValue(privateInfo);
    query.addBindValue(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(mergedErrors))
                                       .toJson(QJsonDocument::Compact)));

    if (!query.exec()) {
        QString err = query.lastError().text();
        qWarning() << "Save rcd_point failed:" << err
                   << "projectId=" << projectId << "pointNo=" << pointNo;
        return -1;
    }
    return query.lastInsertId().toInt();
}


QVector<RcdPointRecord> PointTableStore::loadRcdPoints(int projectId)
{
    QVector<RcdPointRecord> result;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id, project_id, point_no, point_type, name, description,"
        "  order_index, alias, reference, negative, time_tag, private_info, remark, merged_errors"
        " FROM rcd_point WHERE project_id = ? ORDER BY point_type, order_index, id"
    );
    query.addBindValue(projectId);
    if (query.exec())
        while (query.next()) {
            RcdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.pointNo     = query.value(2).toInt();
            r.pointType   = query.value(3).toInt();
            r.name        = query.value(4).toString();
            r.description = query.value(5).toString();
            r.orderIndex  = query.value(6).toInt();
            r.alias       = query.value(7).toString();
            r.reference   = query.value(8).toString();
            r.negative    = query.value(9).toInt();
            r.timeTag     = query.value(10).toInt() != 0;
            r.privateInfo = query.value(11).toString();
            r.remark      = query.value(12).toString();
            r.mergedErrors = decodeMergedErrors(query.value(13).toString());
            result.append(r);
        }
    hydrateMergedMembers(m_db, result);
    return result;
}


QVector<RcdPointRecord> PointTableStore::loadAllRcdPoints()
{
    QVector<RcdPointRecord> result;
    QSqlQuery query(m_db);
    query.exec(
        "SELECT id, project_id, point_no, point_type, name, description,"
        "  order_index, alias, reference, negative, time_tag, private_info, remark, merged_errors"
        " FROM rcd_point ORDER BY project_id, point_type, order_index, id"
    );

    while (query.next()) {
        RcdPointRecord r;
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.pointNo     = query.value(2).toInt();
        r.pointType   = query.value(3).toInt();
        r.name        = query.value(4).toString();
        r.description = query.value(5).toString();
        r.orderIndex  = query.value(6).toInt();
        r.alias       = query.value(7).toString();
        r.reference   = query.value(8).toString();
        r.negative    = query.value(9).toInt();
        r.timeTag     = query.value(10).toInt() != 0;
        r.privateInfo = query.value(11).toString();
        r.remark      = query.value(12).toString();
        r.mergedErrors = decodeMergedErrors(query.value(13).toString());
        result.append(r);
    }
    hydrateMergedMembers(m_db, result);
    return result;
}


RcdPointRecord PointTableStore::loadRcdPointByPointNo(int projectId, int pointNo)
{
    RcdPointRecord r;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id, project_id, point_no, point_type, name, description,"
        "  order_index, alias, reference, negative, time_tag, private_info, remark, merged_errors"
        " FROM rcd_point WHERE project_id = ? AND point_no = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(pointNo);

    if (query.exec() && query.next()) {
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.pointNo     = query.value(2).toInt();
        r.pointType   = query.value(3).toInt();
        r.name        = query.value(4).toString();
        r.description = query.value(5).toString();
        r.orderIndex  = query.value(6).toInt();
        r.alias       = query.value(7).toString();
        r.reference   = query.value(8).toString();
        r.negative    = query.value(9).toInt();
        r.timeTag     = query.value(10).toInt() != 0;
        r.privateInfo = query.value(11).toString();
        r.remark      = query.value(12).toString();
        r.mergedErrors = decodeMergedErrors(query.value(13).toString());
    }
    if (r.id <= 0)
        return r;
    QVector<RcdPointRecord> points{r};
    hydrateMergedMembers(m_db, points);
    return points.constFirst();
}

int PointTableStore::saveRcdMergedMember(int projectId, int rcdPointId, int sequenceNo,
                                         const QString &reference, bool selected,
                                         const QString &description, const QString &alias)
{
    if (projectId <= 0 || rcdPointId <= 0 || sequenceNo <= 0 || reference.trimmed().isEmpty())
        return -1;

    QSqlQuery query(m_db);
    query.prepare("INSERT INTO rcd_merged_member "
                  "(project_id, rcd_point_id, sequence_no, reference, is_selected, description, alias) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(projectId);
    query.addBindValue(rcdPointId);
    query.addBindValue(sequenceNo);
    query.addBindValue(reference);
    query.addBindValue(selected ? 1 : 0);
    query.addBindValue(description);
    query.addBindValue(alias);
    if (!query.exec()) {
        qWarning() << "Save RCD merged member failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<RcdMergedMemberRecord> PointTableStore::loadRcdMergedMembers(int projectId)
{
    QVector<RcdMergedMemberRecord> result;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, project_id, rcd_point_id, sequence_no, reference, is_selected, description, alias "
                  "FROM rcd_merged_member WHERE project_id=? "
                  "ORDER BY rcd_point_id, sequence_no, id");
    query.addBindValue(projectId);
    if (!query.exec()) {
        qWarning() << "Load RCD merged members failed:" << query.lastError().text();
        return result;
    }
    while (query.next()) {
        RcdMergedMemberRecord record;
        record.id = query.value(0).toInt();
        record.projectId = query.value(1).toInt();
        record.rcdPointId = query.value(2).toInt();
        record.sequenceNo = query.value(3).toInt();
        record.reference = query.value(4).toString();
        record.selected = query.value(5).toInt() != 0;
        record.description = query.value(6).toString();
        record.alias = query.value(7).toString();
        result.append(record);
    }
    return result;
}

bool PointTableStore::selectRcdMergedMember(int projectId, int rcdPointId, int memberId)
{
    if (projectId <= 0 || rcdPointId <= 0 || memberId <= 0)
        return false;

    // 两次更新必须原子完成；目标记录不存在或更新失败时保留原先默认子信号。
    if (!m_db.transaction()) {
        qWarning() << "Begin selecting RCD merged member failed:" << m_db.lastError().text();
        return false;
    }

    QSqlQuery clearQuery(m_db);
    clearQuery.prepare("UPDATE rcd_merged_member SET is_selected=0 "
                       "WHERE project_id=? AND rcd_point_id=?");
    clearQuery.addBindValue(projectId);
    clearQuery.addBindValue(rcdPointId);
    if (!clearQuery.exec()) {
        m_db.rollback();
        return false;
    }

    QSqlQuery selectQuery(m_db);
    selectQuery.prepare("UPDATE rcd_merged_member SET is_selected=1 "
                        "WHERE id=? AND project_id=? AND rcd_point_id=?");
    selectQuery.addBindValue(memberId);
    selectQuery.addBindValue(projectId);
    selectQuery.addBindValue(rcdPointId);
    if (!selectQuery.exec() || selectQuery.numRowsAffected() != 1) {
        m_db.rollback();
        return false;
    }
    if (!m_db.commit()) {
        qWarning() << "Commit selecting RCD merged member failed:" << m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}


void PointTableStore::deleteRcdPoints(int projectId)
{
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM rcd_merged_member WHERE project_id=?");
    q.addBindValue(projectId);
    q.exec();
    q.prepare("DELETE FROM rcd_point WHERE project_id=?");
    q.addBindValue(projectId);
    q.exec();
}

// ====================================================================
// Master Point CRUD
// ====================================================================


int PointTableStore::saveMasterPoint(int projectId,
                                int masterPointNo, const QString &name,
                                const QString &description, int pointType,
                                int ioa, int asdu, double ratio)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO master_point "
        "  (project_id, master_point_no, name, description, point_type, ioa, asdu, ratio)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(masterPointNo);
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(pointType);
    query.addBindValue(ioa);
    query.addBindValue(asdu);
    query.addBindValue(ratio);

    if (!query.exec()) {
        qWarning() << "Save master_point failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}


QVector<MasterPointRecord> PointTableStore::loadMasterPoints(int /*projectId*/)
{
    QVector<MasterPointRecord> result;
    QSqlQuery query(m_db);
    query.exec(
        "SELECT id, project_id, master_point_no, name, description,"
        "  point_type, ioa, asdu, ratio, remark"
        " FROM master_point ORDER BY master_point_no"
    );

    while (query.next()) {
        MasterPointRecord r;
        r.id            = query.value(0).toInt();
        r.projectId     = query.value(1).toInt();
        r.masterPointNo = query.value(2).toInt();
        r.name          = query.value(3).toString();
        r.description   = query.value(4).toString();
        r.pointType     = query.value(5).toInt();
        r.ioa           = query.value(6).toInt();
        r.asdu          = query.value(7).toInt();
        r.ratio         = query.value(8).toDouble();
        r.remark        = query.value(9).toString();
        result.append(r);
    }
    return result;
}


QVector<MasterPointRecord> PointTableStore::loadAllMasterPoints()
{
    QVector<MasterPointRecord> result;
    QSqlQuery query(m_db);
    query.exec(
        "SELECT id, project_id, master_point_no, name, description,"
        "  point_type, ioa, asdu, ratio, remark"
        " FROM master_point ORDER BY master_point_no"
    );

    while (query.next()) {
        MasterPointRecord r;
        r.id            = query.value(0).toInt();
        r.projectId     = query.value(1).toInt();
        r.masterPointNo = query.value(2).toInt();
        r.name          = query.value(3).toString();
        r.description   = query.value(4).toString();
        r.pointType     = query.value(5).toInt();
        r.ioa           = query.value(6).toInt();
        r.asdu          = query.value(7).toInt();
        r.ratio         = query.value(8).toDouble();
        r.remark        = query.value(9).toString();
        result.append(r);
    }
    return result;
}


MasterPointRecord PointTableStore::loadMasterPointByIoa(int projectId, int ioa)
{
    MasterPointRecord r;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id, project_id, master_point_no, name, description,"
        "  point_type, ioa, asdu, remark"
        " FROM master_point WHERE project_id = ? AND ioa = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(ioa);

    if (query.exec() && query.next()) {
        r.id            = query.value(0).toInt();
        r.projectId     = query.value(1).toInt();
        r.masterPointNo = query.value(2).toInt();
        r.name          = query.value(3).toString();
        r.description   = query.value(4).toString();
        r.pointType     = query.value(5).toInt();
        r.ioa           = query.value(6).toInt();
        r.asdu          = query.value(7).toInt();
        r.remark        = query.value(8).toString();
    }
    return r;
}


void PointTableStore::deleteMasterPoints(int /*projectId*/)
{
    QSqlQuery q(m_db);
    // 外键随后置空，必须在删除前撤销针对旧主站内容的人工确认，防止ID复用。
    q.exec("UPDATE point_mapping SET manual_confirmed=0, operator_name=NULL WHERE master_point_id IS NOT NULL");
    q.exec("DELETE FROM master_point");
    q.exec("DELETE FROM sqlite_sequence WHERE name='master_point'");
}

// ====================================================================
// CIME Records CRUD
// ====================================================================


int PointTableStore::saveCimeRecord(const QString &cimeType, const QString &mrid,
                               const QString &name, const QString &pathName,
                               const QString &substationId, const QString &voltageLevelId,
                               const QString &bayId, const QString &fileMd5)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT OR REPLACE INTO cime_records "
        "  (cime_type, mrid, name, path_name, substation_id, voltage_level_id,"
        "   bay_id, file_md5, updated_at)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
    );
    query.addBindValue(cimeType);
    query.addBindValue(mrid);
    query.addBindValue(name);
    query.addBindValue(pathName);
    query.addBindValue(substationId);
    query.addBindValue(voltageLevelId);
    query.addBindValue(bayId);
    query.addBindValue(fileMd5);

    if (!query.exec()) {
        qWarning() << "Save cime_record failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}


QVector<CimeRecord> PointTableStore::loadCimeRecords(const QString &fileMd5)
{
    QVector<CimeRecord> result;
    QSqlQuery query(m_db);
    QString sql = "SELECT id, cime_type, mrid, name, path_name, substation_id,"
                  "  voltage_level_id, bay_id, p_measure, q_measure, i_measure,"
                  "  file_md5, updated_at FROM cime_records";
    if (!fileMd5.isEmpty())
        sql += " WHERE file_md5 = ?";
    sql += " ORDER BY name";

    query.prepare(sql);
    if (!fileMd5.isEmpty())
        query.addBindValue(fileMd5);
    if (query.exec())
        while (query.next()) {
            CimeRecord r;
            r.id              = query.value(0).toInt();
            r.cimeType        = query.value(1).toString();
            r.mrid            = query.value(2).toString();
            r.name            = query.value(3).toString();
            r.pathName        = query.value(4).toString();
            r.substationId    = query.value(5).toString();
            r.voltageLevelId  = query.value(6).toString();
            r.bayId           = query.value(7).toString();
            r.pMeasure        = query.value(8).toDouble();
            r.qMeasure        = query.value(9).toDouble();
            r.iMeasure        = query.value(10).toDouble();
            r.fileMd5         = query.value(11).toString();
            r.updatedAt       = query.value(12).toString();
            result.append(r);
        }
    return result;
}

void PointTableStore::deleteCimeRecords()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM cime_records");
}

bool PointTableStore::replaceCimeRecords(const QVector<CimeRecord> &records, QString *error)
{
    const auto fail = [&](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (records.isEmpty())
        return fail(QStringLiteral("未解析到有效的 CIME 遥信/遥测记录。"));
    if (!m_db.transaction())
        return fail(m_db.lastError().text());
    QSqlQuery clear(m_db);
    bool ok = clear.exec(QStringLiteral("DELETE FROM cime_records"));
    for (const auto &record : records) {
        if (!ok) break;
        ok = saveCimeRecord(record.cimeType, record.mrid, record.name, record.pathName,
                            record.substationId, record.voltageLevelId, record.bayId,
                            record.fileMd5) > 0;
    }
    if (ok && m_db.commit())
        return true;
    m_db.rollback();
    return fail(QStringLiteral("CIME 写库失败，已回滚，原数据保持不变。"));
}

QMap<QString, qint64> PointTableStore::importedPointCounts(int fileType) const
{
    // 表名来自固定白名单，不接受用户提供的 SQL 片段。
    const QString table = fileType == 1 ? QStringLiteral("scd_point")
                        : fileType == 2 ? QStringLiteral("rcd_point")
                        : fileType == 3 ? QStringLiteral("cime_records")
                        : fileType == 4 ? QStringLiteral("master_point") : QString();
    QMap<QString, qint64> result;
    if (table.isEmpty()) return result;
    const QString column = fileType == 3 ? QStringLiteral("cime_type") : QStringLiteral("point_type");
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT %1, COUNT(*) FROM %2 GROUP BY %1").arg(column, table))) {
        qWarning() << "Import point counts failed:" << query.lastError().text();
        return result;
    }
    while (query.next()) {
        QString type = fileType == 3 ? query.value(0).toString() : pointTypeName(query.value(0).toInt());
        if (type == QStringLiteral("YX")) type = QStringLiteral("遥信");
        if (type == QStringLiteral("YC")) type = QStringLiteral("遥测");
        result[type] += query.value(1).toLongLong();
    }
    return result;
}

// ====================================================================
// Point Mapping CRUD
// ====================================================================

// 清空本表族数据
void PointTableStore::clearAll()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM rcd_merged_member");
    q.exec("DELETE FROM rcd_point");
    q.exec("DELETE FROM master_point");
    q.exec("DELETE FROM cime_records");
}
