#include "preacceptancerepository.h"
#include "preacceptancestore.h"
#include "pointmatch/masterstationsimulation/core/preacceptancepolicy.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "projectdata/pointtypes.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include <QSqlError>
#include <QJsonArray>
namespace
{
BackendVerificationContext soeContext(const PreAcceptanceRun &run)
{
    BackendVerificationContext context;
    context.sourceKind=QStringLiteral("MASTER_PREACCEPTANCE");context.sourceRunId=QString::number(run.id);
    context.operatorName=run.operatorName;
    for(const auto &value:PreAcceptancePolicy::channels(run))context.channels.append(value.toMap().value("channel").toInt());
    for(const auto &point:run.points)if(point.pointType==PointType::YX){
        PointMappingRecord mapping;mapping.id=point.id;mapping.masterPointId=point.id;mapping.masterPointNo=point.masterPointNo;
        mapping.masterPointName=point.name;mapping.masterPointType=point.pointType;mapping.masterIoa=point.ioa;
        mapping.masterBayId=point.bayId;mapping.masterBayName=point.bayName;
        context.mappings.append(mapping);context.expectedIoas.append(quint32(point.ioa));
    }
    context.basis={{"files",QJsonArray::fromVariantList(run.files)}, {"preAcceptanceRunId",run.id}};
    return context;
}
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
    if (s.error.isEmpty()) {
        PreAcceptanceStore store; store.setDatabase(db);
        for (const auto& run : store.runs(false, &s.error)) {
            if (run.state != "COMPLETED") s.resumableRuns.append(run);
            if (run.state != "RUNNING") s.soeRuns.append(run);
        }
    }
    db.rollback();
    return s;
}
PreAcceptanceCompletion PreAcceptanceRepository::write(const QString& directory, const PreAcceptanceWrite& r)
{
    PreAcceptanceCompletion out;
    out.runId = r.runId;
    if (r.resume && (r.begin || !r.events.isEmpty() || !r.soeEvents.isEmpty() || !r.confirmations.isEmpty() || !r.finishState.isEmpty())) {
        out.error = QStringLiteral("继验必须独立完成后再提交样本和确认。");
        return out;
    }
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
    BackendVerificationStore backend;backend.setDatabase(db);
    bool ok = true;
    if (r.resume)
    {
        const auto basis = loadBasis(db);
        out.error = basis.error;
        if (!out.error.isEmpty()) return out;
        out.run = store.run(r.runId, &out.error);
        if (!out.error.isEmpty()) return out;
        auto current = r.run; current.points = basis.points; current.files = basis.files;
        out.error = PreAcceptancePolicy::validateResume(out.run, current);
        if (r.run.operatorName.trimmed().isEmpty()) out.error = QStringLiteral("继验操作员不能为空。");
        if (!out.error.isEmpty()) return out;
        ok = store.recoverInterrupted() && store.resume(r.runId, r.run.operatorName);
        out.run.state = "RUNNING"; out.run.finishedAt = {};
        out.lastSequence = store.lastSequence(r.runId, &out.error);
        if (out.error.isEmpty()) out.confirmations = store.confirmations(r.runId, &out.error);
        ok = ok && out.error.isEmpty();
    }
    else if (r.begin)
    {
        const auto basis = loadBasis(db);
        out.error = basis.error;
        if (!out.error.isEmpty())
            return out;
        out.run = r.run;
        out.run.points = basis.points;
        out.run.files = basis.files;
        out.run.channels = PreAcceptancePolicy::channels(out.run);
        out.error = PreAcceptancePolicy::validateRun(out.run);
        if (!out.error.isEmpty()) return out;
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
    int soeRun=-1;
    if(ok && out.error.isEmpty()){
        soeRun=backend.relatedRunId(1,QStringLiteral("MASTER_PREACCEPTANCE"),QString::number(out.runId),&out.error);
        if(out.error.isEmpty() && (r.begin || r.resume)){
            const auto context=soeContext(out.run);
            if(!context.expectedIoas.isEmpty()){
                if(soeRun>0){
                    if(!backend.matchesContext(soeRun,context) || !backend.resumeSoeRun(soeRun,r.run.operatorName))
                        out.error=QStringLiteral("SOE 冻结依据变化或续采失败，不能继续该批次。");
                } else if(r.begin) {
                    soeRun=backend.beginSoeRun(1,context);
                    if(soeRun<=0)out.error=QStringLiteral("SOE 采集轮次创建失败。");
                }
            }
        }
        ok=out.error.isEmpty();
    }
    out.soeCapture=soeRun>0;
    if(ok && !r.soeEvents.isEmpty()){
        if(soeRun<=0){out.error=QStringLiteral("本批次没有可用的 SOE 采集轮次。");ok=false;}
        else {
            const auto context=backend.loadMetadata(soeRun,&out.error).context;
            for(const auto &event:r.soeEvents)if(event.cause!=3 || !event.receivedTime.isValid()
                || !context.channels.contains(event.channel) || !context.expectedIoas.contains(event.ioa)){
                out.error=QStringLiteral("SOE 事件不属于本批次或缺少接收时间。");break;
            }
            ok=out.error.isEmpty() && backend.appendMasterEvents(soeRun,r.soeEvents);
        }
    }
    int lastSequence = 0;
    if (ok && !r.events.isEmpty()) {
        lastSequence = store.lastSequence(out.runId, &out.error);
        ok = out.error.isEmpty();
    }
    for (const auto& e : r.events)
        if (ok) {
            out.error = PreAcceptancePolicy::validateEvent(out.run, e);
            if (e.sequence <= lastSequence) out.error = QStringLiteral("事件序号必须在已保存记录之后。");
            ok = out.error.isEmpty() && store.saveEvent(out.runId, e);
            lastSequence = e.sequence;
        }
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
        ok = store.finish(out.runId, r.finishState, r.run.operatorName.isEmpty() ? out.run.operatorName : r.run.operatorName);
    if(ok && !r.finishState.isEmpty() && soeRun>0)
        ok=backend.finishCapture(soeRun,r.finishState!="INTERRUPTED",r.finishState,r.run.operatorName);
    if (ok && !r.finishState.isEmpty()) out.run = store.run(out.runId, &out.error);
    if (!ok || !out.error.isEmpty() || !db.commit())
    {
        db.rollback();
        if (out.error.isEmpty())
            out.error = QStringLiteral("预验收记录保存失败，待保存数据已保留，请修复后重试。");
    }
    return out;
}
