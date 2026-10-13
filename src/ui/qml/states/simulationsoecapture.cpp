#include "simulationpagestate.h"
#include "backendverificationstate.h"
#include "importpagestate.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include <QJsonObject>

QString SimulationPageState::captureSoeCheckpoint(const QString &sourceKind,const QVariantMap &batch)
{
    BackendVerificationContext context;
    context.sourceKind=sourceKind;context.sourceRunId=batch.value("runId").toString();
    context.operatorName=m_imports->accounts()->username();
    context.basis=QJsonObject::fromVariantMap({{"points",batch.value("points")},{"channels",batch.value("channels")},
        {"sequence",batch.value("sequence")},{"autoReset",batch.value("autoReset")},
        {"holdMs",batch.value("holdMs")},{"timeoutMs",batch.value("timeoutMs")},
        {"sourceTimeAllowanceMs",qint64(m_snapshot.parameters.timeToleranceSec)*1000}});
    for(const auto &value:batch.value("channels").toList())context.channels.append(value.toMap().value("channel").toInt());
    for(const auto &value:batch.value("points").toList()) {
        const int id=value.toMap().value("mappingId").toInt();
        for(const auto &point:m_snapshot.rows)if(point.id==id && point.rcdPointType==PointType::YX) {
            context.mappings.append(point);context.expectedIoas.append(StationRemoteCheckPolicy::protocolIoa(point));break;
        }
    }
    const auto error=m_backend->beginSoeCapture(context);
    m_backend->setCaptureStage(QStringLiteral("%1 / %2").arg(batch.value("state").toString(),batch.value("stage").toString()));
    return error;
}
