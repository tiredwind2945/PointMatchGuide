#include "store/metadata/reacceptancestore.h"
#include "pointmatchreportreader.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/masterstationsimulation/core/preacceptancepolicy.h"
#include "pointmatch/masterstationsimulation/report/preacceptancereportbuilder.h"
#include "pointmatchreportbuilder.h"
#include "pointmatch/common/core/projectmode.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/mappingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h"
#include "pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSettings>
#include <QSqlError>
#include <QUuid>
#include "store/metadata/projectdatabase.h"

PointMatchReportSnapshot PointMatchReportReader::read(const QString &directory, int runId)
{
    return readSnapshot(directory, runId, true);
}

PointMatchReportSnapshot PointMatchReportReader::readCommitted(const QString &directory, int runId)
{
    return readSnapshot(directory, runId, false);
}

PointMatchReportSnapshot PointMatchReportReader::readSnapshot(const QString &directory, int runId, bool protectProject)
{
    PointMatchReportSnapshot out; out.directory=directory;
    if(!QFileInfo(QDir(directory).filePath("project.db")).isFile()) {out.error=QStringLiteral("请先打开工程。");return out;}
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));lock.setStaleLockTime(0);
    if(protectProject && !lock.tryLock(0)){out.error=QStringLiteral("工程正在执行任务，请结束后刷新报告。");return out;}
    ProjectDatabase connection(directory,true);
    if(!connection.error().isEmpty()){out.error=connection.error();return out;}
    {
        auto db=connection.database();
        if(!db.transaction())out.error=db.lastError().text();
        else {
            ProjectStore project;project.setDatabase(db);const auto metadata=project.readProjectMetadata(&out.error);
            ReportData data;data.mode=metadata.value("mode").toString();data.projectName=metadata.value("name").toString();
            if(out.error.isEmpty() && data.mode!=QLatin1String(ProjectMode::kStationRemoteCheck)) {
                data.generatedTime=QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
                if(data.mode==QLatin1String(ProjectMode::kMasterStationPointMatch)) {
                    MasterStationPointMatchStore store;store.setDatabase(db);
                    out.masterStationRuns=store.loadRunSummaries(1,&out.error);
                    if(out.error.isEmpty()) {
                        if(runId>0)out.masterStationRun=store.loadRun(runId,&out.error);
                        else if(!out.masterStationRuns.isEmpty())out.masterStationRun=store.loadRun(out.masterStationRuns.first().id,&out.error);
                        if(runId>0 && (!out.masterStationRun.isValid() || out.masterStationRun.projectId!=1))
                            out.error=QStringLiteral("所选主厂站任务不存在。");
                    }
                    if(out.error.isEmpty() && out.masterStationRun.isValid())
                        out.masterStationResults=store.loadResults(out.masterStationRun.id,&out.error);
                    if(out.error.isEmpty() && out.masterStationRun.isValid())
                        out.masterStationEvents=store.loadEvents(out.masterStationRun.id,&out.error);
                    data.title=QStringLiteral("主厂站自动对点厂站侧任务报告");
                    if(out.error.isEmpty()) {
                        out.data=PointMatchReport::buildMasterStation(data,out.masterStationRun,out.masterStationResults,out.masterStationEvents);
                        BackendVerificationStore backend;backend.setDatabase(db);
                        out.soe.context.sourceKind=QStringLiteral("MASTER_STATION_TASK");
                        out.soe.context.sourceRunId=out.masterStationRun.taskId;
                        const int related=out.masterStationRun.isValid()
                            ? backend.relatedRunId(1,out.soe.context.sourceKind,out.soe.context.sourceRunId,&out.error) : -1;
                        if(out.error.isEmpty() && related>0)out.soe=backend.loadSnapshot(related,&out.error);
                        if(out.error.isEmpty())PointMatchReportBuilder::appendSoeEvidence(out.data,out.soe);
                    }
                } else if(data.mode==QLatin1String(ProjectMode::kSequenceForwarding)) {
                    SequenceForwardingStore store;store.setDatabase(db);
                    out.runs=store.loadRuns(1,100,&out.error);
                    if(!out.runs.isEmpty() && out.error.isEmpty()) {
                        for(const auto &run:out.runs)if(!runId || run.id==runId){out.sequenceRun=run;break;}
                        if(!out.sequenceRun.isValid())out.error=QStringLiteral("所选批次不存在。");
                        if(out.error.isEmpty())out.sequenceResults=store.loadResults(out.sequenceRun.id,&out.error);
                        if(out.error.isEmpty())out.sequenceAttempts=store.loadAttempts(out.sequenceRun.id,&out.error);
                        SequenceForwardingReportContext context;context.projectName=data.projectName;context.generatedTime=data.generatedTime;
                        if(out.error.isEmpty())out.data=SequenceForwardingReportBuilder::build(context,out.sequenceRun,out.sequenceResults,out.sequenceAttempts).report;
                    } else out.data=data;
                } else if(data.mode==QLatin1String(ProjectMode::kMasterStationSimulation)) {
                    PreAcceptanceStore store;store.setDatabase(db);out.preAcceptanceRuns=store.runs(true,&out.error);
                    if(out.error.isEmpty()&&!out.preAcceptanceRuns.isEmpty()){
                        PreAcceptanceRun selected;for(const auto &r:out.preAcceptanceRuns)if(!runId||r.id==runId){selected=r;break;}
                        if(!selected.id)out.error=QStringLiteral("所选预验收批次不存在。");
                        if(out.error.isEmpty())out.error=PreAcceptancePolicy::validateBasis(selected.points,selected.files);
                        out.preAcceptanceRun=selected;
                        const auto events=out.error.isEmpty()?store.events(selected.id,&out.error):QVector<PreAcceptanceEvent>{};
                        const auto confirmations=out.error.isEmpty()?store.confirmations(selected.id,&out.error):QVector<PreAcceptanceConfirmation>{};
                        if(out.error.isEmpty()){
                            out.data=PreAcceptanceReportBuilder::build(data.projectName,selected,events,confirmations);
                            BackendVerificationStore backend;backend.setDatabase(db);
                            const int related=backend.relatedRunId(1,QStringLiteral("MASTER_PREACCEPTANCE"),QString::number(selected.id),&out.error);
                            if(out.error.isEmpty() && related>0){out.soe=backend.loadSnapshot(related,&out.error);
                                if(out.error.isEmpty())PointMatchReportBuilder::appendSoeEvidence(out.data,out.soe);}
                        }
                    }else out.data=data;
                } else out.error=QStringLiteral("工程模式不支持执行报告。");
                // 主厂站任务的工程依据和范围已冻结，当前重验台账不能改写历史报告。
                if(out.error.isEmpty() && data.mode!=QLatin1String(ProjectMode::kMasterStationPointMatch))
                    out.data.contextNotes.append(ReacceptanceStore::reportNotes(db,&out.error));
                db.rollback();
                return out;
            }
            MappingStore mappings;mappings.setDatabase(db);
            const auto points=out.error.isEmpty()?mappings.loadPointMappings(1,&out.error):QVector<PointMappingRecord>{};
            BackendVerificationStore backend;backend.setDatabase(db);
            const int log=out.error.isEmpty()?backend.latestLogRunId(1,&out.error):-1;
            if(out.error.isEmpty() && log>0)out.backendLog=backend.loadSnapshot(log,&out.error);
            // 最近点结果属于不同批次，专项只作为有明确来源的独立审计段，不附到点行。
            const int run=out.error.isEmpty()?backend.latestSoeRunId(1,&out.error):-1;
            if(out.error.isEmpty()&&run>0)out.soe=backend.loadSnapshot(run,&out.error);
            if(out.error.isEmpty() && out.soe.context.sourceKind=="STATION_AUTO_YX" && run>log)
                out.backendLog=out.soe;
            if(out.error.isEmpty()){
                QSettings info(QDir(directory).filePath("project_info.ini"),QSettings::IniFormat);
                data.station=info.value("Info/stationName").toString();data.manufacturer=info.value("Info/manufacturer").toString();data.createTime=info.value("Info/createTime").toString();
                data.title=QStringLiteral("站内远动校核验收报告");data.generatedTime=QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
                if(out.backendLog.context.sourceKind=="STATION_AUTO_YX")out.data=PointMatchReportBuilder::buildAutomatic(data,out.backendLog);
                else{
                    out.data=PointMatchReportBuilder::buildSnapshot(data,points,out.backendLog.state=="VERIFIED"?out.backendLog.results:QVector<BackendVerifyResult>{});
                    PointMatchReportBuilder::appendBackendLogEvidence(out.data,out.backendLog);
                    PointMatchReportBuilder::appendSoeEvidence(out.data,out.soe);
                }
                out.data.contextNotes.append(ReacceptanceStore::reportNotes(db,&out.error));
            }
            db.rollback();
        }
    }
    return out;
}
