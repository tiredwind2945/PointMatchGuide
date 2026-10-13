#pragma once

#include "pointmatch/stationremotecheck/core/stationremotecheckdata.h"
#include <memory>

class StationRemoteCheckAsyncData final : public StationRemoteCheckData
{
public:
    explicit StationRemoteCheckAsyncData(std::shared_ptr<StationRemoteCheckData> data);
    QVector<PointMappingRecord> mappings(int projectId) const override;
    PointMatchConfig config(int projectId) const override;
    bool save(const PtmResult &, const PointAcceptanceMetadata &) override;
    QFuture<bool> saveAsync(const PtmResult &, const PointAcceptanceMetadata &) override;
private:
    std::shared_ptr<StationRemoteCheckData> m_data;
};
