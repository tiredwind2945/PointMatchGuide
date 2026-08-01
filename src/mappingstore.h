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
    bool updateMappingCheckStatus(int mappingId, const QString &status);
    bool updateMappingNotes(int mappingId, const QString &notes);
    void deletePointMappings(int projectId);

    /// 根据 reference 匹配 RCD → SCD（预加载数据，避免重复查询）
    int buildRcdToScdMapping(int projectId,
                             const QVector<ScdPointRecord> &scdPoints,
                             const QVector<RcdPointRecord> &rcdPoints);
    /// 根据 IOA 匹配 Master → RCD（预加载数据，避免重复查询）
    int buildMasterToRcdMapping(int projectId,
                                const QVector<MasterPointRecord> &masterPoints,
                                const QVector<RcdPointRecord> &rcdPoints);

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
