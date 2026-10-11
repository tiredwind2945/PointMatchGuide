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
bool ReportPageState::canExport()const{return m_imports->accounts()->canOperate()&&!busy()&&!m_imports->busy()&&!m_imports->pointMatchBusy()&&m_snapshot.error.isEmpty()&&!m_snapshot.data.rows.isEmpty();}
QVariantMap ReportPageState::summary()const{
    const auto&d=m_snapshot.data;
    return {{"mode",d.mode},{"runId",d.mode=="master_station_simulation"?m_snapshot.preAcceptanceRun.id:m_snapshot.sequenceRun.id},{"runState",d.runState},{"project",d.projectName},{"title",d.title},{"generated",d.generatedTime},{"total",d.total},{"executed",d.executed},{"pass",d.pass},{"fail",d.fail},{"unexecuted",d.unexecuted},{"rate",d.executed?QString::number(d.rate,'f',1)+"%":QStringLiteral("—")},{"backendPass",d.backendPass},{"backendSuspect",d.backendSuspect},{"backendMissing",d.backendNotFound},{"visible",m_model.rowCount()},{"count",d.rows.size()}};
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
void ReportPageState::exportReport(const QUrl &destination){
    if(destination.isEmpty()||!canExport())return;
    if(!destination.isLocalFile()){m_message=QStringLiteral("请选择本地保存路径。");emit changed();return;}
    if(!m_imports->accounts()->authorize(this,"SIGN_REPORT",QStringLiteral("签署并导出报告：")+destination.toLocalFile(),[this,destination]{exportReport(destination);}))return;
    const auto user=m_imports->accounts()->identity();
    const auto data=m_snapshot;const auto config=configPath();m_working=true;
    m_worker.setFuture(QtConcurrent::run([data,destination,config,user]{return PointMatchReportExport::writeSnapshotForUser(data,destination.toLocalFile(),config,user);}));emit changed();
}
void ReportPageState::verifyReport(const QUrl &path){
    if(!m_imports->accounts()->check(true))return;
    if(path.isEmpty()||busy())return;if(!path.isLocalFile()){m_message=QStringLiteral("请选择本地报告文件。");emit changed();return;}
    m_working=true;const auto config=configPath();
    m_worker.setFuture(QtConcurrent::run([path,config]{PointMatchReportExportResult r;r.error=PointMatchReportExport::verify(path.toLocalFile(),config);return r;}));emit changed();
}
void ReportPageState::filter(int status,const QString&type,const QString&search){m_model.filter(status,type,search);emit changed();}
void ReportPageState::showDetails(int row){m_detail=m_model.details(row);emit changed();}

QVariantList ReportPageState::runs()const {
    QVariantList out;for(const auto &r:m_snapshot.preAcceptanceRuns)out.append(QVariantMap{{"id",r.id},{"title",QStringLiteral("预验收批次 %1 · %2 · %3").arg(r.id).arg(r.startedAt.toString("yyyy-MM-dd HH:mm:ss"),r.state)}});for(const auto &r:m_snapshot.runs)out.append(QVariantMap{{"id",r.id},{"title",QStringLiteral("批次 %1 · %2 · %3").arg(r.id).arg(r.startedAt.toString("yyyy-MM-dd HH:mm:ss"),r.state)}});return out;
}
void ReportPageState::selectRun(int id){
    if(id<=0 || m_working || m_imports->accounts()->locked() || id==m_selectedRun)return;
    bool found=false;for(const auto &r:m_snapshot.preAcceptanceRuns)if(r.id==id)found=true;for(const auto &r:m_snapshot.runs)if(r.id==id)found=true;
    if(!found)return;m_selectedRun=id;++m_generation;refresh();
}
