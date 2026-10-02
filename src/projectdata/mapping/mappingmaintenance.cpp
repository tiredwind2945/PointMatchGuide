#include "mappingmaintenance.h"
#include "store/metadata/projectdatabase.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include <QSqlError>
namespace
{
MappingMaintenanceSnapshot load(QSqlDatabase db)
{
    MappingMaintenanceSnapshot s;
    PointTableStore points;
    IedStore ieds;
    MappingStore maps;
    points.setDatabase(db);
    ieds.setDatabase(db);
    maps.setDatabase(db);
    s.rcd = points.loadAllRcdPoints(&s.error);
    if (s.error.isEmpty())
        s.scd = ieds.loadAllScdPoints(&s.error);
    if (s.error.isEmpty())
        s.master = points.loadAllMasterPoints(&s.error);
    if (s.error.isEmpty())
        s.mappings = maps.loadPointMappings(1, &s.error);
    return s;
}
}
MappingMaintenanceSnapshot MappingMaintenance::read(const QString& directory)
{
    ProjectDatabase conn(directory, true);
    if (!conn.error().isEmpty())
        return { { }, { }, { }, { }, conn.error() };
    auto db = conn.database();
    if (!db.transaction())
        return { { }, { }, { }, { }, db.lastError().text() };
    const auto s = load(db);
    db.rollback();
    return s;
}
QString MappingMaintenance::write(const QString& directory, const MappingMaintenanceWrite& r)
{
    ProjectDatabase conn(directory, false);
    if (!conn.error().isEmpty())
        return conn.error();
    auto db = conn.database();
    if (!db.transaction())
        return db.lastError().text();
    const auto s = load(db);
    if (!s.error.isEmpty())
        return s.error;
    PointMappingRecord current;
    for (const auto& m : s.mappings)
        if (m.id == r.expected.id)
            current = m;
    if (r.expected.id
        && (!current.id || current.scdPointId != r.expected.scdPointId
            || current.rcdPointId != r.expected.rcdPointId
            || current.masterPointId != r.expected.masterPointId
            || current.mappingStatus != r.expected.mappingStatus
            || current.manualConfirmed != r.expected.manualConfirmed || current.notes != r.expected.notes
            || current.operatorName != r.expected.operatorName || current.updatedAt != r.expected.updatedAt))
        return QStringLiteral("映射已变化，请刷新后再保存。");
    MappingStore store;
    store.setDatabase(db);
    bool ok = false;
    if (r.kind == MappingMaintenanceWrite::Confirm)
    {
        if (!current.id)
            return QStringLiteral("请先选择已有映射。");
        ok = store.setMappingManualConfirmed(current.id, r.confirmed, r.operatorName);
    }
    else
    {
        const int rcdId = r.kind == MappingMaintenanceWrite::Reset ? current.rcdPointId : r.rcdId;
        const int scdId = r.kind == MappingMaintenanceWrite::Reset ? 0 : r.scdId;
        const int masterId = r.kind == MappingMaintenanceWrite::Reset ? 0 : r.masterId;
        int type = 0;
        for (const auto& p : s.rcd)
            if (p.id == rcdId)
                type = p.pointType;
        if (type < 1 || type > 4)
            return QStringLiteral("请选择有效的 RCD 核心点。");
        for (const auto& m : s.mappings)
            if (m.rcdPointId == rcdId && m.id != current.id)
                return QStringLiteral("RCD 点已有映射，请编辑原记录。");
        if (scdId)
        {
            bool found = false;
            for (const auto& p : s.scd)
                if (p.id == scdId && p.pointType == type)
                    found = true;
            if (!found)
                return QStringLiteral("SCD 点不存在或点类型与 RCD 不一致。");
        }
        if (masterId)
        {
            bool found = false;
            for (const auto& p : s.master)
                if (p.id == masterId && p.pointType == type)
                    found = true;
            if (!found)
                return QStringLiteral("主站点不存在或点类型与 RCD 不一致。");
        }
        const auto status = r.kind == MappingMaintenanceWrite::Reset ? QStringLiteral("UNMAPPED")
                                                                     : QStringLiteral("MANUAL");
        const int id
            = current.id ? current.id : store.savePointMapping(1, scdId, rcdId, masterId, 0, 0, status);
        ok = id > 0;
        if (ok && current.id)
            ok = store.updateMappingRecord(id, scdId, rcdId, masterId, status);
        if (ok)
            ok = store.updateMappingNotes(id, r.kind == MappingMaintenanceWrite::Reset ? QString() : r.notes);
        const bool changed = current.id
            && (current.rcdPointId != rcdId || current.scdPointId != scdId
                || current.masterPointId != masterId);
        if (ok && (changed || r.kind == MappingMaintenanceWrite::Reset))
            ok = store.resetMappingTestResult(id);
        if (ok && r.kind == MappingMaintenanceWrite::Reset)
            ok = store.setMappingManualConfirmed(id, false, { });
    }
    if (!ok || !db.commit())
    {
        db.rollback();
        return QStringLiteral("映射保存失败，原记录已保留。");
    }
    return { };
}
