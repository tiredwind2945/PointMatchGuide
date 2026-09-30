#include "store/pointdata/iedstore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QVariant>
#include <QVariantMap>

void IedStore::createTables()
{
    QSqlQuery query(m_db);
    // ---- IED ----
    // 旧版 ied 表缺少 A/B 网字段，不做数据迁移，历史数据全部丢弃后重建。
    // 仅当表仍是旧结构（缺 ip_b 列）时重建一次，避免每次打开工程都清空数据。
    {
        QSqlQuery chk(m_db);
        if (!chk.exec("SELECT ip_b FROM ied LIMIT 1")) {
            query.exec("PRAGMA foreign_keys = OFF");
            query.exec("DROP TABLE IF EXISTS ied");
            query.exec("PRAGMA foreign_keys = ON");
        }
    }
    query.exec(
        "CREATE TABLE IF NOT EXISTS ied ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name        TEXT NOT NULL,"
        "  description TEXT,"
        "  manufacturer TEXT,"
        "  access_point TEXT,"
        "  ip          TEXT,"
        "  subnet      TEXT,"
        "  gateway     TEXT,"
        "  ip_b        TEXT,"
        "  subnet_b    TEXT,"
        "  gateway_b   TEXT"
        ")"
    );

    // ---- SCD 点表 ----
    query.exec(
        "CREATE TABLE IF NOT EXISTS scd_point ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id  INTEGER NOT NULL,"
        "  ied_id      INTEGER,"
        "  name        TEXT,"
        "  description TEXT,"
        "  point_type  INTEGER,"
        "  fc          TEXT,"
        "  ld_inst     TEXT,"
        "  ln_class    TEXT,"
        "  ln_inst     TEXT,"
        "  do_name     TEXT,"
        "  da_name     TEXT,"
        "  reference   TEXT,"
        "  ied_name    TEXT,"
        "  remark      TEXT,"
        "  FOREIGN KEY(project_id) REFERENCES project(id) ON DELETE CASCADE,"
        "  FOREIGN KEY(ied_id) REFERENCES ied(id) ON DELETE CASCADE,"
        "  UNIQUE(project_id, reference)"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_scd_ref ON scd_point(reference)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_scd_project ON scd_point(project_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_scd_ied ON scd_point(ied_id)");
}

int IedStore::saveIED(const QString &name, const QString &manufacturer,
                        const QString &description, const QString &accessPoint,
                        const QString &ip, const QString &subnet, const QString &gateway,
                        const QString &ipB, const QString &subnetB, const QString &gatewayB)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO ied (name, description, manufacturer, access_point,"
        "  ip, subnet, gateway, ip_b, subnet_b, gateway_b)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(manufacturer);
    query.addBindValue(accessPoint);
    query.addBindValue(ip);
    query.addBindValue(subnet);
    query.addBindValue(gateway);
    query.addBindValue(ipB);
    query.addBindValue(subnetB);
    query.addBindValue(gatewayB);

    if (!query.exec()) {
        qWarning() << "Save IED failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}


bool IedStore::hasIEDs()
{
    QSqlQuery query(m_db);
    query.exec("SELECT COUNT(*) FROM ied");
    return query.next() && query.value(0).toInt() > 0;
}


void IedStore::deleteAllIEDs()
{
    QSqlQuery query(m_db);
    query.exec("DELETE FROM ied");
}

// 互换全部 IED 的 A/B 网信息（ip <-> ip_b，subnet <-> subnet_b，gateway <-> gateway_b）。
// SQLite 的 UPDATE 各列右侧均取原行值，可安全完成整体互换。

bool IedStore::swapIedAbIp()
{
    QSqlQuery query(m_db);
    if (!query.exec(
            "UPDATE ied SET"
            "  ip = ip_b, subnet = subnet_b, gateway = gateway_b,"
            "  ip_b = ip, subnet_b = subnet, gateway_b = gateway")) {
        qWarning() << "Swap IED A/B IP failed:" << query.lastError().text();
        return false;
    }
    return true;
}

// ====================================================================
// 查询方法（保留：兼容 IED 树展示）
// ====================================================================


QVector<QVariantMap> IedStore::loadIeds(QString *error)
{
    if (error) error->clear();
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);
    query.exec("SELECT id, name, description, manufacturer, access_point,"
               "  ip, subnet, gateway, ip_b, subnet_b, gateway_b"
               " FROM ied ORDER BY name");

    while (query.next()) {
        QVariantMap ied;
        ied["id"]           = query.value(0);
        ied["name"]         = query.value(1);
        ied["description"]  = query.value(2);
        ied["manufacturer"] = query.value(3);
        ied["access_point"] = query.value(4);
        ied["ip"]           = query.value(5);
        ied["subnet"]       = query.value(6);
        ied["gateway"]      = query.value(7);
        ied["ip_b"]         = query.value(8);
        ied["subnet_b"]     = query.value(9);
        ied["gateway_b"]    = query.value(10);
        result.append(ied);
    }
    if (query.lastError().isValid() && error) *error = query.lastError().text();
    return result;
}


QVector<QVariantMap> IedStore::loadPointsByIed(int iedId)
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT id, ied_id, project_id, name, description, point_type, fc,"
        "  ld_inst, ln_class, ln_inst, do_name, da_name, reference, ied_name"
        " FROM scd_point WHERE ied_id = ? ORDER BY id"
    );
    query.addBindValue(iedId);
    if (query.exec())
        while (query.next()) {
            QVariantMap pt;
            pt["id"]          = query.value(0);
            pt["ied_id"]      = query.value(1);
            pt["project_id"]  = query.value(2);
            pt["name"]        = query.value(3);
            pt["description"] = query.value(4);
            pt["point_type"]  = query.value(5);
            pt["fc"]          = query.value(6);
            pt["ld_inst"]     = query.value(7);
            pt["ln_class"]    = query.value(8);
            pt["ln_inst"]     = query.value(9);
            pt["do_name"]     = query.value(10);
            pt["da_name"]     = query.value(11);
            pt["reference"]   = query.value(12);
            pt["ied_name"]    = query.value(13);
            result.append(pt);
        }
    return result;
}


QVector<QVariantMap> IedStore::loadAllPoints()
{
    QVector<QVariantMap> result;
    QSqlQuery query(m_db);
    query.exec(
        "SELECT id, ied_id, project_id, name, description, point_type, fc,"
        "  ld_inst, ln_class, ln_inst, do_name, da_name, reference, ied_name"
        " FROM scd_point ORDER BY ied_id, id");
    while (query.next()) {
        QVariantMap pt;
        pt["id"]          = query.value(0);
        pt["ied_id"]      = query.value(1);
        pt["project_id"]  = query.value(2);
        pt["name"]        = query.value(3);
        pt["description"] = query.value(4);
        pt["point_type"]  = query.value(5);
        pt["fc"]          = query.value(6);
        pt["ld_inst"]     = query.value(7);
        pt["ln_class"]    = query.value(8);
        pt["ln_inst"]     = query.value(9);
        pt["do_name"]     = query.value(10);
        pt["da_name"]     = query.value(11);
        pt["reference"]   = query.value(12);
        pt["ied_name"]    = query.value(13);
        result.append(pt);
    }
    return result;
}

// ====================================================================
// SCD Point CRUD
// ====================================================================


int IedStore::saveScdPoint(int projectId, int iedId,
                             const QString &name, const QString &description,
                             int pointType, const QString &fc,
                             const QString &ldInst, const QString &lnClass,
                             const QString &lnInst, const QString &doName,
                             const QString &daName, const QString &reference,
                             const QString &iedName)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT OR IGNORE INTO scd_point "
        "  (project_id, ied_id, name, description, point_type, fc,"
        "   ld_inst, ln_class, ln_inst, do_name, da_name, reference, ied_name)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
    );
    query.addBindValue(projectId);
    query.addBindValue(iedId);
    query.addBindValue(name);
    query.addBindValue(description);
    query.addBindValue(pointType);
    query.addBindValue(fc);
    query.addBindValue(ldInst);
    query.addBindValue(lnClass);
    query.addBindValue(lnInst);
    query.addBindValue(doName);
    query.addBindValue(daName);
    query.addBindValue(reference);
    query.addBindValue(iedName);

    if (!query.exec()) {
        QString err = query.lastError().text();
        qWarning() << "Save scd_point failed:" << err
                   << "projectId=" << projectId << "ref=" << reference;
        return -1;
    }

    int id = query.lastInsertId().toInt();
    if (id == 0) {
        // INSERT OR IGNORE 可能未插入（重复 reference），查一下已有 ID
        query.prepare("SELECT id FROM scd_point WHERE project_id = ? AND reference = ?");
        query.addBindValue(projectId);
        query.addBindValue(reference);
        if (query.exec() && query.next())
            id = query.value(0).toInt();
    }
    return id;
}


QVector<ScdPointRecord> IedStore::loadScdPoints(int projectId)
{
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.project_id = ? ORDER BY s.id"
    );
    query.addBindValue(projectId);
    if (query.exec())
        while (query.next()) {
            ScdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.iedId       = query.value(2).toInt();
            r.name        = query.value(3).toString();
            r.description = query.value(4).toString();
            r.pointType   = query.value(5).toInt();
            r.fc          = query.value(6).toString();
            r.ldInst      = query.value(7).toString();
            r.lnClass     = query.value(8).toString();
            r.lnInst      = query.value(9).toString();
            r.doName      = query.value(10).toString();
            r.daName      = query.value(11).toString();
            r.reference   = query.value(12).toString();
            r.iedName     = query.value(13).toString();
            r.remark      = query.value(14).toString();
            result.append(r);
        }
    return result;
}


QVector<ScdPointRecord> IedStore::loadAllScdPoints(QString *error)
{
    if (error) error->clear();
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_db);
    query.exec(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s ORDER BY s.id"
    );

    while (query.next()) {
        ScdPointRecord r;
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.iedId       = query.value(2).toInt();
        r.name        = query.value(3).toString();
        r.description = query.value(4).toString();
        r.pointType   = query.value(5).toInt();
        r.fc          = query.value(6).toString();
        r.ldInst      = query.value(7).toString();
        r.lnClass     = query.value(8).toString();
        r.lnInst      = query.value(9).toString();
        r.doName      = query.value(10).toString();
        r.daName      = query.value(11).toString();
        r.reference   = query.value(12).toString();
        r.iedName     = query.value(13).toString();
        r.remark      = query.value(14).toString();
        result.append(r);
    }
    if (query.lastError().isValid() && error) *error = query.lastError().text();
    return result;
}


QVector<ScdPointRecord> IedStore::loadScdPointsByIed(int projectId, int iedId)
{
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.project_id = ? AND s.ied_id = ? ORDER BY s.id"
    );
    query.addBindValue(projectId);
    query.addBindValue(iedId);
    if (query.exec())
        while (query.next()) {
            ScdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.iedId       = query.value(2).toInt();
            r.name        = query.value(3).toString();
            r.description = query.value(4).toString();
            r.pointType   = query.value(5).toInt();
            r.fc          = query.value(6).toString();
            r.ldInst      = query.value(7).toString();
            r.lnClass     = query.value(8).toString();
            r.lnInst      = query.value(9).toString();
            r.doName      = query.value(10).toString();
            r.daName      = query.value(11).toString();
            r.reference   = query.value(12).toString();
            r.iedName     = query.value(13).toString();
            r.remark      = query.value(14).toString();
            result.append(r);
        }
    return result;
}


ScdPointRecord IedStore::loadScdPointByRef(int projectId, const QString &reference)
{
    ScdPointRecord r;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.project_id = ? AND s.reference = ?"
    );
    query.addBindValue(projectId);
    query.addBindValue(reference);

    if (query.exec() && query.next()) {
        r.id          = query.value(0).toInt();
        r.projectId   = query.value(1).toInt();
        r.iedId       = query.value(2).toInt();
        r.name        = query.value(3).toString();
        r.description = query.value(4).toString();
        r.pointType   = query.value(5).toInt();
        r.fc          = query.value(6).toString();
        r.ldInst      = query.value(7).toString();
        r.lnClass     = query.value(8).toString();
        r.lnInst      = query.value(9).toString();
        r.doName      = query.value(10).toString();
        r.daName      = query.value(11).toString();
        r.reference   = query.value(12).toString();
        r.iedName     = query.value(13).toString();
        r.remark      = query.value(14).toString();
    }
    return r;
}


QVector<ScdPointRecord> IedStore::loadScdPointsByRefPrefix(int /*projectId*/, const QString &refPrefix)
{
    QVector<ScdPointRecord> result;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT s.id, s.project_id, s.ied_id, s.name, s.description,"
        "  s.point_type, s.fc, s.ld_inst, s.ln_class, s.ln_inst,"
        "  s.do_name, s.da_name, s.reference, s.ied_name, s.remark"
        " FROM scd_point s WHERE s.reference LIKE ?"
        " ORDER BY s.id"
    );
    query.addBindValue(refPrefix + "%");
    if (query.exec())
        while (query.next()) {
            ScdPointRecord r;
            r.id          = query.value(0).toInt();
            r.projectId   = query.value(1).toInt();
            r.iedId       = query.value(2).toInt();
            r.name        = query.value(3).toString();
            r.description = query.value(4).toString();
            r.pointType   = query.value(5).toInt();
            r.fc          = query.value(6).toString();
            r.ldInst      = query.value(7).toString();
            r.lnClass     = query.value(8).toString();
            r.lnInst      = query.value(9).toString();
            r.doName      = query.value(10).toString();
            r.daName      = query.value(11).toString();
            r.reference   = query.value(12).toString();
            r.iedName     = query.value(13).toString();
            r.remark      = query.value(14).toString();
            result.append(r);
        }
    return result;
}


void IedStore::deleteScdPoints(int projectId)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM scd_point WHERE project_id = ?");
    query.addBindValue(projectId);
    query.exec();
}

// ====================================================================
// RCD Point CRUD
// ====================================================================

// 清空本表族数据（按外键约束顺序删除）
void IedStore::clearAll()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM scd_point");
    q.exec("DELETE FROM ied");
}
