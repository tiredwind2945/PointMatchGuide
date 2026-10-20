#include "channelconfigrepository.h"
#include "channelconfigstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSqlError>
#include <QUuid>

ChannelConfigSnapshot ChannelConfigRepository::read(const QString &directory)
{
    ChannelConfigSnapshot result;
    result.directory = QFileInfo(directory).canonicalFilePath();
    if (directory.isEmpty() || !QFileInfo(QDir(directory).filePath("project.db")).isFile()) {
        result.error = QStringLiteral("请先打开工程。"); return result;
    }
    const QString name = "qml-channel-read-" + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(QDir(directory).filePath("project.db"));
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open() || !db.transaction()) result.error = db.lastError().text();
        else {
            ProjectStore projects; projects.setDatabase(db);
            projects.readProjectMetadata(&result.error);
            ChannelConfigStore configs; configs.setDatabase(db);
            if (result.error.isEmpty()) result.client = configs.loadIec104Config(1, &result.error);
            if (result.error.isEmpty()) result.server = configs.loadProtocol61850Config(1, &result.error, &result.serverConfigured);
            IedStore ieds; ieds.setDatabase(db);
            if (result.error.isEmpty()) result.ieds = ieds.loadIeds(&result.error);
            if (result.error.isEmpty()) {
                result.server.scdFile.clear();
                const auto files = projects.getProjectFiles(1, &result.error);
                int current = 0;
                for (const auto &file : files) if (file.value("is_current").toInt() == 1) {
                    ++current; result.server.scdFile = file.value("file_path").toString();
                }
                if (current > 1) result.error = QStringLiteral("SCD 存在多个当前版本。");
            }
            db.rollback();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return result;
}
QString ChannelConfigRepository::save(const QString &directory, const Iec104Config &client,
                                      const Protocol61850Config &server, bool serverSection)
{
    if (directory.isEmpty() || !QFileInfo(QDir(directory).filePath("project.db")).isFile())
        return QStringLiteral("请先打开工程。");
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock")); lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return QStringLiteral("工程正在导入、校验或保存，请稍后重试。");
    const QString name = "qml-channel-save-" + QUuid::createUuid().toString();
    QString error;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(QDir(directory).filePath("project.db"));
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open() || !db.transaction()) error = db.lastError().text();
        else {
            ProjectStore projects; projects.setDatabase(db); projects.readProjectMetadata(&error);
            ChannelConfigStore configs; configs.setDatabase(db);
            if (error.isEmpty()) {
                if (serverSection) {
                    auto copy = server;
                    const auto files = projects.getProjectFiles(1, &error);
                    QString scd;
                    for (const auto &file : files) if (file.value("is_current").toInt() == 1) scd = file.value("file_path").toString();
                    if (error.isEmpty() && (scd.isEmpty() || scd != server.scdFile)) error = QStringLiteral("SCD 已变更，请刷新工程后重试。");
                    if (error.isEmpty()) configs.saveProtocol61850Config(1, copy, &error);
                } else configs.saveIec104Config(1, client, &error);
            }
            if (error.isEmpty() && !db.commit()) error = db.lastError().text();
            if (!error.isEmpty()) db.rollback();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return error;
}
