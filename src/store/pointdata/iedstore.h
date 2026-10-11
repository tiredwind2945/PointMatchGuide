#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVector>
#include <QVariantMap>
#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"

/// IED 与 SCD 点存储（project.db）：ied / scd_point 表
class IedStore
{
public:
    IedStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建当前结构的 ied / scd_point 表及索引。
    // 只创建缺失的当前表；已有表缺字段或 SQL 失败时返回错误，不迁移历史库。
    bool createTables(QString *error = nullptr);

    int saveIED(const QString &name, const QString &manufacturer,
                const QString &description, const QString &accessPoint,
                const QString &ip, const QString &subnet = {},
                const QString &gateway = {},
                const QString &ipB = {}, const QString &subnetB = {},
                const QString &gatewayB = {});
    QVector<QVariantMap> loadIeds(QString *error = nullptr);

    // ---- SCD Point ----
    int saveScdPoint(int projectId, int iedId,
                     const QString &name, const QString &description,
                     int pointType, const QString &fc,
                     const QString &ldInst, const QString &lnClass,
                     const QString &lnInst, const QString &doName,
                     const QString &daName, const QString &reference,
                     const QString &iedName = QString());
    QVector<ScdPointRecord> loadAllScdPoints(QString *error = nullptr);

    /// 清空本表族数据（scd_point + ied）
    void clearAll();

private:
    QSqlDatabase m_db;
};
