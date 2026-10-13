#include "sequencemanualrepository.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "pointmatch/common/core/projectmode.h"
#include <QSqlError>
SequenceManualSnapshot SequenceManualRepository::read(const QString& directory)
{
    SequenceManualSnapshot out;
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
    const auto meta = project.readProjectMetadata(&out.error);
    if (out.error.isEmpty()
        && meta.value("mode").toString() != QLatin1String(ProjectMode::kSequenceForwarding))
        out.error = QStringLiteral("工程不是顺序转发模式。");
    PointTableStore points;
    points.setDatabase(db);
    IedStore ieds;
    ieds.setDatabase(db);
    MappingStore maps;
    maps.setDatabase(db);
    PointTableImportConfigStore offsets;
    offsets.setDatabase(db);
    SequenceForwardingStore runs;
    runs.setDatabase(db);
    if (out.error.isEmpty())
        out.points = points.loadAllRcdPoints(&out.error);
    if (out.error.isEmpty())
        out.master = points.loadAllMasterPoints(&out.error);
    if (out.error.isEmpty())
        out.members = points.loadRcdMergedMembers(1, &out.error);
    if (out.error.isEmpty())
        out.mappings = maps.loadPointMappings(1, &out.error);
    if (out.error.isEmpty())
        for (const auto& p : ieds.loadAllScdPoints(&out.error))
            out.scd.insert(p.reference, p);
    if (out.error.isEmpty())
        out.offsets = offsets.load(1, 4, &out.error);
    if (out.error.isEmpty())
        out.config = runs.loadConfig(1, &out.error);
    if (out.error.isEmpty())
        out.acceptance = runs.loadAcceptanceProgress(1, &out.error);
    db.rollback();
    return out;
}
SequenceManualCompletion SequenceManualRepository::write(
    const QString& directory, const SequenceManualWrite& r)
{
    SequenceManualCompletion out;
    out.runId = r.runId;
    ProjectDatabase connection(directory, false);
    out.error = connection.error();
    if (!out.error.isEmpty())
        return out;
    auto db = connection.database();
    SequenceForwardingStore store;
    store.setDatabase(db);
    PointTableStore points;
    points.setDatabase(db);
    bool ok = true;
    switch (r.kind)
    {
    case SequenceManualWrite::Begin:
    {
        ok = store.recoverInterruptedRuns(1);
        if (ok)
            ok = store.saveConfig(1, r.config);
        if (ok)
        {
            auto config = r.config;
            config.transferMode = SequenceForwardingTransferMode::Manual;
            config.sendIntervalMs = 0;
            config.retryCount = 0;
            out.runId = store.beginRunWithSnapshot(1, PointType::Unknown, r.items, config, r.operatorName);
        }
        ok = ok && out.runId > 0;
        break;
    }
    case SequenceManualWrite::Mark:
        ok = store.markPointStarted(r.runId, r.queueIndex);
        break;
    case SequenceManualWrite::Save:
        ok = db.transaction();
        for (const auto& a : r.attempts)
            if (ok)
                ok = store.saveAttempt(a);
        if (ok)
            ok = store.saveResult(r.result);
        if (ok)
            ok = db.commit();
        if (!ok)
            db.rollback();
        break;
    case SequenceManualWrite::Config:
        ok = store.saveConfig(1, r.config);
        break;
    case SequenceManualWrite::Select:
        // Each attempt derives its actual target from the immutable batch result.
        // Allowing a live selection change would sever that audit relationship.
        ok = !store.hasRunningRun(1, &out.error);
        if (!ok && out.error.isEmpty())
            out.error = QStringLiteral("当前手动批次已冻结子信号，请结束批次后再修改。");
        if (ok)
            ok = points.selectRcdMergedMember(1, r.rcdPointId, r.memberId);
        break;
    case SequenceManualWrite::Finish:
    {
        const auto results = store.loadResults(r.runId, &out.error);
        const auto attempts = out.error.isEmpty() ? store.loadAttempts(r.runId, &out.error)
                                                  : QVector<SequenceForwardingAttemptRecord> { };
        if (!out.error.isEmpty())
        {
            ok = false;
            break;
        }
        // A marked point may already have executed even when its audit save failed.
        if (attempts.isEmpty() && r.finishState != "PERSISTENCE_FAILED" && r.finishState != "INTERRUPTED")
            ok = store.discardEmptyRun(r.runId);
        else
        {
            const auto summary = SequenceForwardingPolicy::summarizeResults({ }, results);
            ok = store.finishRun(
                r.runId, r.finishState, summary.processedCount, summary.succeededCount, summary.failedCount);
            if (ok)
                out.results = store.loadResults(r.runId, &out.error);
            ok = ok && out.error.isEmpty();
        }
        break;
    }
    }
    if (!ok && out.error.isEmpty())
        out.error = QStringLiteral("手动转发记录保存失败，请检查工程数据库。");
    return out;
}
