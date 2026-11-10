#include "reportpagestate.h"
#include "importpagestate.h"
#include "simulationpagestate.h"
#include "masterstationpointmatchstate.h"
#include "sequencemanualstate.h"
#include "preacceptancestate.h"
#include "pointmatch/common/core/projectmode.h"
#include <QtConcurrentRun>
#include <QDir>
#include <QStandardPaths>
#include <QTimer>
ReportPageState::ReportPageState(ImportPageState *imports):QObject(imports),m_imports(imports)
{
    connect(&m_reader,&QFutureWatcher<PointMatchReportSnapshot>::finished,this,[this]{
        m_reading=false;
        if(m_readGeneration==m_generation){m_snapshot=m_reader.result();m_message=m_snapshot.error;publish();}
        if(m_pending){m_pending=false;refresh();}else emit changed();
    });
    connect(&m_worker,&QFutureWatcher<PointMatchReportExportResult>::finished,this,[this]{
        m_working=false;const auto r=m_worker.result();m_message=r.error.isEmpty()?(r.path.isEmpty()?QStringLiteral("完整性校验通过：文件摘要与本机封存审计一致。"):QStringLiteral("报告已封存，完整性清单与本机审计均已保存。")):r.error;
        if(!r.path.isEmpty())m_exportedPath=r.path;emit changed();
    });
    // Navigation needs a saved report snapshot even before the report page is entered.
    connect(imports,&ImportPageState::projectChanged,this,[this]{m_selectedRun=0;invalidate();QTimer::singleShot(0,this,&ReportPageState::refresh);});
    connect(imports,&ImportPageState::busyChanged,this,[this]{
        const bool importing=m_imports->importing();
        if(importing && !m_importWasActive)invalidate();
        if(!importing && m_importWasActive)QTimer::singleShot(0,this,&ReportPageState::refresh);
        m_importWasActive=importing;emit changed();
    });
    const auto activityChanged=[this]{
        const bool active=m_imports->pointMatchBusy();if(active==m_simulationBusy)return;m_simulationBusy=active;
        if(active)invalidate();else QTimer::singleShot(0,this,&ReportPageState::refresh);
    };
    connect(qobject_cast<SimulationPageState*>(imports->simulation()),&SimulationPageState::changed,this,activityChanged);
    connect(qobject_cast<MasterStationPointMatchState*>(imports->masterPointMatch()),&MasterStationPointMatchState::changed,this,activityChanged);
    connect(qobject_cast<PreAcceptanceState*>(imports->preAcceptance()),&PreAcceptanceState::changed,this,activityChanged);
    connect(qobject_cast<SequenceManualState*>(imports->sequenceManual()),&SequenceManualState::changed,this,activityChanged);
}
ReportPageState::~ReportPageState(){m_reader.waitForFinished();m_worker.waitForFinished();}
QString ReportPageState::configPath()const{return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).filePath("config.db");}
bool ReportPageState::canExport()const{return m_imports->accounts()->canOperate()&&!busy()&&!m_imports->busy()&&!m_imports->pointMatchBusy()&&m_snapshot.error.isEmpty()&&!m_snapshot.data.rows.isEmpty()
    &&(m_snapshot.backendLog.context.sourceKind!="STATION_AUTO_YX" || (m_snapshot.backendLog.state=="VERIFIED" && m_snapshot.backendLog.checkRevisionId>0));}
QVariantMap ReportPageState::summary()const{
    const auto&d=m_snapshot.data;
    return {{"mode",d.mode},{"runId",d.mode=="master_station_simulation"?m_snapshot.preAcceptanceRun.id:d.mode=="master_station_point_match"?m_snapshot.masterStationRun.id:m_snapshot.sequenceRun.id},{"runState",d.runState},{"project",d.projectName},{"title",d.title},{"generated",d.generatedTime},{"total",d.total},{"executed",d.executed},{"pass",d.pass},{"fail",d.fail},{"unexecuted",d.unexecuted},{"rate",d.executed?QString::number(d.rate,'f',1)+"%":QStringLiteral("—")},{"backendPass",d.backendPass},{"backendSuspect",d.backendSuspect},{"backendMissing",d.backendNotFound},{"visible",m_model.rowCount()},{"count",d.rows.size()},
        {"soeStatus",d.soe.status},{"soeSourceKind",d.soe.sourceKind},{"soeSourceRunId",d.soe.sourceRunId},{"soeRunId",d.soe.runId},
        {"soeState",d.soe.runState},{"soeReason",d.soe.reason},{"soeToleranceMs",d.soe.toleranceMs},
        {"soeCheckRevisionId",d.soe.checkRevisionId},{"soeHistoryRevisionId",d.soe.historyRevisionId},{"soeSourceSha256",d.soe.sourceSha256},
        {"soePass",d.soe.pass},{"soeSuspect",d.soe.suspect},{"soeMissing",d.soe.missing},
        {"backendLogRunId",d.backendLog.runId},{"backendLogState",d.backendLog.runState},
        {"backendLogCheckKind",d.backendLog.checkKind},{"backendLogToleranceMs",d.backendLog.toleranceMs},
        {"stationAutomatic",m_snapshot.backendLog.context.sourceKind=="STATION_AUTO_YX"},
        {"stationOutputCycle",m_snapshot.backendLog.context.basis.value("outputSequence").toString()=="0-1-0"},
        {"backendLogSourceFile",d.backendLog.sourceFile},
        {"soeMasterCount",d.soe.masterRows.size()},{"soeHistoryCount",d.soe.historyRows.size()},{"soeResultCount",d.soe.resultRows.size()}};
}
void ReportPageState::publish(){m_model.setReport(m_snapshot.data);emit changed();}
void ReportPageState::invalidate(){m_imports->accounts()->invalidate(this);++m_generation;m_snapshot={};m_detail.clear();m_exportedPath.clear();m_message.clear();publish();}
void ReportPageState::setActive(bool active){m_active=active;if(active)refresh();}
void ReportPageState::refresh(){
    if(m_imports->accounts()->locked())return;
    if(m_working)return;
    if(m_imports->importing()||m_imports->pointMatchBusy()){m_message=QStringLiteral("任务执行中，结束后自动刷新已保存结果。");emit changed();return;}
    if(m_reading){m_pending=true;return;}
    if(!m_imports->hasProject()){m_pending=false;invalidate();m_message=QStringLiteral("请先打开工程。");emit changed();return;}
    m_pending=false;m_reading=true;m_readGeneration=m_generation;const auto directory=m_imports->projectDirectory();
    const int run=m_selectedRun;
    m_reader.setFuture(QtConcurrent::run([directory,run]{return PointMatchReportReader::readCommitted(directory,run);}));emit changed();
}
void ReportPageState::exportReport(const QUrl &destination, int scope){
    if(destination.isEmpty()||!canExport())return;
    if(!destination.isLocalFile()){m_message=QStringLiteral("请选择本地保存路径。");emit changed();return;}
    if(!m_imports->accounts()->authorize(this,"SIGN_REPORT",QStringLiteral("签署并导出报告：")+destination.toLocalFile(),[this,destination,scope]{exportReport(destination,scope);}))return;
    const auto user=m_imports->accounts()->identity();
    const auto data=m_snapshot;const auto config=configPath();m_working=true;
    m_worker.setFuture(QtConcurrent::run([data,destination,config,user,scope]{return PointMatchReportExport::writeSnapshotForUser(data,destination.toLocalFile(),config,user,scope);}));emit changed();
}
void ReportPageState::verifyReport(const QUrl &path){
    if(!m_imports->accounts()->check(true))return;
    if(path.isEmpty()||busy())return;if(!path.isLocalFile()){m_message=QStringLiteral("请选择本地报告文件。");emit changed();return;}
    m_working=true;const auto config=configPath();
    m_worker.setFuture(QtConcurrent::run([path,config]{PointMatchReportExportResult r;r.error=PointMatchReportExport::verify(path.toLocalFile(),config);return r;}));emit changed();
}
void ReportPageState::filter(int status,const QString&type,const QString&search){m_model.filter(status,type,search);emit changed();}
void ReportPageState::showDetails(int row){m_detail=m_model.details(row);emit changed();}
void ReportPageState::showSoeDetails(){
    const auto &soe=m_snapshot.data.soe;
    QStringList lines{QStringLiteral("SOE 专项结论：")+soe.status,QStringLiteral("来源：")+soe.sourceKind+" / "+soe.sourceRunId,
        QStringLiteral("核对轮次：")+QString::number(soe.runId)+" / "+soe.runState,QStringLiteral("操作员：")+soe.operatorName,
        QStringLiteral("后台日志：")+soe.sourceFile,QStringLiteral("规则：")+soe.checkKind+QStringLiteral("，源时标误差 ±%1 ms，名称阈值 %2，候选窗 %3 s").arg(soe.toleranceMs).arg(soe.nameThreshold).arg(soe.windowSeconds),soe.reason};
    lines<<QStringLiteral("文件SHA-256：")+soe.sourceSha256<<QStringLiteral("日志修订ID：")+QString::number(soe.historyRevisionId)
        <<QStringLiteral("核对修订ID：")+QString::number(soe.checkRevisionId)<<QStringLiteral("核对人：")+soe.checkedBy<<QStringLiteral("核对时间：")+soe.checkedAt
        <<QStringLiteral("当时源事件数：")+QString::number(soe.sourceEventCount);
    const auto append=[&lines](const QString &title,const QStringList &headers,const QVector<QStringList> &rows){
        lines.append(title);
        for(const auto &row:rows){QStringList cells;for(int i=0;i<headers.size();++i)cells.append(headers[i]+QStringLiteral("：")+row.value(i));lines.append(cells.join(QStringLiteral("；")));}
    };
    append(QStringLiteral("事件级核对"),soe.resultHeaders,soe.resultRows);
    append(QStringLiteral("104 实收 SOE 原始事件"),soe.masterHeaders,soe.masterRows);
    append(QStringLiteral("后台原始日志"),soe.historyHeaders,soe.historyRows);
    append(QStringLiteral("日志修订台账"),soe.historyRevisionHeaders,soe.historyRevisionRows);
    append(QStringLiteral("核对修订台账"),soe.checkRevisionHeaders,soe.checkRevisionRows);
    append(QStringLiteral("采集与继验全过程审计"),soe.lifecycleHeaders,soe.lifecycleRows);
    append(QStringLiteral("全部历史日志原文"),soe.historicalLogHeaders,soe.historicalLogRows);
    append(QStringLiteral("全部历史核对结果"),soe.historicalResultHeaders,soe.historicalResultRows);
    append(QStringLiteral("全过程原始源事件"),soe.masterHeaders,soe.allMasterRows);
    lines.append(QStringLiteral("冻结依据："));lines.append(soe.basis);m_detail=lines.join('\n');emit changed();
}

QVariantList ReportPageState::runs()const {
    QVariantList out;for(const auto &r:m_snapshot.masterStationRuns)out.append(QVariantMap{{"id",r.id},{"title",QStringLiteral("主厂站任务 %1 · %2 · %3").arg(r.id).arg(r.startedAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"),r.state)}});for(const auto &r:m_snapshot.preAcceptanceRuns)out.append(QVariantMap{{"id",r.id},{"title",QStringLiteral("预验收批次 %1 · %2 · %3").arg(r.id).arg(r.startedAt.toString("yyyy-MM-dd HH:mm:ss"),r.state)}});for(const auto &r:m_snapshot.runs)out.append(QVariantMap{{"id",r.id},{"title",QStringLiteral("批次 %1 · %2 · %3").arg(r.id).arg(r.startedAt.toString("yyyy-MM-dd HH:mm:ss"),r.state)}});return out;
}
void ReportPageState::selectRun(int id){
    if(id<=0 || m_working || m_imports->accounts()->locked() || id==m_selectedRun)return;
    bool found=false;for(const auto &r:m_snapshot.masterStationRuns)if(r.id==id)found=true;for(const auto &r:m_snapshot.preAcceptanceRuns)if(r.id==id)found=true;for(const auto &r:m_snapshot.runs)if(r.id==id)found=true;
    if(!found)return;m_selectedRun=id;++m_generation;refresh();
}
