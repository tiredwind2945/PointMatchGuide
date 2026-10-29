#include "communicationpointrepository.h"
#include "store/metadata/projectstore.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QUuid>

CommunicationPointSnapshot CommunicationPointRepository::read(const QString &directory)
{
    CommunicationPointSnapshot result;
    const auto path = QDir(directory).filePath(QStringLiteral("project.db"));
    if (!QFileInfo(path).isFile()) { result.error = QStringLiteral("工程数据库不存在，未核对点表。"); return result; }
    const auto connection = QStringLiteral("communication-points-") + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000"));
        if (!db.open() || !db.transaction()) result.error = db.lastError().text();
        else {
            ProjectStore store; store.setDatabase(db);
            const auto files = store.getProjectFiles(0, &result.error);
            int current = 0;
            for (const auto &file : files)
                if (file.value("file_type").toInt() == 4 && file.value("is_current").toInt() == 1) ++current;
            if (result.error.isEmpty() && current != 1)
                result.error = QStringLiteral("没有唯一的当前主站点表，未核对缺失点。");
            if (result.error.isEmpty()) {
                QSqlQuery query(db);
                if (!query.exec(QStringLiteral("SELECT point_type,ioa,name FROM master_point WHERE point_type IN (1,2) ORDER BY point_type,ioa LIMIT 100001")))
                    result.error = query.lastError().text();
                else {
                    QSet<quint64> keys;
                    while (query.next()) {
                        const int type = query.value(0).toInt();
                        bool ok = false; const auto ioa = query.value(1).toLongLong(&ok);
                        if (!ok || ioa < 0 || ioa > 0xffffff) { result.error = QStringLiteral("主站点表包含非法线上地址，未核对缺失点。"); break; }
                        const auto key = (quint64(type) << 32) | quint32(ioa);
                        if (keys.contains(key)) { result.error = QStringLiteral("主站点表存在重复类型与地址，未核对缺失点。"); break; }
                        keys.insert(key); result.points.append({type, quint32(ioa), query.value(2).toString()});
                        if (result.points.size() > 100000) { result.error = QStringLiteral("主站点表超出诊断比较上限，未核对缺失点。"); break; }
                    }
                    if (query.lastError().isValid()) result.error = query.lastError().text();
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
