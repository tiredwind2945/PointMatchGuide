#pragma once

#include <QSqlDatabase>

#include "store/configuration/configurationtypes.h"

/// 工程点表导入参数存储：主站点表、RCD 等文件类型各保存一组四遥偏移。
class PointTableImportConfigStore
{
public:
    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    void createTables();
    PointTableImportConfig load(int projectId, int fileType, QString *error = nullptr) const;
    bool save(int projectId, const PointTableImportConfig &config);

private:
    QSqlDatabase m_db;
};
