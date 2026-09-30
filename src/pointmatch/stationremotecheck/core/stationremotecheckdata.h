#pragma once
#include "store/pointdata/pointdatarecords.h"
#include "store/configuration/configurationtypes.h"
#include "pointmatch/common/core/ptmtypes.h"
#include <QVector>

// Execution consumes a frozen project snapshot; the host owns storage and session lifetime.
class StationRemoteCheckData
{
public:
    virtual ~StationRemoteCheckData() = default;
    virtual QVector<PointMappingRecord> mappings(int projectId) const = 0;
    virtual PointMatchConfig config(int projectId) const = 0;
    virtual bool save(const PtmResult &result, const PointAcceptanceMetadata &metadata) = 0;
};
