#include "bayrepository.h"
#include "baystore.h"
#include "mappingstore.h"
#include "pointtablestore.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "projectdata/pointtypes.h"
#include <QDir>
#include <QHash>
#include <QLockFile>
#include <QSqlError>

namespace {
QString readMode(const QSqlDatabase &db, BayPointSource source)
{
    ProjectStore projects; projects.setDatabase(db);
    QString error;
    const auto metadata = projects.readProjectMetadata(&error);
    if (!error.isEmpty()) return error;
    const auto mode = metadata.value("mode").toString();
    if ((mode != "station_remote_check" && mode != "master_station_point_match" && mode != "master_station_simulation")
        || (source != BayPointSource::Rcd && source != BayPointSource::Master))
        return QStringLiteral("工程模式或间隔点表来源无效，请刷新工程后重选。");
    return {};
}
template<typename Work>
QString write(const QString &directory, Work work)
{
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return QStringLiteral("工程正在导入或验收，不能修改间隔归属。");
    ProjectDatabase connection(directory, false);
    if (!connection.error().isEmpty()) return connection.error();
    auto db = connection.database();
    if (!db.transaction()) return db.lastError().text();
    BayStore store; store.setDatabase(db);
    QString error;
    if (store.validateSchema(&error)) error = readMode(db, BayPointSource::Rcd);
    if (error.isEmpty()) error = work(db, store);
    if (error.isEmpty() && !db.commit()) error = db.lastError().text();
    if (!error.isEmpty()) db.rollback();
    return error;
}
}

BaySnapshot BayRepository::read(const QString &directory, BayPointSource source)
{
    BaySnapshot result; result.source = source;
    ProjectDatabase connection(directory, true);
    result.error = connection.error();
    if (!result.error.isEmpty()) return result;
    auto db = connection.database();
    if (!db.transaction()) { result.error = db.lastError().text(); return result; }
    result.error = readMode(db, source);
    ProjectStore projects; projects.setDatabase(db);
    if (result.error.isEmpty()) result.mode = projects.readProjectMetadata(&result.error).value("mode").toString();
    BayStore store; store.setDatabase(db);
    if (result.error.isEmpty()) result.bays = store.loadBays(1, &result.error);
    PointTableStore points; points.setDatabase(db);
    if (result.error.isEmpty() && source == BayPointSource::Master) {
        const auto rows = points.loadAllMasterPoints(&result.error);
        for (const auto &point : rows) {
            if (point.projectId != 1) { result.error = QStringLiteral("主站点表包含其他工程的点，不能维护归属。"); break; }
            result.points.append({point.id, point.pointType, point.masterPointNo,
                normalize104Ioa(point.pointType, point.ioa), point.name, point.bayId, point.bayName,
                point.bayId > 0 ? QStringLiteral("MASTER_EXPLICIT") : QString()});
        }
    } else if (result.error.isEmpty()) {
        const auto rows = points.loadAllRcdPoints(&result.error);
        MappingStore mappings; mappings.setDatabase(db);
        QHash<int, PointMappingRecord> byRcd;
        if (result.error.isEmpty())
            for (const auto &mapping : mappings.loadPointMappings(1, &result.error)) byRcd[mapping.rcdPointId] = mapping;
        for (const auto &point : rows) {
            if (point.projectId != 1) { result.error = QStringLiteral("RCD 点表包含其他工程的点，不能维护归属。"); break; }
            const auto mapping = byRcd.value(point.id);
            const bool explicitBay = point.bayId > 0;
            result.points.append({point.id, point.pointType, point.pointNo,
                normalize104Ioa(point.pointType, point.pointNo),
                point.description.isEmpty() ? point.name : point.description,
                explicitBay ? point.bayId : mapping.bayId,
                explicitBay ? point.bayName : mapping.bayName,
                explicitBay ? QStringLiteral("RCD_EXPLICIT") : mapping.baySource});
        }
    }
    db.rollback();
    if (!result.error.isEmpty()) { result.bays.clear(); result.points.clear(); }
    return result;
}

BayWriteResult BayRepository::create(const QString &directory, const QString &fullName)
{
    BayWriteResult result;
    result.error = write(directory, [&](const QSqlDatabase &, BayStore &store) {
        QString error;
        result.bayId = store.saveBay(1, fullName, &error);
        return error;
    });
    if (!result.error.isEmpty()) result.bayId = 0;
    return result;
}

QString BayRepository::assign(const QString &directory, BayPointSource source,
    const QVector<int> &pointIds, int bayId)
{
    return write(directory, [&](const QSqlDatabase &db, BayStore &store) {
        QString error = readMode(db, source);
        if (error.isEmpty()) store.assign(1, source, pointIds, bayId, &error);
        return error;
    });
}
