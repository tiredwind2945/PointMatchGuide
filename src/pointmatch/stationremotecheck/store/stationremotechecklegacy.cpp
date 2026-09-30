#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include "store/facade/dbmanager.h"

namespace {
class LegacyData final : public StationRemoteCheckData
{
public:
    QVector<PointMappingRecord> mappings(int id) const override { return DBManager::instance().loadPointMappings(id); }
    PointMatchConfig config(int id) const override { return DBManager::instance().loadPointMatchConfig(id); }
    bool save(const PtmResult &r, const PointAcceptanceMetadata &m) override {
        return DBManager::instance().updateMappingTestResult(r.mappingId, r.status, r.sent, r.recv, r.error, r.reason, m);
    }
};
}
StationRemoteCheckEngine::StationRemoteCheckEngine(PointMatchTransport *transport, QObject *parent)
    : StationRemoteCheckEngine(transport, std::make_shared<LegacyData>(), parent) {}
