#pragma once

#include <QSqlDatabase>
#include "dbtypes.h"

/// 通道配置存储（project.db）：104/后台/61850 通道与 61850 协议配置
class ChannelConfigStore
{
public:
    ChannelConfigStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建通道配置表（channel_104/backend/61850_config、protocol_61850_config）
    void createTables();

    bool saveChannel104Config(int projectId, int channelNo, const Channel104Config &cfg);
    Channel104Config loadChannel104Config(int projectId, int channelNo);

    bool saveChannelBackendConfig(int projectId, int channelNo, const ChannelBackendConfig &cfg);
    ChannelBackendConfig loadChannelBackendConfig(int projectId, int channelNo);

    bool saveChannel61850Config(int projectId, int channelNo, const Channel61850Config &cfg);
    Channel61850Config loadChannel61850Config(int projectId, int channelNo);

    bool saveProtocol61850Config(int projectId, const Protocol61850Config &cfg);
    Protocol61850Config loadProtocol61850Config(int projectId);

private:
    QSqlDatabase m_db;
};
