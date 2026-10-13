#include "simulationpagestate.h"
#include "backendverificationstate.h"
#include "importpagestate.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include <QJsonObject>

QString SimulationPageState::captureSoeCheckpoint(const QString &sourceKind,const QVariantMap &batch)
{
    const auto runId=batch.value("runId").toString();
    if(m_preparedSoeSourceKind==sourceKind && m_preparedSoeRunId==runId){
        m_backend->setCaptureStage(QStringLiteral("%1 / %2").arg(batch.value("state").toString(),batch.value("stage").toString()));
        return {};
    }
    BackendVerificationContext context;
    context.sourceKind=sourceKind;context.sourceRunId=batch.value("runId").toString();
    context.operatorName=m_imports->accounts()->username();
    context.basis=QJsonObject::fromVariantMap({{"points",batch.value("points")},{"channels",batch.value("channels")},
        {"sequence",batch.value("sequence")},{"autoReset",batch.value("autoReset")},
        {"holdMs",batch.value("holdMs")},{"timeoutMs",batch.value("timeoutMs")},
        {"sourceTimeAllowanceMs",qint64(m_snapshot.parameters.timeToleranceSec)*1000}});
    for(const auto &value:batch.value("channels").toList())context.channels.append(value.toMap().value("channel").toInt());
    QHash<int,PointMappingRecord> mappings;
    for(const auto& point:m_snapshot.rows)mappings.insert(point.id,point);
    for(const auto &value:batch.value("points").toList()) {
        const int id=value.toMap().value("mappingId").toInt();
        const auto point=mappings.value(id);
        if(point.id>0 && point.rcdPointType==PointType::YX){
            context.mappings.append(point);context.expectedIoas.append(StationRemoteCheckPolicy::protocolIoa(point));
        }
    }
    const auto error=m_backend->beginSoeCapture(context);
    if(error.isEmpty()){m_preparedSoeSourceKind=sourceKind;m_preparedSoeRunId=runId;}
    m_backend->setCaptureStage(QStringLiteral("%1 / %2").arg(batch.value("state").toString(),batch.value("stage").toString()));
    return error;
}
