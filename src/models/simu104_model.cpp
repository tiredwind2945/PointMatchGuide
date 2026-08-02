#include "simu104_model.h"
#include "dbmanager.h"
#include <QSet>

const QStringList Simu104Model::s_headers =
    QStringList() << "IOA" << "主站点号" << "主站名称" << "IED"
                  << "类型" << "当前值" << "品质" << "更新时间";

Simu104Model::Simu104Model(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int Simu104Model::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_points.size();
}

int Simu104Model::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColCount;
}

QVariant Simu104Model::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_points.size())
        return {};

    const auto &pt = m_points[index.row()];
    int col = index.column();

    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        switch (col) {
        case ColIOA:      return pt.ioa;
        case ColPointNo:  return pt.masterPointNo;
        case ColName:     return pt.masterName;
        case ColIED:      return pt.iedName;
        case ColType:     return pt.pointType == 1 ? "遥信" : "遥测";
        case ColValue:    return pt.currentValue;
        case ColQuality:  return pt.quality;
        case ColTime:     return pt.updateTime.isValid() ? pt.updateTime.toString("HH:mm:ss.zzz") : "";
        }
    }

    // 当前值列居中对齐
    if (role == Qt::TextAlignmentRole && col == ColValue)
        return Qt::AlignCenter;

    return {};
}

bool Simu104Model::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role != Qt::EditRole || index.row() >= m_points.size())
        return false;
    Q_UNUSED(value);
    Q_UNUSED(index);
    return false;
}

Qt::ItemFlags Simu104Model::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant Simu104Model::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};
    if (orientation == Qt::Horizontal && section >= 0 && section < s_headers.size())
        return s_headers[section];
    if (orientation == Qt::Vertical)
        return section + 1;
    return {};
}

// ================= 数据加载 =================
void Simu104Model::loadFromDB(int projectId)
{
    beginResetModel();
    m_points.clear();

    auto masterPts = DBManager::instance().loadAllMasterPoints();
    auto mappings  = DBManager::instance().loadPointMappings(projectId);

    // 通过 PointMappingRecord 建立 masterPointId → iedName 映射
    QMap<int, QString> masterIdToIed;
    for (const auto &m : mappings) {
        if (!m.iedName.isEmpty())
            masterIdToIed[m.masterPointId] = m.iedName;
    }

    // 使用 master_point 数据
    for (const auto &mp : masterPts) {
        if (mp.projectId != projectId)
            continue;
        // 仅展示遥信/遥测（类型 1/2），过滤遥控/遥调等
        if (mp.pointType != 1 && mp.pointType != 2)
            continue;

        Simu104Point pt;
        pt.ioa            = mp.ioa;
        pt.masterPointNo  = mp.masterPointNo;
        pt.masterName     = mp.name;
        pt.iedName        = masterIdToIed.value(mp.id);
        pt.pointType      = mp.pointType;
        pt.quality        = "GOOD";
        // 初始值/时间为空，等总召或自发数据填充
        pt.currentValue   = QString();
        pt.updateTime     = QDateTime();

        m_points.append(pt);
    }

    // 按 IOA 排序
    std::sort(m_points.begin(), m_points.end(),
              [](const Simu104Point &a, const Simu104Point &b) { return a.ioa < b.ioa; });

    endResetModel();
}

// ================= 值更新 =================
void Simu104Model::updateYXValue(int ioa, bool on, quint8 quality,
                                 const QDateTime &ts)
{
    int row = findRowByIOA(ioa);
    if (row < 0) return;

    m_points[row].currentValue = on ? "合" : "分";
    m_points[row].quality = (quality & 0x10) ? "BAD" : "GOOD";   // IV(bit4)=无效
    m_points[row].updateTime = ts.isValid() ? ts : QDateTime::currentDateTime();

    QModelIndex idx = index(row, ColValue);
    emit dataChanged(idx, idx, {Qt::DisplayRole});

    QModelIndex timeIdx = index(row, ColTime);
    emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

    QModelIndex qIdx = index(row, ColQuality);
    emit dataChanged(qIdx, qIdx, {Qt::DisplayRole});

    emit pointChanged(ioa, m_points[row].currentValue);
}

void Simu104Model::updateYCValue(int ioa, float value, quint8 quality,
                                 const QDateTime &ts)
{
    int row = findRowByIOA(ioa);
    if (row < 0) return;

    m_points[row].currentValue = QString::number(value, 'f', 2);
    m_points[row].quality = (quality & 0x10) ? "BAD" : "GOOD";   // IV(bit4)=无效
    m_points[row].updateTime = ts.isValid() ? ts : QDateTime::currentDateTime();

    QModelIndex idx = index(row, ColValue);
    emit dataChanged(idx, idx, {Qt::DisplayRole});

    QModelIndex timeIdx = index(row, ColTime);
    emit dataChanged(timeIdx, timeIdx, {Qt::DisplayRole});

    QModelIndex qIdx = index(row, ColQuality);
    emit dataChanged(qIdx, qIdx, {Qt::DisplayRole});

    emit pointChanged(ioa, m_points[row].currentValue);
}

int Simu104Model::findRowByIOA(int ioa) const
{
    for (int i = 0; i < m_points.size(); ++i) {
        if (m_points[i].ioa == ioa)
            return i;
    }
    return -1;
}

int Simu104Model::yxCount() const
{
    int cnt = 0;
    for (const auto &pt : m_points)
        if (pt.pointType == 1) cnt++;
    return cnt;
}

int Simu104Model::ycCount() const
{
    int cnt = 0;
    for (const auto &pt : m_points)
        if (pt.pointType == 2) cnt++;
    return cnt;
}

QStringList Simu104Model::uniqueIEDNames() const
{
    QSet<QString> names;
    for (const auto &pt : m_points) {
        if (!pt.iedName.isEmpty())
            names.insert(pt.iedName);
    }
    QStringList list = names.values();
    list.sort();
    return list;
}
