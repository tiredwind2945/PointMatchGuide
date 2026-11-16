#include "store/metadata/storeschema.h"
#include "store/configuration/channelconfigstore.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>

bool ChannelConfigStore::createTables(QString *error)
{
    const QVector<StoreSchema::TableColumns> tables = {
        {"iec104_config", {
            "id", "project_id", "netcard", "ip",
            "mask", "gateway", "remote_ip", "remote_port",
            "timeout", "asdu", "cot", "sco_format",
            "channels_json", "active_channel", "update_time"}},
        {"protocol_61850_config", {
            "id", "project_id", "version", "mms_port",
            "timesync", "sntp_server", "sntp_interface", "goose_enabled",
            "sv_enabled", "scd_file", "subnet", "netcard",
            "net_type", "dual_network_enabled", "local_ip", "local_mask",
            "local_gateway", "netcard_b", "local_ip_b", "local_mask_b",
            "local_gateway_b", "selected_ieds", "remote_device_client_ip", "monitoring_backend_client_ip",
            "remote_device_interface", "monitoring_backend_interface", "receiver_network_json", "update_time"}},
    };
    if (!StoreSchema::validateColumns(m_db, tables, true, error)) return false;
    QSqlQuery query(m_db);
    // ---- 每工程唯一的 IEC104 客户端配置 ----
    if (!StoreSchema::execute(query,
        "CREATE TABLE IF NOT EXISTS iec104_config ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id  INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        "  netcard     TEXT    DEFAULT '',"
        "  ip          TEXT    DEFAULT '',"
        "  mask        TEXT    DEFAULT '',"
        "  gateway     TEXT    DEFAULT '',"
        "  remote_ip   TEXT    DEFAULT '',"
        "  remote_port INTEGER DEFAULT 2404,"
        "  timeout     INTEGER DEFAULT 3000,"
        "  asdu        INTEGER DEFAULT 1,"
        "  cot         INTEGER DEFAULT 5000,"
        "  sco_format  INTEGER DEFAULT 0,"
        "  channels_json TEXT DEFAULT '',"
        "  active_channel INTEGER DEFAULT 0,"
        "  update_time DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(project_id)"
        ")", error)) return false;

    // ---- IEC61850 协议配置 ----
    if (!StoreSchema::execute(query,
        "CREATE TABLE IF NOT EXISTS protocol_61850_config ("
        "  id             INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id     INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,"
        "  version        TEXT    DEFAULT 'Edition 1',"
        "  mms_port       INTEGER DEFAULT 102,"
        "  timesync       TEXT    DEFAULT '本地时钟',"
        "  sntp_server    TEXT    DEFAULT '',"
        "  sntp_interface TEXT    DEFAULT '',"
        "  goose_enabled  INTEGER DEFAULT 1,"
        "  sv_enabled     INTEGER DEFAULT 1,"
        "  scd_file       TEXT    DEFAULT '',"
        "  subnet         TEXT    DEFAULT '',"
        "  netcard        TEXT    DEFAULT '',"
        "  net_type       TEXT    DEFAULT 'A',"
        "  dual_network_enabled INTEGER DEFAULT 0,"
        "  local_ip       TEXT    DEFAULT '',"
        "  local_mask     TEXT    DEFAULT '',"
        "  local_gateway  TEXT    DEFAULT '',"
        "  netcard_b      TEXT    DEFAULT '',"
        "  local_ip_b     TEXT    DEFAULT '',"
        "  local_mask_b   TEXT    DEFAULT '',"
        "  local_gateway_b TEXT   DEFAULT '',"
        "  selected_ieds  TEXT    DEFAULT '',"
        "  remote_device_client_ip TEXT DEFAULT '',"
        "  monitoring_backend_client_ip TEXT DEFAULT '',"
        "  remote_device_interface TEXT DEFAULT '',"
        "  monitoring_backend_interface TEXT DEFAULT '',"
        "  receiver_network_json TEXT DEFAULT '',"
        "  update_time    DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "  UNIQUE(project_id)"
        ")", error)) return false;
    return true;
}

bool ChannelConfigStore::saveIec104Config(int projectId, const Iec104Config &cfg, QString *error)
{
    if (error) error->clear();
    if (cfg.receiveIoaOffset < -16777215 || cfg.receiveIoaOffset > 16777215) {
        if (error) *error = QStringLiteral("接收 IOA 偏移超出范围。");
        return false;
    }
    if (cfg.commonAddressSize != 1 && cfg.commonAddressSize != 2) {
        if (error) *error = QStringLiteral("公共地址长度只能为 1 或 2 字节。");
        return false;
    }
    QJsonArray channels;
    for (const auto &channel : cfg.channels)
        channels.append(QJsonObject{{"ip", channel.remoteIp}, {"enabled", channel.enabled}});
    if (channels.isEmpty()) channels.append(QJsonObject{});
    auto firstChannel = channels.at(0).toObject();
    firstChannel.insert("receiveIoaOffset", cfg.receiveIoaOffset);
    firstChannel.insert("commonAddressSize", cfg.commonAddressSize);
    if (!cfg.deviceConfigJson.isEmpty()) {
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(cfg.deviceConfigJson.toUtf8(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            if (error) *error = QStringLiteral("设备通道配置无效。");
            return false;
        }
        firstChannel.insert("deviceConfig", document.object());
    }
    channels.replace(0, firstChannel);
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO iec104_config"
        "  (project_id, netcard, ip, mask, gateway,"
        "   remote_ip, remote_port, timeout, asdu, sco_format, channels_json, active_channel, update_time)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(project_id) DO UPDATE SET"
        "  netcard=excluded.netcard, ip=excluded.ip, mask=excluded.mask,"
        "  gateway=excluded.gateway, remote_ip=excluded.remote_ip,"
        "  remote_port=excluded.remote_port, timeout=excluded.timeout,"
        "  asdu=excluded.asdu, sco_format=excluded.sco_format,"
        "  channels_json=excluded.channels_json, active_channel=excluded.active_channel,"
        "  update_time=CURRENT_TIMESTAMP"
    );
    query.addBindValue(projectId);
    query.addBindValue(cfg.netcard);
    query.addBindValue(cfg.ip);
    query.addBindValue(cfg.mask);
    query.addBindValue(cfg.gateway);
    query.addBindValue(cfg.remoteIp);
    query.addBindValue(cfg.remotePort);
    query.addBindValue(cfg.timeout);
    query.addBindValue(cfg.asdu);
    query.addBindValue(cfg.scoFormat);
    query.addBindValue(QString::fromUtf8(QJsonDocument(channels).toJson(QJsonDocument::Compact)));
    query.addBindValue(cfg.activeChannel);

    if (!query.exec()) {
        qWarning() << "Save iec104_config failed:" << query.lastError().text();
        if (error) *error = query.lastError().text();
        return false;
    }
    return true;
}


Iec104Config ChannelConfigStore::loadIec104Config(int projectId, QString *error)
{
    if (error) error->clear();
    Iec104Config cfg;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT netcard, ip, mask, gateway, remote_ip, remote_port,"
        "  timeout, asdu, sco_format, channels_json, active_channel"
        " FROM iec104_config WHERE project_id = ?"
    );
    query.addBindValue(projectId);

    if (query.exec() && query.next()) {
        cfg.netcard    = query.value(0).toString();
        cfg.ip         = query.value(1).toString();
        cfg.mask       = query.value(2).toString();
        cfg.gateway    = query.value(3).toString();
        cfg.remoteIp   = query.value(4).toString();
        cfg.remotePort = query.value(5).toInt();
        cfg.timeout    = query.value(6).toInt();
        cfg.asdu       = query.value(7).toInt();
        cfg.scoFormat  = query.value(8).toInt();
        const auto channels = QJsonDocument::fromJson(query.value(9).toByteArray()).array();
        if (!channels.isEmpty()) {
            const auto metadata = channels.at(0).toObject();
            if (metadata.contains("deviceConfig")) {
                if (!metadata.value("deviceConfig").isObject()) {
                    if (error) *error = QStringLiteral("设备通道配置无效。");
                    return cfg;
                }
                cfg.deviceConfigJson = QString::fromUtf8(QJsonDocument(metadata.value("deviceConfig").toObject()).toJson(QJsonDocument::Compact));
            }
            const auto offset = metadata.value("receiveIoaOffset");
            if (!offset.isUndefined()) {
                const double value = offset.toDouble(16777216);
                if (value < -16777215 || value > 16777215 || value != static_cast<int>(value)) {
                    if (error) *error = QStringLiteral("接收 IOA 偏移配置无效。");
                    return cfg;
                }
                cfg.receiveIoaOffset = static_cast<int>(value);
            }
            const auto addressSize = metadata.value("commonAddressSize");
            if (!addressSize.isUndefined()) {
                if (!addressSize.isDouble() || (addressSize.toDouble() != 1 && addressSize.toDouble() != 2)) {
                    if (error) *error = QStringLiteral("公共地址长度配置无效。");
                    return cfg;
                }
                cfg.commonAddressSize = addressSize.toInt();
            }
        }
        for (const auto &entry : channels) {
            const auto object = entry.toObject();
            if (!object.contains("ip") && !object.contains("enabled")
                && (object.contains("receiveIoaOffset") || object.contains("commonAddressSize"))) continue;
            cfg.channels.append({object.value("ip").toString(), object.value("enabled").toBool()});
        }
        cfg.activeChannel = query.value(10).toInt();
    }
    if (error && query.lastError().isValid()) *error = query.lastError().text();
    return cfg;
}

// ====================================================================
// protocol_61850_config 表操作
// ====================================================================


bool ChannelConfigStore::saveProtocol61850Config(int projectId, const Protocol61850Config &cfg, QString *error)
{
    if (error) error->clear();
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO protocol_61850_config"
        "  (project_id, version, mms_port, timesync, sntp_server, sntp_interface,"
        "   goose_enabled, sv_enabled,"
        "   scd_file, netcard, net_type, dual_network_enabled, selected_ieds,"
        "   local_ip, local_mask, local_gateway,"
        "   netcard_b, local_ip_b, local_mask_b, local_gateway_b,"
        "   remote_device_client_ip, monitoring_backend_client_ip,"
        "   remote_device_interface, monitoring_backend_interface, receiver_network_json, update_time)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)"
        " ON CONFLICT(project_id) DO UPDATE SET"
        "  version=excluded.version, mms_port=excluded.mms_port,"
        "  timesync=excluded.timesync, sntp_server=excluded.sntp_server,"
        "  sntp_interface=excluded.sntp_interface,"
        "  goose_enabled=excluded.goose_enabled, sv_enabled=excluded.sv_enabled,"
        "  scd_file=excluded.scd_file, netcard=excluded.netcard,"
        "  net_type=excluded.net_type, dual_network_enabled=excluded.dual_network_enabled,"
        "  selected_ieds=excluded.selected_ieds,"
        "  local_ip=excluded.local_ip, local_mask=excluded.local_mask,"
        "  local_gateway=excluded.local_gateway, netcard_b=excluded.netcard_b,"
        "  local_ip_b=excluded.local_ip_b, local_mask_b=excluded.local_mask_b,"
        "  local_gateway_b=excluded.local_gateway_b,"
        "  remote_device_client_ip=excluded.remote_device_client_ip,"
        "  monitoring_backend_client_ip=excluded.monitoring_backend_client_ip,"
        "  remote_device_interface=excluded.remote_device_interface,"
        "  monitoring_backend_interface=excluded.monitoring_backend_interface,"
        "  receiver_network_json=excluded.receiver_network_json,"
        "  update_time=CURRENT_TIMESTAMP"
    );
    query.addBindValue(projectId);
    query.addBindValue(cfg.version);
    query.addBindValue(cfg.mmsPort);
    query.addBindValue(cfg.timeSync);
    query.addBindValue(cfg.sntpServer);
    query.addBindValue(cfg.sntpInterface);
    query.addBindValue(cfg.gooseEnabled ? 1 : 0);
    query.addBindValue(cfg.svEnabled ? 1 : 0);
    query.addBindValue(cfg.scdFile);
    query.addBindValue(cfg.netcard);
    query.addBindValue(cfg.netType.isEmpty() ? "A" : cfg.netType);
    query.addBindValue(cfg.dualNetworkEnabled ? 1 : 0);
    query.addBindValue(cfg.selectedIeds.join(","));
    query.addBindValue(cfg.localIp);
    query.addBindValue(cfg.localMask);
    query.addBindValue(cfg.localGateway);
    query.addBindValue(cfg.netcardB);
    query.addBindValue(cfg.localIpB);
    query.addBindValue(cfg.localMaskB);
    query.addBindValue(cfg.localGatewayB);
    query.addBindValue(cfg.remoteDeviceClientIp);
    query.addBindValue(cfg.monitoringBackendClientIp);
    query.addBindValue(cfg.remoteDeviceInterface);
    query.addBindValue(cfg.monitoringBackendInterface);
    query.addBindValue(cfg.receiverNetworkJson);

    if (!query.exec()) {
        qWarning() << "Save protocol_61850_config failed:" << query.lastError().text();
        if (error) *error = query.lastError().text();
        return false;
    }
    return true;
}


Protocol61850Config ChannelConfigStore::loadProtocol61850Config(int projectId, QString *error, bool *found)
{
    if (error) error->clear();
    if (found) *found = false;
    Protocol61850Config cfg;
    cfg.projectId = projectId;
    QSqlQuery query(m_db);
    query.prepare(
        "SELECT version, mms_port, timesync, sntp_server, sntp_interface,"
        "  goose_enabled, sv_enabled,"
        "  scd_file, netcard, net_type, dual_network_enabled, selected_ieds,"
        "  local_ip, local_mask, local_gateway,"
        "  netcard_b, local_ip_b, local_mask_b, local_gateway_b,"
        "  remote_device_client_ip, monitoring_backend_client_ip,"
        "  remote_device_interface, monitoring_backend_interface, receiver_network_json"
        " FROM protocol_61850_config WHERE project_id = ?"
    );
    query.addBindValue(projectId);

    if (query.exec() && query.next()) {
        if (found) *found = true;
        cfg.version       = query.value(0).toString();
        cfg.mmsPort       = query.value(1).toInt();
        cfg.timeSync      = query.value(2).toString();
        cfg.sntpServer    = query.value(3).toString();
        cfg.sntpInterface = query.value(4).toString();
        cfg.gooseEnabled  = query.value(5).toInt() != 0;
        cfg.svEnabled     = query.value(6).toInt() != 0;
        cfg.scdFile       = query.value(7).toString();
        cfg.netcard       = query.value(8).toString();
        cfg.netType       = query.value(9).toString();
        cfg.dualNetworkEnabled = query.value(10).toInt() != 0;
        QString iedsStr   = query.value(11).toString();
        if (!iedsStr.isEmpty())
            cfg.selectedIeds = iedsStr.split(",", Qt::SkipEmptyParts);
        cfg.localIp       = query.value(12).toString();
        cfg.localMask     = query.value(13).toString();
        cfg.localGateway  = query.value(14).toString();
        cfg.netcardB      = query.value(15).toString();
        cfg.localIpB      = query.value(16).toString();
        cfg.localMaskB    = query.value(17).toString();
        cfg.localGatewayB = query.value(18).toString();
        cfg.remoteDeviceClientIp = query.value(19).toString();
        cfg.monitoringBackendClientIp = query.value(20).toString();
        cfg.remoteDeviceInterface = query.value(21).toString();
        cfg.monitoringBackendInterface = query.value(22).toString();
        cfg.receiverNetworkJson = query.value(23).toString();
    }
    if (error && query.lastError().isValid()) *error = query.lastError().text();
    return cfg;
}

// ====================================================================
// project_file 表操作
// ====================================================================
