#pragma once
#include "store/pointdata/pointdatarecords.h"
#include "store/configuration/configurationtypes.h"
#include "pointmatch/common/core/ptmtypes.h"
#include <QVector>
#include <QFuture>
#include <QPromise>

// Execution consumes a frozen project snapshot; the host owns storage and session lifetime.
class StationRemoteCheckData
{
public:
    virtual ~StationRemoteCheckData() = default;
    virtual QVector<PointMappingRecord> mappings(int projectId) const = 0;
    virtual PointMatchConfig config(int projectId) const = 0;
    virtual bool save(const PtmResult &result, const PointAcceptanceMetadata &metadata) = 0;
    // Hosts with blocking storage override this with a task that owns its worker connection.
    virtual QFuture<bool> saveAsync(const PtmResult &result, const PointAcceptanceMetadata &metadata)
    {
        QPromise<bool> promise;
        promise.start();
        promise.addResult(save(result, metadata));
        promise.finish();
        return promise.future();
    }
};
