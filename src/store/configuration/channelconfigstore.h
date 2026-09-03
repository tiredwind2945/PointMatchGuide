#pragma once

#include <QSqlDatabase>
#include "store/configuration/configurationtypes.h"

/// 协议配置存储（project.db）：IEC 104 客户端与 IEC 61850 服务端配置。
class ChannelConfigStore
{
public:
    ChannelConfigStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建协议配置表（iec104_config、protocol_61850_config）。
    void createTables();

    bool saveIec104Config(int projectId, const Iec104Config &cfg);
    Iec104Config loadIec104Config(int projectId);

    bool saveProtocol61850Config(int projectId, const Protocol61850Config &cfg);
    Protocol61850Config loadProtocol61850Config(int projectId);

private:
    QSqlDatabase m_db;
};
