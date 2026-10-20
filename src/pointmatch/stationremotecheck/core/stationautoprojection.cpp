#include "stationautoprojection.h"
#include "projectdata/pointtypes.h"
#include <QJsonArray>
#include <QJsonDocument>

void StationAutoProjection::reset(const BackendVerificationSnapshot &snapshot)
{
    m_mappings.clear();m_plans.clear();m_lifecycle.clear();m_capture.clear();m_results.clear();m_idsByIoa.clear();
    m_metadata=snapshot;
    // Do not retain the growing producer vectors: appending evidence must not
    // detach and copy the complete history on each committed batch.
    m_metadata.master.clear();m_metadata.lifecycle.clear();m_metadata.results.clear();
    m_metadata.context.mappings.clear();m_metadata.context.basis.remove("points");
    m_mappingErrors=StationAutoSummary::mappingErrors(snapshot.context);
    for(const auto &mapping:snapshot.context.mappings)if(mapping.masterPointType==PointType::YX){
        m_mappings.insert(mapping.masterPointId,mapping);
        m_idsByIoa[mapping.masterIoa].insert(mapping.masterPointId);
    }
    for(const auto &value:snapshot.context.basis.value("points").toArray()){
        const auto plan=value.toObject();m_plans[plan.value("masterId").toInt()]=plan;
    }
    indexResults(snapshot.lifecycle);indexCapture(snapshot.master);
    for(const auto &result:snapshot.results)m_results[result.ioa].append(result);
}
QSet<int> StationAutoProjection::indexResults(const QVector<BackendLifecycleEvent> &events)
{
    QSet<int> affected;
    for(const auto &event:events)if(event.action=="AUTO_RESULT"){
        const int id=QJsonDocument::fromJson(event.reason.toUtf8()).object().value("masterId").toInt();
        if(!m_mappings.contains(id))continue;
        m_lifecycle[id].append(event);affected.insert(id);
    }
    return affected;
}
QSet<int> StationAutoProjection::indexCapture(const QVector<MasterStationYxEvent> &events)
{
    QSet<int> affected;
    for(const auto &event:events){
        const auto ids=m_idsByIoa.constFind(int(event.ioa));
        if(ids==m_idsByIoa.cend())continue;
        m_capture[int(event.ioa)].append(event);affected.unite(*ids);
    }
    return affected;
}
QVector<StationAutoRow> StationAutoProjection::rows() const
{
    QSet<int> ids;
    for(auto it=m_mappings.cbegin();it!=m_mappings.cend();++it)ids.insert(it.key());
    return rows(ids);
}
QVector<StationAutoRow> StationAutoProjection::rows(const QSet<int> &ids) const
{
    auto snapshot=m_metadata;
    QJsonArray plans;QSet<int> ioas;
    for(int id:ids){
        const auto mapping=m_mappings.constFind(id);if(mapping==m_mappings.cend())continue;
        snapshot.context.mappings.append(*mapping);
        if(m_plans.contains(id))plans.append(m_plans.value(id));
        snapshot.lifecycle+=m_lifecycle.value(id);ioas.insert(mapping->masterIoa);
    }
    for(int ioa:ioas){snapshot.master+=m_capture.value(ioa);snapshot.results+=m_results.value(ioa);}
    snapshot.context.basis["points"]=plans;
    // Mapping ambiguity is a whole-run rule, even when projecting one point.
    return StationAutoSummary::rows(snapshot,m_mappingErrors);
}
QVector<StationAutoRow> StationAutoProjection::appendResults(const QVector<BackendLifecycleEvent> &events)
{
    return rows(indexResults(events));
}
QVector<StationAutoRow> StationAutoProjection::appendCapture(const QVector<MasterStationYxEvent> &events,const QString &state)
{
    const auto ids=indexCapture(events);
    if(m_metadata.state!=state){m_metadata.state=state;return rows();}
    return rows(ids);
}
