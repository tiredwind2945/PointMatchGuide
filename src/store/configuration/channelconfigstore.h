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
    // 只创建缺失的当前表；已有表缺字段或 SQL 失败时返回错误，不迁移历史库。
    bool createTables(QString *error = nullptr);

    bool saveIec104Config(int projectId, const Iec104Config &cfg, QString *error = nullptr);
    Iec104Config loadIec104Config(int projectId, QString *error = nullptr);

    bool saveProtocol61850Config(int projectId, const Protocol61850Config &cfg, QString *error = nullptr);
    // found 区分已保存配置与尚未配置时返回的默认值。
    Protocol61850Config loadProtocol61850Config(int projectId, QString *error = nullptr,
                                               bool *found = nullptr);

private:
    QSqlDatabase m_db;
};
