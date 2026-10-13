#include "stationremotecheckasyncdata.h"
#include <QtConcurrentRun>

StationRemoteCheckAsyncData::StationRemoteCheckAsyncData(std::shared_ptr<StationRemoteCheckData> data)
    : m_data(std::move(data))
{
}
QVector<PointMappingRecord> StationRemoteCheckAsyncData::mappings(int projectId) const
{
    return m_data->mappings(projectId);
}
PointMatchConfig StationRemoteCheckAsyncData::config(int projectId) const
{
    return m_data->config(projectId);
}
bool StationRemoteCheckAsyncData::save(const PtmResult &result, const PointAcceptanceMetadata &metadata)
{
    return m_data->save(result, metadata);
}
QFuture<bool> StationRemoteCheckAsyncData::saveAsync(const PtmResult &result, const PointAcceptanceMetadata &metadata)
{
    return QtConcurrent::run([data = m_data, result, metadata] { return data->save(result, metadata); });
}
