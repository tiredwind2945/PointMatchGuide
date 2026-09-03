#pragma once

#include <QAbstractTableModel>
#include <QVector>
#include "store/pointdata/pointdatarecords.h"

/// 点映射全表 Model（9列）
///
/// 数据来自 point_mapping（含 JOIN 展示字段），一次 setMappings 整表刷新，
/// 视图只渲染可见行，替代原先 QTableWidget 逐行 insertRow 的全量构建。
class MappingModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        ColStatus = 0,   // 状态（AUTO/MANUAL/UNMAPPED）
        ColMasterNo,     // 主站号
        ColMasterName,   // 主站名称
        ColRcdNo,        // RCD点号
        ColRcdName,      // RCD名称
        ColScdRef,       // SCD Reference
        ColIed,          // IED
        ColSimilarity,   // 相似度
        ColNotes,        // 备注
        ColCount
    };

    explicit MappingModel(QObject *parent = nullptr);

    // QAbstractTableModel interface
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// 整体替换数据源并整表刷新
    void setMappings(const QVector<PointMappingRecord> &mappings);

    /// 按映射 id 查找行号，找不到返回 -1
    int rowByMappingId(int mappingId) const;

    /// 取指定行记录（越界返回 nullptr）
    const PointMappingRecord *recordAt(int row) const;

    const QVector<PointMappingRecord> &mappings() const { return m_mappings; }

private:
    QVector<PointMappingRecord> m_mappings;
};
