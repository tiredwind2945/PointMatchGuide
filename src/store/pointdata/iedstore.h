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

    /// 创建 ied / scd_point 表（含旧表结构迁移与索引）
    void createTables();

    int saveIED(const QString &name, const QString &manufacturer,
                const QString &description, const QString &accessPoint,
                const QString &ip, const QString &subnet = {},
                const QString &gateway = {},
                const QString &ipB = {}, const QString &subnetB = {},
                const QString &gatewayB = {});
    bool hasIEDs();
    void deleteAllIEDs();
    bool swapIedAbIp();
    QVector<QVariantMap> loadIeds(QString *error = nullptr);
    QVector<QVariantMap> loadPointsByIed(int iedId);
    QVector<QVariantMap> loadAllPoints();

    // ---- SCD Point ----
    int saveScdPoint(int projectId, int iedId,
                     const QString &name, const QString &description,
                     int pointType, const QString &fc,
                     const QString &ldInst, const QString &lnClass,
                     const QString &lnInst, const QString &doName,
                     const QString &daName, const QString &reference,
                     const QString &iedName = QString());
    QVector<ScdPointRecord> loadScdPoints(int projectId);
    QVector<ScdPointRecord> loadAllScdPoints(QString *error = nullptr);
    QVector<ScdPointRecord> loadScdPointsByIed(int projectId, int iedId);
    ScdPointRecord loadScdPointByRef(int projectId, const QString &reference);
    QVector<ScdPointRecord> loadScdPointsByRefPrefix(int projectId, const QString &refPrefix);
    void deleteScdPoints(int projectId);

    /// 清空本表族数据（scd_point + ied）
    void clearAll();

private:
    QSqlDatabase m_db;
};
