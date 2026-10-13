#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVector>
#include "store/pointdata/pointdatarecords.h"

/// 点映射存储（project.db）：point_mapping 表的建表、查询和写入。
class MappingStore
{
public:
    MappingStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 point_mapping 表（含索引）
    // 只创建缺失的当前表；已有表缺字段或 SQL 失败时返回错误，不迁移历史库。
    bool createTables(QString *error = nullptr);
    static bool validateProtection(const QSqlDatabase &db,QString *error = nullptr);

    int savePointMapping(int projectId,
                         int scdPointId, int rcdPointId,
                         int masterPointId, int cimeRecordId,
                         double similarity, const QString &mappingStatus);
    QVector<PointMappingRecord> loadPointMappings(int projectId, QString *error = nullptr);
    /// 主厂站页面点表：以 master_point 为基准左关联映射，包含未映射主站点。
    QVector<MasterStationPointRecord> loadMasterStationPointTable(int projectId);
    /// 工程是否已有映射记录（打开工程时判断是否需要重建，用轻量 COUNT/LIMIT 避免全表加载）
    bool hasPointMappings(int projectId);
    /// 更新一条映射的主站/RCD/SCD 关联（传 0/负值表示解除对应关联，写入 NULL）
    bool updateMappingLinks(int mappingId, int scdPointId, int rcdPointId, int masterPointId);
    /// 原子更新关联与状态；关联变化时同步撤销人工确认。
    bool updateMappingRecord(int mappingId,
                             int scdPointId,
                             int rcdPointId,
                             int masterPointId,
                             const QString &status);
    /// 更新映射状态（AUTO / MANUAL / UNMAPPED）
    bool updateMappingStatus(int mappingId, const QString &status);
    /// 设置"人工确认已匹配"标记（一致性校验页专用，与映射管理 MANUAL 状态解耦）
    bool setMappingManualConfirmed(int mappingId, bool confirmed,
                                   const QString &operatorName);
    bool resetMappingTestResult(int mappingId);
    bool updateMappingNotes(int mappingId, const QString &notes);
    /// 写回对点测试结果（状态/发送值/接收值/误差/时间）。
    /// ownTransaction=false 时调用方必须已开启事务并负责提交；失败仍回滚整个事务。
    bool updateMappingTestResult(int mappingId, const QString &status,
                                 const QString &sent, const QString &recv, double error,
                                 const QString &reason = QString(),
                                 const PointAcceptanceMetadata &metadata = {}, bool ownTransaction = true);
    /// 删除指定工程的映射，供导入事务感知并回滚清理失败。
    bool deletePointMappings(int projectId, QString *error = nullptr);

    /// 清空本表族数据（point_mapping）
    void clearAll();

private:
    bool writeMappingLinks(int mappingId, int scdPointId, int rcdPointId,
                           int masterPointId, const QString *status);

    QSqlDatabase m_db;
};
