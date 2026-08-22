#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVector>
#include <functional>
#include "dbtypes.h"
#include "refmatcher.h"

/// 点映射存储（project.db）：point_mapping 表及自动映射算法
///
/// 自动映射策略（精确/归一化/前缀）统一复用 RefMatcher 公共口径。
class MappingStore
{
public:
    MappingStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 point_mapping 表（含索引）
    void createTables();

    int savePointMapping(int projectId,
                         int scdPointId, int rcdPointId,
                         int masterPointId, int cimeRecordId,
                         double similarity, const QString &mappingStatus);
    QVector<PointMappingRecord> loadPointMappings(int projectId);
    /// 主厂站页面点表：以 master_point 为基准左关联映射，包含未映射主站点。
    QVector<MasterStationPointRecord> loadMasterStationPointTable(int projectId);
    /// 工程是否已有映射记录（打开工程时判断是否需要重建，用轻量 COUNT/LIMIT 避免全表加载）
    bool hasPointMappings(int projectId);
    /// 更新一条映射的主站/RCD/SCD 关联（传 0/负值表示解除对应关联，写入 NULL）
    bool updateMappingLinks(int mappingId, int scdPointId, int rcdPointId, int masterPointId);
    /// 更新映射状态（AUTO / MANUAL / UNMAPPED）
    bool updateMappingStatus(int mappingId, const QString &status);
    /// 设置"人工确认已匹配"标记（一致性校验页专用，与映射管理 MANUAL 状态解耦）
    bool setMappingManualConfirmed(int mappingId, bool confirmed,
                                   const QString &operatorName);
    bool updateMappingCheckStatus(int mappingId, const QString &status);
    bool updateMappingNotes(int mappingId, const QString &notes);
    /// 写回对点测试结果（状态/发送值/接收值/误差/时间）
    bool updateMappingTestResult(int mappingId, const QString &status,
                                 const QString &sent, const QString &recv, double error,
                                 const QString &reason = QString());
    /// 删除单条映射
    bool deletePointMapping(int mappingId);
    void deletePointMappings(int projectId);

    /// 根据 reference 匹配 RCD → SCD（预加载数据，避免重复查询）
    int buildRcdToScdMapping(int projectId,
                             const QVector<ScdPointRecord> &scdPoints,
                             const QVector<RcdPointRecord> &rcdPoints,
                             const std::function<void(int, int)> &progress = {});
    /// 根据 IOA 匹配 Master → RCD（预加载数据，避免重复查询）
    int buildMasterToRcdMapping(int projectId,
                                const QVector<MasterPointRecord> &masterPoints,
                                const QVector<RcdPointRecord> &rcdPoints,
                                const std::function<void(int, int)> &progress = {});
    /// 遥控/遥调点直连映射：主站点(3/4) ↔ SCD 遥控点(3/4)，按名称匹配（预加载数据）
    int buildControlMappings(int projectId,
                             const QVector<MasterPointRecord> &masterPoints,
                             const QVector<ScdPointRecord> &scdPoints,
                             const std::function<void(int, int)> &progress = {});

    /// 清空本表族数据（point_mapping）
    void clearAll();

private:
    QSqlDatabase m_db;
};
