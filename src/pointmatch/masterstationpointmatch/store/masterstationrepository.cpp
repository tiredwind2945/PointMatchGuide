#include "masterstationrepository.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/iedstore.h"
#include "projectdata/matching/refmatcher.h"
#include "pointmatch/common/core/projectmode.h"
#include <QHash>
#include <QSqlError>
#include <QStringList>
namespace {
QString canonicalMemberReference(const QString &reference)
{
    return RefMatcher::canonicalReference(RefMatcher::normalizeRcdRef(reference));
}
}
MasterStationSnapshot MasterStationRepository::read(const QString& directory)
{
    MasterStationSnapshot out;
    ProjectDatabase connection(directory, true);
    out.error = connection.error();
    if (!out.error.isEmpty())
        return out;
    auto db = connection.database();
    if (!db.transaction())
    {
        out.error = db.lastError().text();
        return out;
    }
    ProjectStore project;
    project.setDatabase(db);
    const auto metadata = project.readProjectMetadata(&out.error);
    if (out.error.isEmpty()
        && metadata.value("mode").toString() != QLatin1String(ProjectMode::kMasterStationPointMatch))
        out.error = QStringLiteral("工程不是主厂站对点模式。");
    if (out.error.isEmpty()) {
        const auto tables = db.tables();
        QStringList missing;
        for (const auto& table : {QStringLiteral("master_station_child_binding"),
                                  QStringLiteral("master_station_point_match_run"),
                                  QStringLiteral("master_station_point_match_result")}) {
            if (!tables.contains(table))
                missing.append(table);
        }
        if (!missing.isEmpty())
            out.error = QStringLiteral("工程数据库缺少主厂站对点数据表：%1。请使用当前版本新建工程并重新导入点表。")
                .arg(missing.join(QStringLiteral("、")));
    }
    PointTableStore points;
    points.setDatabase(db);
    MappingStore mappings;
    mappings.setDatabase(db);
    IedStore ieds;
    ieds.setDatabase(db);
    MasterStationPointMatchStore results;
    results.setDatabase(db);
    if (out.error.isEmpty())
        out.master = points.loadAllMasterPoints(&out.error);
    if (out.error.isEmpty())
        out.rcd = points.loadAllRcdPoints(&out.error);
    if (out.error.isEmpty())
        out.members = points.loadRcdMergedMembers(1, &out.error);
    if (out.error.isEmpty())
        out.scd = ieds.loadAllScdPoints(&out.error);
    if (out.error.isEmpty())
        out.mappings = mappings.loadPointMappings(1, &out.error);
    // Shared mappings carry RCD descriptions; this mode reports the names shown in its point table.
    QHash<int, QString> pointNames;
    for (const auto& point : out.rcd)
        pointNames.insert(point.id, point.name);
    for (auto& mapping : out.mappings)
        if (pointNames.contains(mapping.rcdPointId))
            mapping.rcdPointName = pointNames.value(mapping.rcdPointId);
    if (out.error.isEmpty())
        out.childBindings = results.loadChildBindings(1, &out.error);
    if (out.error.isEmpty()) {
        QHash<int, QVector<PointMappingRecord>> byMaster;
        QHash<int, RcdPointRecord> rcdById;
        QHash<int, RcdMergedMemberRecord> membersById;
        QHash<QString, QVector<ScdPointRecord>> scdByReference;
        QHash<quint64, RcdPointRecord> compositeOutputs;
        for (const auto &mapping : out.mappings)
            if (mapping.masterPointId > 0)
                byMaster[mapping.masterPointId].append(mapping);
        for (const auto &point : out.rcd) {
            rcdById.insert(point.id, point);
            if (point.pointNo > 0
                && (!point.mergedReferences.isEmpty() || !point.mergedErrors.isEmpty())) {
                const auto source = (static_cast<quint64>(static_cast<quint32>(point.pointType)) << 32)
                    | static_cast<quint32>(normalize104Ioa(point.pointType, point.pointNo));
                compositeOutputs.insert(source, point);
            }
        }
        for (const auto &member : out.members)
            membersById.insert(member.id, member);
        for (const auto &scd : out.scd)
            scdByReference[canonicalMemberReference(scd.reference)].append(scd);
        for (const auto &member : out.members) {
            auto matches = scdByReference.value(canonicalMemberReference(member.reference));
            if (matches.isEmpty()) {
                const auto alternative = RefMatcher::alternateStateLeafReference(
                    canonicalMemberReference(member.reference));
                if (!alternative.isEmpty())
                    matches = scdByReference.value(canonicalMemberReference(alternative));
            }
            if (matches.size() == 1)
                out.childTargets.insert(member.id, matches.first());
        }
        for (const auto &master : out.master) {
            // A mapped composite row is its output IOA; binding a leaf to that row would
            // silently implement the unsupported reverse conversion case.
            const auto ordinary = byMaster.value(master.id);
            for (const auto &mapping : ordinary)
                out.routes.append({mapping, 0});
            if (!ordinary.isEmpty())
                continue;
            const auto source = (static_cast<quint64>(static_cast<quint32>(master.pointType)) << 32)
                | static_cast<quint32>(normalize104Ioa(master.pointType, master.ioa));
            if (compositeOutputs.contains(source)) {
                const auto parent = compositeOutputs.value(source);
                MasterStationRoute output;
                output.mapping.masterPointId = master.id;
                output.mapping.masterPointName = master.name;
                output.mapping.masterPointType = master.pointType;
                output.mapping.masterIoa = master.ioa;
                output.mapping.rcdPointId = parent.id;
                output.mapping.rcdPointNo = parent.pointNo;
                output.mapping.rcdPointName = parent.name;
                output.mapping.rcdPointType = parent.pointType;
                output.mapping.rcdReference = parent.reference;
                output.mapping.rcdComposite = true;
                out.routes.append(output);
                continue;
            }
            if (!out.childBindings.contains(master.id))
                continue;
            const auto member = membersById.value(out.childBindings.value(master.id));
            const auto parent = rcdById.value(member.rcdPointId);
            if (!member.id || !parent.id)
                continue;
            MasterStationRoute route;
            auto &mapping = route.mapping;
            route.childMemberId = member.id;
            mapping.masterPointId = master.id;
            mapping.masterPointNo = master.masterPointNo;
            mapping.masterPointName = master.name;
            mapping.masterPointType = master.pointType;
            mapping.masterIoa = master.ioa;
            mapping.masterAsdu = master.asdu;
            mapping.masterRatio = master.ratio;
            mapping.rcdPointId = parent.id;
            mapping.rcdPointNo = parent.pointNo;
            mapping.rcdPointName = parent.name;
            mapping.rcdPointType = parent.pointType;
            mapping.rcdReference = parent.reference;
            mapping.rcdComposite = true;
            if (out.childTargets.contains(member.id)) {
                const auto scd = out.childTargets.value(member.id);
                mapping.scdPointId = scd.id;
                mapping.scdPointType = scd.pointType;
                mapping.scdReference = scd.reference;
                mapping.iedName = scd.iedName;
            }
            out.routes.append(route);
        }
    }
    if (out.error.isEmpty())
        out.results = results.loadLatestResults(1, &out.error);
    db.rollback();
    return out;
}

QString MasterStationRepository::selectChild(const QString& directory, int masterPointId, int memberId)
{
    ProjectDatabase connection(directory, false);
    if (!connection.error().isEmpty())
        return connection.error();
    auto db = connection.database();
    if (!db.transaction())
        return db.lastError().text();
    MasterStationPointMatchStore store;
    store.setDatabase(db);
    if (!store.selectChild(1, masterPointId, memberId) || !db.commit()) {
        db.rollback();
        return QStringLiteral("保存主站子信号绑定失败，请检查点表和工程数据库。");
    }
    return {};
}
MasterStationWriteResult MasterStationRepository::write(
    const QString& directory, const MasterStationWrite& request)
{
    MasterStationWriteResult out;
    out.runId = request.runId;
    ProjectDatabase connection(directory, false);
    out.error = connection.error();
    if (!out.error.isEmpty())
        return out;
    auto db = connection.database();
    if (!db.transaction())
    {
        out.error = db.lastError().text();
        return out;
    }
    MasterStationPointMatchStore store;
    store.setDatabase(db);
    bool ok = true;
    if (request.begin)
    {
        // A previous process may have exited before writing a terminal state.
        ok = store.recoverInterruptedRuns(1);
        if (ok)
            out.runId = store.beginRun(1);
        ok = ok && out.runId > 0;
    }
    for (const auto& r : request.results)
        if (ok)
            ok = store.saveResult(out.runId, 1, r);
    if (ok && !request.finishState.isEmpty())
        ok = store.finishRun(out.runId, request.finishState);
    if (!ok || !db.commit())
    {
        db.rollback();
        out.error = QStringLiteral("主厂站运行记录保存失败，请检查工程数据库。");
    }
    return out;
}
