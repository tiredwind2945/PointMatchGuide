#include "projectoverviewreader.h"
#include "projectstore.h"
#include "store/pointdata/pointtablestore.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QUuid>
#include <QSet>
#include <QSettings>
#include <QDateTime>

ProjectImportOverview ProjectOverviewReader::read(const QString &directory)
{
    ProjectImportOverview result;
    const QFileInfo folder(directory);
    const QFileInfo database(QDir(directory).filePath(QStringLiteral("project.db")));
    if (directory.isEmpty() || !folder.isDir() || !database.isFile()) {
        result.error = QStringLiteral("请选择包含 project.db 的工程文件夹。");
        return result;
    }
    const QString connectionName = QStringLiteral("qml-overview-") + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(database.absoluteFilePath());
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000"));
        if (!db.open() || !db.transaction()) {
            result.error = db.lastError().text();
        } else {
            // Metadata, current versions and counts must come from the same SQLite snapshot.
            ProjectStore projects;
            projects.setDatabase(db);
            const auto metadata = projects.readProjectMetadata(&result.error);
            if (result.error.isEmpty()) {
                result.metadata = metadata;
                QSettings info(QDir(directory).filePath("project_info.ini"), QSettings::IniFormat);
                result.metadata.insert("station", info.value("Info/stationName"));
                result.metadata.insert("voltage", info.value("Info/voltageLevel"));
                result.metadata.insert("description", info.value("Info/description"));
                result.metadata.insert("manufacturers", info.value("Info/manufacturer"));
                result.metadata.insert("modeId", metadata.value("mode"));
                result.metadata.insert("modifiedAt", database.lastModified().toString("yyyy-MM-dd HH:mm"));
                result.name = metadata.value(QStringLiteral("name")).toString();
                result.mode = metadata.value(QStringLiteral("mode")).toString();
                const auto files = projects.getProjectFiles(0, &result.error);
                QSet<int> currentTypes;
                PointTableStore points;
                points.setDatabase(db);
                for (const auto &file : files) {
                    const int type = file.value(QStringLiteral("file_type")).toInt();
                    if (type < 1 || type > 4 || file.value(QStringLiteral("is_current")).toInt() != 1)
                        continue;
                    if (currentTypes.contains(type)) {
                        result.error = QStringLiteral("文件类型 %1 存在多个当前版本，无法展示确定的导入状态。").arg(type);
                        break;
                    }
                    currentTypes.insert(type);
                    result.files.append(file);
                    result.counts[type] = points.importedPointCounts(type, &result.error);
                    if (!result.error.isEmpty()) break;
                }
            }
            db.rollback();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    if (result.error.isEmpty()) result.directory = folder.canonicalFilePath();
    return result;
}
