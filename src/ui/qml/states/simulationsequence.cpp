#include "simulationpagestate.h"
#include "importpagestate.h"
#include "reportpagestate.h"
#include "backendverificationstate.h"
#include "pointmatch/stationremotecheck/store/yxbatchstore.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

void SimulationPageState::startSequence(const QString& kind,int holdMs,int timeoutMs,double offset,double tolerance,const QString& runId)
{
    if(!m_ready || !supported() || busy() || m_loading || m_imports->busy()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting()
        || !m_imports->accounts()->canOperate() || m_imports->accounts()->locked())return;
    const QVariantMap settings{{"kind",kind},{"holdMs",holdMs},{"timeoutMs",timeoutMs},{"offset",offset},{"tolerance",tolerance}};
    QVariantMap previous;auto ids=selectedMappingIds();
    if(kind=="COMM"){ids.clear();for(const auto& p:m_snapshot.rows)if(m_snapshot.communicationMappingIds.contains(p.id))ids.append(p.id);}
    if(!runId.isEmpty()){
        previous=YxBatchStore::read(m_snapshot.directory,runId,&m_message);
        if(previous.isEmpty() || !m_message.isEmpty()){emit changed();return;}
        ids.clear();for(const auto& p:previous.value("points").toList())ids.append(p.toMap().value("mappingId").toInt());
    }
    QVariantList points;
    for(int id:ids){
        PointMappingRecord point;for(const auto& p:m_snapshot.rows)if(p.id==id){point=p;break;}
        if((kind=="COMM" && !m_snapshot.communicationMappingIds.contains(id))
            || (kind=="YX" && (!m_snapshot.ordinaryYxMappingIds.contains(id) || !StationRemoteCheckPolicy::hasRcdScdMapping(point)))
            || (kind=="YC" && (!StationRemoteCheckPolicy::hasRcdScdMapping(point) || point.rcdPointType!=2))){m_message=QStringLiteral("点集包含与策略不匹配的点。遥测请仅勾选已映射遥测；通讯策略使用工程全部可执行正极性网络告警点。");emit changed();return;}
        QVariantMap basis{{"mappingId",point.id},{"bayId",point.bayId},{"bayName",point.bayName},{"baySource",point.baySource},{"type",point.rcdPointType},{"ioa",StationRemoteCheckPolicy::protocolIoa(point)},
            {"pointNo",point.rcdPointNo},{"reference",kind=="COMM"?point.rcdReference.trimmed():point.scdReference},
            {"name",point.rcdPointName},{"ied",point.iedName},{"rcdId",point.rcdPointId},{"scdId",point.scdPointId},
            {"rcdReference",point.rcdReference},{"files",m_snapshot.files},{"ratio",point.masterRatio>0?point.masterRatio:1.0}};
        if(kind=="YX")basis["inverted"]=m_snapshot.invertedYxMappingIds.contains(point.id);
        points.append(QJsonDocument(QJsonObject::fromVariantMap(basis)).object().toVariantMap());
    }
    m_message=StationSequence::validate(points,m_transport->acceptanceChannels(),settings);
    if(!m_message.isEmpty()){emit changed();return;}
    if(!m_imports->accounts()->authorize(this,"START_STATION_SEQUENCE",QStringLiteral("%1策略：%2 点；将改变现场网络/点值，停止不自动恢复。")
        .arg(kind=="COMM"?QStringLiteral("通讯中断"):kind=="YX"?QStringLiteral("全点遥信"):QStringLiteral("遥测自动")).arg(points.size()),
        [this,kind,holdMs,timeoutMs,offset,tolerance,runId]{startSequence(kind,holdMs,timeoutMs,offset,tolerance,runId);}))return;
    m_lock=std::make_unique<QLockFile>(QDir(m_snapshot.directory).filePath(".qmlimport.lock"));m_lock->setStaleLockTime(0);
    if(!m_lock->tryLock(0)){m_lock.reset();m_message=QStringLiteral("工程被其他任务占用。");emit changed();return;}
    if(!runId.isEmpty()){
        previous=YxBatchStore::read(m_snapshot.directory,runId,&m_message);
        if(previous.isEmpty() || !m_message.isEmpty()){m_lock.reset();emit changed();return;}
    }
    const auto path=m_snapshot.directory;
    m_sequence=std::make_unique<StationSequence>(m_transport,[this,path](const QVariantMap& snapshot){
        const auto error=YxBatchStore::save(path,snapshot,{});
        if(!error.isEmpty() || snapshot.value("sequence").toMap().value("kind")=="YC")return error;
        return captureSoeCheckpoint(QStringLiteral("STATION_SEQUENCE"),snapshot);
    });
    connect(m_sequence.get(),&StationSequence::changed,this,[this]{m_message=m_sequence->message();m_progress=m_message;emit changed();});
    connect(m_sequence.get(),&StationSequence::finished,this,[this]{
        const auto snapshot=m_sequence->snapshot();const bool pass=snapshot.value("state")=="COMPLETED";
        if(snapshot.value("sequence").toMap().value("kind")!="YC")m_backend->finishSoeCapture(pass,m_sequence->message());
        for(const auto& v:snapshot.value("points").toList()){
            const auto p=v.toMap();PtmResult result;result.mappingId=p.value("mappingId").toInt();result.name=p.value("name").toString();result.status=pass?"PASS":"FAIL";
            result.sent=snapshot.value("sequence").toMap().value("kind")=="COMM"?QStringLiteral("通讯中断"):snapshot.value("sequence").toMap().value("kind")=="YX"?QStringLiteral("全点遥信"):QStringLiteral("遥测自动");result.reason=m_sequence->message();m_model.apply(result);
        }
        m_pass=pass?m_roundTotal:0;m_fail=pass?0:m_roundTotal;m_model.endSession();if(!m_backend->executing())m_lock.reset();m_strategyBatches=YxBatchStore::list(m_snapshot.directory);event(m_sequence->message());emit changed();
        if(m_stopServicesWanted)stopServices();
    });
    m_pass=m_fail=0;m_roundTotal=ids.size();m_model.beginSession(ids);
    if(!m_sequence->start(points,m_transport->acceptanceChannels(),settings,m_imports->accounts()->username(),previous)){
        m_model.endSession();m_lock.reset();m_message=m_sequence->message();
    }
    emit changed();
}
