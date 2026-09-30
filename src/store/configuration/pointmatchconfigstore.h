#pragma once

#include <QSqlDatabase>
#include "store/configuration/configurationtypes.h"

/// 自动对点参数存储（project.db）：point_match_config 表（每工程一行）
class PointMatchConfigStore
{
public:
    PointMatchConfigStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 point_match_config 表
    void createTables();

    /// 读取当前工程的对点参数；未配置时返回默认值
    PointMatchConfig load(int projectId, QString *error = nullptr) const;

    /// 保存当前工程的对点参数
    bool save(int projectId, const PointMatchConfig &cfg);

private:
    QSqlDatabase m_db;
};
