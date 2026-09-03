#include "mappingmodel.h"

#include <QColor>
#include <QStringList>

MappingModel::MappingModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int MappingModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_mappings.size();
}

int MappingModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColCount;
}

QVariant MappingModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_mappings.size())
        return {};

    const auto &m = m_mappings[index.row()];
    const int col = index.column();

    // 映射 id 走 UserRole（右键/定位/联动复用）
    if (role == Qt::UserRole && col == ColStatus)
        return m.id;
    // 类型筛选以 RCD 为准；SCD、主站类型仅用于异常数据回退。
    if (col == ColMasterName) {
        if (role == Qt::UserRole)
            return m.rcdPointType;
        if (role == Qt::UserRole + 1)
            return m.scdPointType;
        if (role == Qt::UserRole + 2)
            return m.masterPointType;
    }

    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        switch (col) {
        case ColStatus:     return m.mappingStatus;
        case ColMasterNo:   return m.masterPointNo > 0 ? QString::number(m.masterPointNo) : QString();
        case ColMasterName: return m.masterPointName;
        case ColRcdNo:      return m.rcdPointNo > 0 ? QString::number(m.rcdPointNo) : QString();
        case ColRcdName:    return m.rcdPointName;
        case ColScdRef:     return m.scdReference;
        case ColIed:        return m.iedName;
        case ColSimilarity: return m.similarity > 0 ? QString::number(m.similarity, 'f', 2) : QString();
        case ColNotes:      return m.notes;
        }
    }

    // 状态列着色：AUTO 绿 / MANUAL 蓝 / 其余灰
    if (role == Qt::ForegroundRole && col == ColStatus) {
        if (m.mappingStatus == "AUTO")      return QColor(Qt::darkGreen);
        if (m.mappingStatus == "MANUAL")    return QColor(Qt::blue);
        return QColor(Qt::gray);
    }

    return {};
}

Qt::ItemFlags MappingModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant MappingModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal)
        return {};
    static const QStringList headers = {
        "状态", "主站号", "主站名称", "RCD点号", "RCD名称",
        "SCD Reference", "IED", "相似度", "备注"
    };
    return (section >= 0 && section < headers.size()) ? headers[section] : QVariant();
}

void MappingModel::setMappings(const QVector<PointMappingRecord> &mappings)
{
    beginResetModel();
    m_mappings = mappings;
    endResetModel();
}

int MappingModel::rowByMappingId(int mappingId) const
{
    for (int r = 0; r < m_mappings.size(); ++r)
        if (m_mappings[r].id == mappingId)
            return r;
    return -1;
}

const PointMappingRecord *MappingModel::recordAt(int row) const
{
    return (row >= 0 && row < m_mappings.size()) ? &m_mappings[row] : nullptr;
}
