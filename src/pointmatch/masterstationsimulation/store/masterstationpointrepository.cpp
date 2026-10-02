#include "masterstationpointrepository.h"
#include "store/metadata/projectstore.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

MasterStationPointSnapshot MasterStationPointRepository::read(const QString &directory)
{
    MasterStationPointSnapshot result;
    const QString path = QDir(directory).filePath(QStringLiteral("project.db"));
    if (!QFileInfo(path).isFile()) {
        result.error = QStringLiteral("工程数据库不存在。"); return result;
    }
    const QString connection = QStringLiteral("master-monitor-") + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000"));
        if (!db.open() || !db.transaction()) result.error = db.lastError().text();
        else {
            ProjectStore projects; projects.setDatabase(db);
            const auto metadata = projects.readProjectMetadata(&result.error);
            if (result.error.isEmpty() && metadata.value("mode").toString() != "master_station_simulation")
                result.error = QStringLiteral("此工程不是主站模拟模式。");
            QMap<int, QVariantMap> current;
            if (result.error.isEmpty()) {
                const auto files = projects.getProjectFiles(0, &result.error);
                for (const auto &file : files) {
                    const int fileType = file.value("file_type").toInt();
                    if (fileType != 4 || file.value("is_current").toInt() != 1) continue;
                    if (current.contains(fileType)) {
                        result.error = QStringLiteral("工程点表存在多个当前版本。"); break;
                    }
                    current.insert(fileType, file);
                }
            }
            if (result.error.isEmpty()) {
                if (!current.contains(4)) result.error = QStringLiteral("请在数据导入页导入主站点表。");
                else {
                    result.fileType = 4;
                    result.source = QStringLiteral("工程主站点表 · ") + current.value(4).value("file_name").toString();
                    QSqlQuery query(db);
                    // Only 10001 rows are needed to diagnose the monitor's 10000-point limit.
                    const QString sql = QStringLiteral("SELECT point_type,ioa,name FROM master_point ORDER BY point_type,master_point_no,id LIMIT 10001");
                    if (!query.exec(sql)) result.error = query.lastError().text();
                    else {
                        while (query.next()) result.points.append({query.value(0).toInt(), query.value(1).toLongLong(), query.value(2).toString()});
                        if (query.lastError().isValid()) result.error = query.lastError().text();
                    }
                }
            }
            db.rollback();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    if (!result.error.isEmpty()) result.points.clear();
    return result;
}
