#include "masterstationrepository.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "pointmatch/common/core/projectmode.h"
#include <QSqlError>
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
    PointTableStore points;
    points.setDatabase(db);
    MappingStore mappings;
    mappings.setDatabase(db);
    MasterStationPointMatchStore results;
    results.setDatabase(db);
    if (out.error.isEmpty())
        out.points = points.loadAllRcdPoints(&out.error);
    if (out.error.isEmpty())
        out.mappings = mappings.loadPointMappings(1, &out.error);
    if (out.error.isEmpty())
        out.results = results.loadLatestResults(1, &out.error);
    db.rollback();
    return out;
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
