#include "baystore.h"
#include "store/metadata/storeschema.h"
#include <QHash>
#include <QMap>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
bool fail(QString *error, const QString &message)
{
    if (error) *error = message;
    return false;
}
const QVector<StoreSchema::TableColumns> columns = {
    {"project_bay", {"id", "project_id", "name"}},
    {"point_bay_binding", {"id", "project_id", "bay_id", "rcd_point_id", "master_point_id"}}
};
const QStringList statements = {
    R"SQL(CREATE TABLE IF NOT EXISTS project_bay (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    name TEXT NOT NULL CHECK(length(name) BETWEEN 1 AND 255 AND name=trim(name)),
    UNIQUE(project_id,name),
    UNIQUE(project_id,id)
))SQL",
    R"SQL(CREATE TABLE IF NOT EXISTS point_bay_binding (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
    bay_id INTEGER NOT NULL,
    rcd_point_id INTEGER REFERENCES rcd_point(id) ON DELETE CASCADE,
    master_point_id INTEGER REFERENCES master_point(id) ON DELETE CASCADE,
    CHECK((rcd_point_id IS NOT NULL AND master_point_id IS NULL) OR
          (rcd_point_id IS NULL AND master_point_id IS NOT NULL)),
    FOREIGN KEY(project_id,bay_id) REFERENCES project_bay(project_id,id) ON DELETE CASCADE
))SQL",
    "CREATE UNIQUE INDEX IF NOT EXISTS idx_point_bay_rcd ON point_bay_binding(project_id,rcd_point_id) WHERE rcd_point_id IS NOT NULL",
    "CREATE UNIQUE INDEX IF NOT EXISTS idx_point_bay_master ON point_bay_binding(project_id,master_point_id) WHERE master_point_id IS NOT NULL",
    R"SQL(CREATE TRIGGER IF NOT EXISTS point_bay_project_insert BEFORE INSERT ON point_bay_binding
    WHEN (NEW.rcd_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM rcd_point WHERE id=NEW.rcd_point_id AND project_id=NEW.project_id))
      OR (NEW.master_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM master_point WHERE id=NEW.master_point_id AND project_id=NEW.project_id))
    BEGIN SELECT RAISE(ABORT,'bay point belongs to another project'); END)SQL",
    R"SQL(CREATE TRIGGER IF NOT EXISTS point_bay_project_update BEFORE UPDATE ON point_bay_binding
    WHEN (NEW.rcd_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM rcd_point WHERE id=NEW.rcd_point_id AND project_id=NEW.project_id))
      OR (NEW.master_point_id IS NOT NULL AND NOT EXISTS(SELECT 1 FROM master_point WHERE id=NEW.master_point_id AND project_id=NEW.project_id))
    BEGIN SELECT RAISE(ABORT,'bay point belongs to another project'); END)SQL"
};

using BindingIndex = QHash<int, PointBayBinding>;
bool indexes(const BayStore &store, const QSet<int> &projects,
    QHash<int, BindingIndex> &rcd, QHash<int, BindingIndex> &master, QString *error)
{
    if (!store.validateSchema(error)) return false;
    for (int projectId : projects) {
        QString loadError;
        for (const auto &binding : store.loadBindings(projectId, &loadError)) {
            if (binding.rcdPointId > 0) rcd[projectId][binding.rcdPointId] = binding;
            if (binding.masterPointId > 0) master[projectId][binding.masterPointId] = binding;
        }
        if (!loadError.isEmpty()) return fail(error, loadError);
    }
    return true;
}
}

bool BayStore::createTables(QString *error)
{
    if (!StoreSchema::validateColumns(m_db, columns, true, error)) return false;
    QSqlQuery query(m_db);
    for (const auto &statement : statements)
        if (!StoreSchema::execute(query, statement, error)) return false;
    return validateSchema(error);
}

bool BayStore::validateSchema(QString *error) const
{
    if (!StoreSchema::validateColumns(m_db, columns, false, error)) return false;
    QSqlQuery query(m_db);
    if (!query.exec("SELECT COUNT(*) FROM sqlite_master WHERE "
        "(type='index' AND name IN ('idx_point_bay_rcd','idx_point_bay_master')) OR "
        "(type='trigger' AND name IN ('point_bay_project_insert','point_bay_project_update'))") || !query.next())
        return fail(error, query.lastError().text());
    if (query.value(0).toInt() != 4)
        return fail(error, QStringLiteral("工程间隔归属约束缺失，请用当前版本新建工程并重新导入。"));
    return true;
}

int BayStore::saveBay(int projectId, const QString &name, QString *error)
{
    if (!validateSchema(error)) return 0;
    if (projectId <= 0 || name.trimmed().isEmpty() || name != name.trimmed() || name.size() > 255) {
        fail(error, QStringLiteral("间隔全名须为 1～255 个字符且无首尾空格。")); return 0;
    }
    for (const auto &ch : name)
        if (ch.category() == QChar::Other_Control) {
            fail(error, QStringLiteral("间隔全名不能包含换行或控制字符。")); return 0;
        }
    QSqlQuery query(m_db);
    query.prepare("SELECT id FROM project WHERE id=?"); query.addBindValue(projectId);
    if (!query.exec() || !query.next()) {
        fail(error, QStringLiteral("间隔所属工程不存在。")); return 0;
    }
    query.prepare("INSERT INTO project_bay(project_id,name) VALUES(?,?) ON CONFLICT(project_id,name) DO NOTHING");
    query.addBindValue(projectId); query.addBindValue(name);
    if (!query.exec()) { fail(error, query.lastError().text()); return 0; }
    query.prepare("SELECT id FROM project_bay WHERE project_id=? AND name=?");
    query.addBindValue(projectId); query.addBindValue(name);
    if (!query.exec() || !query.next()) { fail(error, query.lastError().text()); return 0; }
    return query.value(0).toInt();
}

bool BayStore::assign(int projectId, BayPointSource source, const QVector<int> &pointIds,
    int bayId, QString *error)
{
    if (!validateSchema(error)) return false;
    if (projectId <= 0 || bayId < 0 || pointIds.isEmpty()
        || (source != BayPointSource::Rcd && source != BayPointSource::Master))
        return fail(error, QStringLiteral("请选择有效的工程、点集和间隔。"));
    QSet<int> unique;
    for (int id : pointIds)
        if (id <= 0 || unique.contains(id))
            return fail(error, QStringLiteral("归属点集包含无效或重复点。"));
        else unique.insert(id);

    const QString savepoint = "bay" + QUuid::createUuid().toString(QUuid::Id128);
    QSqlQuery query(m_db);
    if (!query.exec("SAVEPOINT " + savepoint)) return fail(error, query.lastError().text());
    const auto rollback = [&](const QString &reason) {
        QSqlQuery cleanup(m_db); cleanup.exec("ROLLBACK TO " + savepoint); cleanup.exec("RELEASE " + savepoint);
        return fail(error, reason);
    };
    query.prepare("SELECT id FROM project WHERE id=?"); query.addBindValue(projectId);
    if (!query.exec()) return rollback(query.lastError().text());
    if (!query.next()) return rollback(QStringLiteral("归属点集所属工程不存在。"));
    if (bayId > 0) {
        query.prepare("SELECT id FROM project_bay WHERE id=? AND project_id=?");
        query.addBindValue(bayId); query.addBindValue(projectId);
        if (!query.exec()) return rollback(query.lastError().text());
        if (!query.next()) return rollback(QStringLiteral("目标间隔不存在或不属于当前工程。"));
    }
    const QString pointTable = source == BayPointSource::Rcd ? "rcd_point" : "master_point";
    const QString pointColumn = source == BayPointSource::Rcd ? "rcd_point_id" : "master_point_id";
    for (int id : pointIds) {
        query.prepare("SELECT id FROM " + pointTable + " WHERE id=? AND project_id=?");
        query.addBindValue(id); query.addBindValue(projectId);
        if (!query.exec()) return rollback(query.lastError().text());
        if (!query.next()) return rollback(QStringLiteral("点表已变化或存在其他工程的点，请刷新后重选。"));
    }
    for (int id : pointIds) {
        query.prepare("DELETE FROM point_bay_binding WHERE project_id=? AND " + pointColumn + "=?");
        query.addBindValue(projectId); query.addBindValue(id);
        if (!query.exec()) return rollback(query.lastError().text());
        if (bayId > 0) {
            query.prepare("INSERT INTO point_bay_binding(project_id,bay_id," + pointColumn + ") VALUES(?,?,?)");
            query.addBindValue(projectId); query.addBindValue(bayId); query.addBindValue(id);
            if (!query.exec()) return rollback(query.lastError().text());
        }
    }
    if (!query.exec("RELEASE " + savepoint)) return rollback(query.lastError().text());
    return true;
}

QVector<BayRecord> BayStore::loadBays(int projectId, QString *error) const
{
    if (!validateSchema(error)) return {};
    QVector<BayRecord> result;
    QSqlQuery query(m_db); query.prepare("SELECT id,project_id,name FROM project_bay WHERE project_id=? ORDER BY name,id");
    query.addBindValue(projectId);
    if (!query.exec()) { fail(error, query.lastError().text()); return {}; }
    while (query.next()) result.append({query.value(0).toInt(),query.value(1).toInt(),query.value(2).toString()});
    if (query.lastError().isValid()) { fail(error, query.lastError().text()); return {}; }
    return result;
}

QVector<PointBayBinding> BayStore::loadBindings(int projectId, QString *error) const
{
    if (!validateSchema(error)) return {};
    QVector<PointBayBinding> result;
    QSqlQuery query(m_db); query.prepare("SELECT p.project_id,p.bay_id,p.rcd_point_id,p.master_point_id,b.name "
        "FROM point_bay_binding p JOIN project_bay b ON b.id=p.bay_id AND b.project_id=p.project_id "
        "WHERE p.project_id=? ORDER BY p.id"); query.addBindValue(projectId);
    if (!query.exec()) { fail(error, query.lastError().text()); return {}; }
    while (query.next()) result.append({query.value(0).toInt(),query.value(1).toInt(),
        query.value(2).toInt(),query.value(3).toInt(),query.value(4).toString()});
    if (query.lastError().isValid()) { fail(error, query.lastError().text()); return {}; }
    return result;
}

bool BayStore::hydrate(QVector<RcdPointRecord> &points, QString *error) const
{
    QSet<int> projects; for (const auto &point : points) projects.insert(point.projectId);
    QHash<int, BindingIndex> rcd, master;
    if (!indexes(*this, projects, rcd, master, error)) return false;
    for (auto &point : points) {
        const auto binding = rcd.value(point.projectId).value(point.id);
        point.bayId = binding.bayId; point.bayName = binding.bayName;
    }
    return true;
}

bool BayStore::hydrate(QVector<MasterPointRecord> &points, QString *error) const
{
    QSet<int> projects; for (const auto &point : points) projects.insert(point.projectId);
    QHash<int, BindingIndex> rcd, master;
    if (!indexes(*this, projects, rcd, master, error)) return false;
    for (auto &point : points) {
        const auto binding = master.value(point.projectId).value(point.id);
        point.bayId = binding.bayId; point.bayName = binding.bayName;
    }
    return true;
}

bool BayStore::hydrate(QVector<PointMappingRecord> &points, QString *error) const
{
    QSet<int> projects; for (const auto &point : points) projects.insert(point.projectId);
    QHash<int, BindingIndex> rcd, master;
    if (!indexes(*this, projects, rcd, master, error)) return false;
    QHash<int, QHash<int, int>> mappingCounts;
    QSqlQuery query(m_db);
    if (!query.exec("SELECT project_id,master_point_id,COUNT(*) FROM point_mapping "
        "WHERE master_point_id IS NOT NULL GROUP BY project_id,master_point_id"))
        return fail(error, query.lastError().text());
    while (query.next()) mappingCounts[query.value(0).toInt()][query.value(1).toInt()] = query.value(2).toInt();
    for (auto &point : points) {
        const auto masterBinding = master.value(point.projectId).value(point.masterPointId);
        auto binding = rcd.value(point.projectId).value(point.rcdPointId);
        point.baySource = binding.bayId > 0 ? "RCD_EXPLICIT" : QString();
        if (binding.bayId <= 0 && masterBinding.bayId > 0
            && mappingCounts.value(point.projectId).value(point.masterPointId) == 1
            && (point.mappingStatus == "AUTO" || point.mappingStatus == "MANUAL")) {
            binding = masterBinding; point.baySource = "MASTER_MAPPING";
        }
        point.bayId = binding.bayId; point.bayName = binding.bayName;
        point.masterBayId = masterBinding.bayId; point.masterBayName = masterBinding.bayName;
    }
    return true;
}

bool BayStore::hydrate(QVector<MasterStationPointRecord> &points, int projectId, QString *error) const
{
    QHash<int, BindingIndex> rcd, master;
    if (!indexes(*this, {projectId}, rcd, master, error)) return false;
    for (auto &point : points) {
        const auto binding = master.value(projectId).value(point.masterPointId);
        point.bayId = binding.bayId; point.bayName = binding.bayName;
    }
    return true;
}
