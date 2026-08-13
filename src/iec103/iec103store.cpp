#include "iec103store.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QDebug>

void Iec103Store::createTables()
{
    QSqlQuery query(m_db);
    if (!query.exec(
        "CREATE TABLE IF NOT EXISTS iec103_point ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  device_id   INTEGER NOT NULL DEFAULT 0,"
        "  fun         INTEGER NOT NULL DEFAULT 0,"
        "  inf         INTEGER NOT NULL DEFAULT 0,"
        "  name        TEXT    DEFAULT '',"
        "  type        INTEGER DEFAULT 0,"
        "  unit        TEXT    DEFAULT '',"
        "  scale       REAL    DEFAULT 1.0,"
        "  remark      TEXT    DEFAULT '',"
        "  UNIQUE(device_id, fun, inf)"
        ")")) {
        qWarning() << "创建 iec103_point 表失败:" << query.lastError().text();
    }
    query.exec("CREATE INDEX IF NOT EXISTS idx_iec103_device ON iec103_point(device_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_iec103_funinf ON iec103_point(fun, inf)");
}

int Iec103Store::savePoint(const Iec103Point &point)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO iec103_point (device_id, fun, inf, name, type, unit, scale, remark)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?)"
        " ON CONFLICT(device_id, fun, inf) DO UPDATE SET"
        "  name=excluded.name, type=excluded.type, unit=excluded.unit,"
        "  scale=excluded.scale, remark=excluded.remark"
    );
    query.addBindValue(point.deviceId);
    query.addBindValue(point.fun);
    query.addBindValue(point.inf);
    query.addBindValue(point.name);
    query.addBindValue(point.type);
    query.addBindValue(point.unit);
    query.addBindValue(point.scale);
    query.addBindValue(point.remark);

    if (!query.exec()) {
        qWarning() << "保存 iec103_point 失败:" << query.lastError().text();
        return -1;
    }
    // 返回该点 id：插入路径取 lastInsertId；更新路径（含值未变化、受影响行数为 0）
    // 统一回查主键，保证返回语义稳定
    const QVariant lastId = query.lastInsertId();
    if (lastId.isValid() && lastId.toLongLong() > 0)
        return static_cast<int>(lastId.toLongLong());

    QSqlQuery idQuery(m_db);
    idQuery.prepare("SELECT id FROM iec103_point WHERE device_id = ? AND fun = ? AND inf = ?");
    idQuery.addBindValue(point.deviceId);
    idQuery.addBindValue(point.fun);
    idQuery.addBindValue(point.inf);
    if (idQuery.exec() && idQuery.next())
        return idQuery.value(0).toInt();
    return -1;
}

int Iec103Store::savePoints(const QVector<Iec103Point> &points)
{
    if (points.isEmpty())
        return 0;
    if (!m_db.transaction()) {
        qWarning() << "启动 iec103_point 批量保存事务失败:" << m_db.lastError().text();
        return 0;
    }
    int saved = 0;
    for (const Iec103Point &p : points) {
        if (savePoint(p) >= 0)
            ++saved;
    }
    if (!m_db.commit()) {
        qWarning() << "提交 iec103_point 批量保存失败，回滚:" << m_db.lastError().text();
        m_db.rollback();
        return 0;
    }
    return saved;
}

QVector<Iec103Point> Iec103Store::loadPoints(int deviceId) const
{
    QVector<Iec103Point> result;
    QSqlQuery query(m_db);
    if (deviceId > 0) {
        query.prepare("SELECT id, device_id, fun, inf, name, type, unit, scale, remark"
                      " FROM iec103_point WHERE device_id = ?"
                      " ORDER BY fun, inf");
        query.addBindValue(deviceId);
    } else {
        query.exec("SELECT id, device_id, fun, inf, name, type, unit, scale, remark"
                   " FROM iec103_point ORDER BY device_id, fun, inf");
    }

    while (query.next()) {
        Iec103Point p;
        p.id = query.value(0).toInt();
        p.deviceId = query.value(1).toInt();
        p.fun = query.value(2).toInt();
        p.inf = query.value(3).toInt();
        p.name = query.value(4).toString();
        p.type = query.value(5).toInt();
        p.unit = query.value(6).toString();
        p.scale = query.value(7).toDouble();
        p.remark = query.value(8).toString();
        result.append(p);
    }
    return result;
}

bool Iec103Store::deletePoints(int deviceId)
{
    // 防误删：deviceId<=0 时拒绝执行，清空整表请显式调用 deleteAllPoints()
    if (deviceId <= 0) {
        qWarning() << "deletePoints 要求 deviceId>0，收到" << deviceId << "，已拒绝执行";
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM iec103_point WHERE device_id = ?");
    query.addBindValue(deviceId);
    if (!query.exec()) {
        qWarning() << "删除 iec103_point 失败:" << query.lastError().text();
        return false;
    }
    return true;
}

bool Iec103Store::deleteAllPoints()
{
    QSqlQuery query(m_db);
    if (!query.exec("DELETE FROM iec103_point")) {
        qWarning() << "清空 iec103_point 失败:" << query.lastError().text();
        return false;
    }
    return true;
}

bool Iec103Store::deletePoint(int id)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM iec103_point WHERE id = ?");
    query.addBindValue(id);
    if (!query.exec()) {
        qWarning() << "删除 iec103_point 单条失败:" << query.lastError().text();
        return false;
    }
    return true;
}

int Iec103Store::pointCount(int deviceId) const
{
    QSqlQuery query(m_db);
    if (deviceId > 0) {
        query.prepare("SELECT COUNT(*) FROM iec103_point WHERE device_id = ?");
        query.addBindValue(deviceId);
    } else {
        query.exec("SELECT COUNT(*) FROM iec103_point");
    }
    if (query.next())
        return query.value(0).toInt();
    return 0;
}
