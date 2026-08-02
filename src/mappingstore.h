#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVector>
#include "dbtypes.h"

class IedStore;

/// 点映射存储（project.db）：point_mapping 表及自动映射算法
///
/// 自动映射策略 3 需要按前缀查询 SCD 点，通过构造注入 IedStore 获取。
class MappingStore
{
public:
    explicit MappingStore(IedStore *iedStore = nullptr);

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 point_mapping 表（含索引）
    void createTables();

    int savePointMapping(int projectId,
                         int scdPointId, int rcdPointId,
                         int masterPointId, int cimeRecordId,
                         double similarity, const QString &mappingStatus);
    QVector<PointMappingRecord> loadPointMappings(int projectId);
    /// 更新一条映射的主站/RCD/SCD 关联（传 0/负值表示解除对应关联，写入 NULL）
    bool updateMappingLinks(int mappingId, int scdPointId, int rcdPointId, int masterPointId);
    /// 更新映射状态（AUTO / MANUAL / UNMAPPED）
    bool updateMappingStatus(int mappingId, const QString &status);
    bool updateMappingCheckStatus(int mappingId, const QString &status);
    bool updateMappingNotes(int mappingId, const QString &notes);
    /// 写回对点测试结果（状态/发送值/接收值/误差/时间）
    bool updateMappingTestResult(int mappingId, const QString &status,
                                 const QString &sent, const QString &recv, double error);
    /// 删除单条映射
    bool deletePointMapping(int mappingId);
    void deletePointMappings(int projectId);

    /// 根据 reference 匹配 RCD → SCD（预加载数据，避免重复查询）
    int buildRcdToScdMapping(int projectId,
                             const QVector<ScdPointRecord> &scdPoints,
                             const QVector<RcdPointRecord> &rcdPoints);
    /// 根据 IOA 匹配 Master → RCD（预加载数据，避免重复查询）
    int buildMasterToRcdMapping(int projectId,
                                const QVector<MasterPointRecord> &masterPoints,
                                const QVector<RcdPointRecord> &rcdPoints);
    /// 遥控/遥调点直连映射：主站点(3/4) ↔ SCD 遥控点(3/4)，按名称匹配（预加载数据）
    int buildControlMappings(int projectId,
                             const QVector<MasterPointRecord> &masterPoints,
                             const QVector<ScdPointRecord> &scdPoints);

    /// 清空本表族数据（point_mapping）
    void clearAll();

private:
    /// 归一化 RCD 引用格式 → SCD 引用格式
    QString normalizeRcdRef(const QString &ref) const;
    /// 提取 LIKE 前缀
    QString extractLikePrefix(const QString &ref) const;

    QSqlDatabase m_db;
    IedStore *m_iedStore = nullptr;
};
