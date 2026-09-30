#pragma once
#include "pointmatch/stationremotecheck/core/stationremotecheckdata.h"

struct StationRemoteCheckSnapshot {
    QVector<PointMappingRecord> rows;
    PointMatchConfig parameters;
    QString directory;
    QString channelDescription;
    QString operatorName = QStringLiteral("本地操作员");
    QString error;
};
class StationRemoteCheckRepository final : public StationRemoteCheckData
{
public:
    static StationRemoteCheckSnapshot read(const QString &directory);
    explicit StationRemoteCheckRepository(StationRemoteCheckSnapshot snapshot);
    QVector<PointMappingRecord> mappings(int) const override;
    PointMatchConfig config(int) const override;
    bool save(const PtmResult &, const PointAcceptanceMetadata &) override;
private:
    StationRemoteCheckSnapshot m_snapshot;
};
