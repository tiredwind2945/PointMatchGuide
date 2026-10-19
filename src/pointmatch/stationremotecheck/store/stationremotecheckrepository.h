#pragma once
#include "pointmatch/stationremotecheck/core/stationremotecheckdata.h"
#include <QSet>
#include <QMap>
#include <QVariantMap>

struct StationRemoteCheckSnapshot {
    QVector<PointMappingRecord> rows;
    QVector<PointMappingRecord> masterRows;
    QHash<int, QVariantList> childChoices;
    QHash<int, int> selectedChildren;
    PointMatchConfig parameters;
    QString directory;
    QString channelDescription;
    QVariantList files;
    QSet<int> communicationMappingIds;
    QSet<int> ordinaryYxMappingIds;
    QSet<int> invertedYxMappingIds;
    QMap<int, QVariantMap> composites;
    QVector<PointMappingRecord> protocolPoints;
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
