#include "preacceptancerepository.h"
#include "preacceptancestore.h"
#include "pointmatch/masterstationsimulation/core/preacceptancepolicy.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "projectdata/pointtypes.h"
#include <QSqlError>
namespace
{
PreAcceptanceSnapshot loadBasis(QSqlDatabase db)
{
    PreAcceptanceSnapshot s;
    ProjectStore project;
    project.setDatabase(db);
    const auto meta = project.readProjectMetadata(&s.error);
    if (s.error.isEmpty() && meta.value("mode").toString() != "master_station_simulation")
        s.error = QStringLiteral("工程不是主站模拟预验收模式。");
    if (!s.error.isEmpty())
        return s;
    for (const auto& f : project.getProjectFiles(0, &s.error))
        if (f.value("is_current").toBool()
            && (f.value("file_type").toInt() == 2 || f.value("file_type").toInt() == 4))
            s.files.append(f);
    PointTableStore points;
    points.setDatabase(db);
    if (s.error.isEmpty())
        s.points = points.loadAllMasterPoints(&s.error);
    if (s.error.isEmpty())
        s.error = PreAcceptancePolicy::validateBasis(s.points, s.files);
    if (s.error.isEmpty())
        for (auto& p : s.points)
            p.ioa = normalize104Ioa(p.pointType, p.ioa);
    return s;
}
}
PreAcceptanceSnapshot PreAcceptanceRepository::read(const QString& directory)
{
    ProjectDatabase conn(directory, true);
    if (!conn.error().isEmpty())
        return { conn.error() };
    auto db = conn.database();
    if (!db.transaction())
        return { db.lastError().text() };
    auto s = loadBasis(db);
    db.rollback();
    return s;
}
PreAcceptanceCompletion PreAcceptanceRepository::write(const QString& directory, const PreAcceptanceWrite& r)
{
    PreAcceptanceCompletion out;
    out.runId = r.runId;
    ProjectDatabase conn(directory, false);
    out.error = conn.error();
    if (!out.error.isEmpty())
        return out;
    auto db = conn.database();
    if (!db.transaction())
    {
        out.error = db.lastError().text();
        return out;
    }
    PreAcceptanceStore store;
    store.setDatabase(db);
    bool ok = true;
    if (r.begin)
    {
        const auto basis = loadBasis(db);
        out.error = basis.error;
        if (!out.error.isEmpty())
            return out;
        out.run = r.run;
        out.run.points = basis.points;
        out.run.files = basis.files;
        ok = store.recoverInterrupted();
        if (ok)
            out.runId = store.begin(out.run);
        ok = ok && out.runId > 0;
        out.run.id = out.runId;
        out.run.state = "RUNNING";
    }
    else
    {
        out.run = store.run(r.runId, &out.error);
        if (!out.error.isEmpty() || out.run.state != "RUNNING")
        {
            out.error = out.error.isEmpty() ? QStringLiteral("验收批次不存在或已结束。") : out.error;
            return out;
        }
    }
    for (const auto& e : r.events)
        if (ok)
            ok = store.saveEvent(out.runId, e);
    if (ok && !r.confirmations.isEmpty())
    {
        const auto events = store.events(out.runId, &out.error);
        ok = out.error.isEmpty();
        for (const auto& c : r.confirmations)
        {
            if (!ok)
                break;
            out.error = PreAcceptancePolicy::validateConfirmation(out.run, events, c);
            ok = out.error.isEmpty() && store.confirm(out.runId, c);
        }
    }
    if (ok && !r.finishState.isEmpty())
        ok = store.finish(out.runId, r.finishState);
    if (!ok || !db.commit())
    {
        db.rollback();
        if (out.error.isEmpty())
            out.error = QStringLiteral("预验收记录保存失败，待保存数据已保留，请修复后重试。");
    }
    return out;
}
