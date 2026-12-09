#include "channelconfigrepository.h"
#include "channelconfigstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
QString validateDeviceConfig(const QString &json)
{
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return QStringLiteral("设备通道配置无效。");
    const auto object = document.object();
    if (!object.value("version").isDouble() || object.value("version").toDouble() != 1)
        return QStringLiteral("设备通道配置版本不受支持。");
    if (!object.value("devices").isArray())
        return QStringLiteral("设备通道配置缺少设备列表。");
    if (object.value("devices").toArray().size() > 32)
        return QStringLiteral("设备通道配置超过 32 台设备。");
    QSet<QString> ids;
    for (const auto &value : object.value("devices").toArray()) {
        const auto device = value.toObject();
        const QString id = device.value("id").toString();
        if (!value.isObject() || id.trimmed().isEmpty() || ids.contains(id))
            return QStringLiteral("设备通道配置的设备标识为空或重复。");
        const auto role = device.value("role");
        if (!role.isString() || (role.toString() != "remote" && role.toString() != "backend"
                                  && role.toString() != "master") || !device.value("enabled").isBool())
            return QStringLiteral("设备通道配置的设备类型或启用状态无效。");
        ids.insert(id);
    }
    return {};
}
}

static ChannelConfigSnapshot readSnapshot(const QString &directory, bool unified)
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
            bool useSaved = true;
            if (unified && result.error.isEmpty()) {
                QSqlQuery query(db);
                if (!query.exec("SELECT channels_json FROM iec104_config WHERE project_id = 1")) {
                    result.error = query.lastError().text();
                } else {
                    const auto entries = query.next() ? QJsonDocument::fromJson(query.value(0).toByteArray()).array() : QJsonArray{};
                    const auto metadata = entries.isEmpty() ? QJsonObject{} : entries.first().toObject();
                    const auto deviceConfig = metadata.value("deviceConfig");
                    // Only a version marker establishes the new contract. Legacy content is ignored
                    // before parsing any of its protocol fields.
                    useSaved = deviceConfig.isObject() && deviceConfig.toObject().contains("version");
                    if (!deviceConfig.isUndefined() && !deviceConfig.isObject())
                        result.error = QStringLiteral("设备通道配置无效。");
                }
            }
            if (result.error.isEmpty() && useSaved) result.client = configs.loadIec104Config(1, &result.error);
            if (result.error.isEmpty() && useSaved) result.server = configs.loadProtocol61850Config(1, &result.error, &result.serverConfigured);
            IedStore ieds; ieds.setDatabase(db);
            if (result.error.isEmpty()) result.ieds = ieds.loadIeds(&result.error);
            if (result.error.isEmpty()) {
                const QString savedScd = result.server.scdFile;
                result.server.scdFile.clear();
                const auto files = projects.getProjectFiles(1, &result.error);
                int current = 0;
                for (const auto &file : files) if (file.value("is_current").toInt() == 1) {
                    ++current; result.server.scdFile = file.value("file_path").toString();
                }
                if (current > 1) result.error = QStringLiteral("SCD 存在多个当前版本。");
                result.scdChanged = result.serverConfigured && savedScd != result.server.scdFile;
            }
            db.rollback();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return result;
}

ChannelConfigSnapshot ChannelConfigRepository::read(const QString &directory)
{
    return readSnapshot(directory, false);
}

ChannelConfigSnapshot ChannelConfigRepository::readUnified(const QString &directory)
{
    auto result = readSnapshot(directory, true);
    if (!result.error.isEmpty()) return result;
    if (result.client.deviceConfigJson.isEmpty()) {
        const QString scdFile = result.server.scdFile;
        result.client = Iec104Config{};
        result.server = Protocol61850Config{};
        result.server.scdFile = scdFile;
        result.serverConfigured = false;
    } else {
        result.error = validateDeviceConfig(result.client.deviceConfigJson);
    }
    return result;
}

QString ChannelConfigRepository::saveUnified(const QString &directory, const Iec104Config &client,
                                             const Protocol61850Config &server, bool includeServer)
{
    QString error = validateDeviceConfig(client.deviceConfigJson);
    if (!error.isEmpty()) return error;
    if (directory.isEmpty() || !QFileInfo(QDir(directory).filePath("project.db")).isFile())
        return QStringLiteral("请先打开工程。");
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock")); lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return QStringLiteral("工程正在导入、校验或保存，请稍后重试。");
    const QString name = "qml-channel-unified-save-" + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(QDir(directory).filePath("project.db"));
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open() || !db.transaction()) error = db.lastError().text();
        else {
            ProjectStore projects; projects.setDatabase(db); projects.readProjectMetadata(&error);
            auto copy = server;
            if (error.isEmpty()) {
                const auto files = projects.getProjectFiles(1, &error);
                QString scd;
                int current = 0;
                for (const auto &file : files) if (file.value("is_current").toInt() == 1) {
                    ++current;
                    scd = file.value("file_path").toString();
                }
                if (error.isEmpty() && current > 1) error = QStringLiteral("SCD 存在多个当前版本。");
                if (error.isEmpty() && includeServer && (scd.isEmpty() || scd != server.scdFile))
                    error = QStringLiteral("SCD 已变更，请刷新工程后重试。");
                copy.scdFile = scd;
            }
            ChannelConfigStore configs; configs.setDatabase(db);
            if (error.isEmpty() && !includeServer) {
                // The shared SNTP controls are used in 104-only mode. Keep all 61850-specific
                // data as stored, including malformed receiver JSON.
                auto stored = configs.loadProtocol61850Config(1, &error);
                stored.timeSync = copy.timeSync;
                stored.sntpServer = copy.sntpServer;
                stored.sntpInterface = copy.sntpInterface;
                copy = stored;
            }
            if (error.isEmpty()) configs.saveIec104Config(1, client, &error);
            if (error.isEmpty()) configs.saveProtocol61850Config(1, copy, &error);
            if (error.isEmpty() && !db.commit()) error = db.lastError().text();
            if (!error.isEmpty()) db.rollback();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return error;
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
