#include "stationremotecheckrepository.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QUuid>
#include <QHash>
#include <QUrl>
#include <cmath>

StationRemoteCheckSnapshot StationRemoteCheckRepository::read(const QString &directory)
{
    StationRemoteCheckSnapshot s; s.directory = directory;
    if (!QFileInfo(QDir(directory).filePath("project.db")).isFile()) { s.error = QStringLiteral("请先打开工程。"); return s; }
    const QString name = "qml-simulation-read-" + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(QDir(directory).filePath("project.db"));
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open() || !db.transaction()) s.error = db.lastError().text();
        else {
            ProjectStore project; project.setDatabase(db); project.readProjectMetadata(&s.error);
            MappingStore mapping; mapping.setDatabase(db);
            const auto links = s.error.isEmpty() ? mapping.loadPointMappings(1, &s.error) : QVector<PointMappingRecord>{};
            PointTableStore points; points.setDatabase(db);
            const auto rcd = s.error.isEmpty() ? points.loadAllRcdPoints(&s.error) : QVector<RcdPointRecord>{};
            PointMatchConfigStore config; config.setDatabase(db);
            if (s.error.isEmpty()) s.parameters = config.load(1, &s.error);
            QHash<int, PointMappingRecord> byRcd;
            for (const auto &m : links) {
                if (!m.rcdPointId) continue;
                if (byRcd.contains(m.rcdPointId)) { s.error = QStringLiteral("存在重复 RCD 映射，请先修复关联。"); break; }
                byRcd.insert(m.rcdPointId, m);
            }
            for (const auto &p : rcd) {
                auto row = byRcd.value(p.id);
                row.rcdPointId = p.id; row.rcdPointNo = p.pointNo; row.rcdPointType = p.pointType;
                row.rcdPointName = p.description.isEmpty() ? p.name : p.description; row.rcdReference = p.reference;
                s.rows.append(row);
            }
            const auto &c = s.parameters;
            if (s.error.isEmpty() && (c.timeoutMs < 1 || c.timeoutMs > 600000 || c.retryCount < 0 || c.retryCount > 100
                || c.sendIntervalMs < 0 || c.sendIntervalMs > 600000 || c.timeToleranceSec < 0
                || !std::isfinite(c.ycErrorThresholdPct) || c.ycErrorThresholdPct < 0))
                s.error = QStringLiteral("工程对点参数无效，请修复配置。");
            db.rollback();
        }
    }
    QSqlDatabase::removeDatabase(name);
    if (!s.error.isEmpty()) s.rows.clear();
    return s;
}
StationRemoteCheckRepository::StationRemoteCheckRepository(StationRemoteCheckSnapshot snapshot) : m_snapshot(std::move(snapshot)) {}
QVector<PointMappingRecord> StationRemoteCheckRepository::mappings(int) const { return m_snapshot.rows; }
PointMatchConfig StationRemoteCheckRepository::config(int) const { return m_snapshot.parameters; }
bool StationRemoteCheckRepository::save(const PtmResult &r, const PointAcceptanceMetadata &metadata)
{
    const QString name = "qml-simulation-save-" + QUuid::createUuid().toString();
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        auto url=QUrl::fromLocalFile(QDir(m_snapshot.directory).filePath("project.db")); url.setQuery("mode=rw");
        db.setDatabaseName(url.toString(QUrl::FullyEncoded));
        db.setConnectOptions("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=1000");
        if (db.open()) {
            MappingStore store; store.setDatabase(db);
            auto completed=metadata;
            completed.acceptorName=m_snapshot.operatorName;
            if(!m_snapshot.channelDescription.isEmpty()) completed.channelResults.prepend(m_snapshot.channelDescription+QStringLiteral("；"));
            ok = store.updateMappingTestResult(r.mappingId, r.status, r.sent, r.recv, r.error, r.reason, completed);
        }
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}
