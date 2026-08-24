#include "simu104model.h"
#include "dbmanager.h"
#include "core/simu104mappingpolicy.h"
#include <QColor>
#include <QSet>

const QStringList Simu104Model::s_headers =
    QStringList() << "RCD点号" << "RCD名称" << "RCD引用" << "类型"
                  << "主站IOA" << "主站点号" << "主站名称" << "映射状态" << "IED"
                  << "当前值" << "品质" << "更新时间"
                  << "动作时间" << "复归时间" << "人工确认";

// (类型, IOA) → 复合键：避免不同点类型共用同一 IOA 序号时索引互相覆盖
// （遥信从 1 起、遥控段也常从 1 起，跨类型同号在实际点表中是可能出现的）
static quint64 ioaKey(int ioa, int pointType)
{
    return (static_cast<quint64>(static_cast<quint32>(pointType)) << 32)
         | static_cast<quint32>(ioa);
}

// QDS 品质字节 → 显示文本（IEC 60870-5-101 QDS）：
//   bit7 IV 无效 → BAD；其余非 GOOD 位（OV/BL/SB/NT）单独列出，便于识别溢出/封锁等状态
static QString qualityText(quint8 q)
{
    if (q & 0x80)
        return QStringLiteral("BAD");          // IV：值无效
    QStringList flags;
    if (q & 0x40) flags << QStringLiteral("OV");  // 溢出
    if (q & 0x10) flags << QStringLiteral("BL");  // 封锁
    if (q & 0x08) flags << QStringLiteral("SB");  // 取代
    if (q & 0x04) flags << QStringLiteral("NT");  // 非当前值
    return flags.isEmpty() ? QStringLiteral("GOOD") : flags.join(QLatin1Char('+'));
}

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
        case ColRcdPointNo: return pt.rcdPointNo;
        case ColRcdName: return pt.rcdName;
        case ColRcdReference: return pt.rcdReference;
        case ColType:     return pointTypeName(pt.pointType);
        case ColIOA:      return pt.masterPointId > 0 ? QVariant(pt.ioa) : QVariant();
        case ColPointNo:  return pt.masterPointId > 0 ? QVariant(pt.masterPointNo) : QVariant();
        case ColName:     return pt.masterName;
        case ColIED:      return pt.iedName;
        case ColMappingState: return pt.mappingState;
        case ColValue:    return pt.currentValue;
        case ColQuality:  return pt.quality;
        case ColTime:     return pt.updateTime.isValid() ? pt.updateTime.toString("HH:mm:ss.zzz") : "";
        case ColActionTime: return pt.actionTime.isValid() ? pt.actionTime.toString("HH:mm:ss.zzz") : "";
        case ColResetTime:  return pt.resetTime.isValid() ? pt.resetTime.toString("HH:mm:ss.zzz") : "";
        case ColManualResult: return pt.manualResult;
        }
    }

    // 当前值列居中对齐
    if (role == Qt::TextAlignmentRole && col == ColValue)
        return Qt::AlignCenter;

    // 人工确认结果着色：已完成=绿 / 未完成=红
    if (role == Qt::ForegroundRole && col == ColManualResult) {
        if (pt.manualResult == "已完成")
            return QColor(0, 128, 0);
        if (pt.manualResult == "未完成")
            return QColor(200, 0, 0);
    }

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

    auto mappings  = DBManager::instance().loadPointMappings(projectId);

    // point_mapping 以 RCD 为聚合根；即使没有主站关联，也必须保留 RCD 行。
    for (const auto &m : mappings) {
        if (m.rcdPointId <= 0 || m.rcdPointType < PointType::YX
                || m.rcdPointType > PointType::YT)
            continue;

        Simu104Point pt;
        pt.mappingId      = m.id;
        pt.rcdPointId     = m.rcdPointId;
        pt.rcdPointNo     = m.rcdPointNo;
        pt.rcdName        = m.rcdPointName;
        pt.rcdReference   = m.rcdReference;
        pt.masterPointId  = m.masterPointId;
        pt.ioa            = m.masterPointId > 0 ? m.masterIoa : 0;
        pt.asdu           = m.masterPointId > 0 ? m.masterAsdu : 0;
        pt.masterPointNo  = m.masterPointNo;
        pt.masterName     = m.masterPointName;
        pt.iedName        = m.iedName;
        pt.pointType      = m.rcdPointType;
        const auto state = simu104MappingState(m);
        pt.masterMapped = state != Simu104MappingState::Unmapped;
        if (state == Simu104MappingState::Unmapped)
            pt.mappingState = QStringLiteral("未映射");
        else if (state == Simu104MappingState::TypeMismatch)
            pt.mappingState = QStringLiteral("类型不一致");
        else
            pt.mappingState = QStringLiteral("已映射");
        pt.quality        = "GOOD";
        // 初始值/时间为空，等总召或自发数据填充
        pt.currentValue   = QString();
        pt.updateTime     = QDateTime();
        if (m.checkStatus == "PASS")
            pt.manualResult = QStringLiteral("已完成");
        else if (m.checkStatus == "FAIL" || m.checkStatus == "TIMEOUT")
            pt.manualResult = QStringLiteral("未完成");

        m_points.append(pt);
    }

    // RCD 基准顺序：先类型、再类型内点号，确保无主站映射行位置稳定。
    std::sort(m_points.begin(), m_points.end(),
              [](const Simu104Point &a, const Simu104Point &b) {
                  return a.pointType == b.pointType
                      ? a.rcdPointNo < b.rcdPointNo : a.pointType < b.pointType;
              });

    // 只索引有效主站 IOA；列表保留重复映射，接收数据会显式更新所有命中行。
    m_ioaToRows.clear();
    for (int i = 0; i < m_points.size(); ++i) {
        if (m_points[i].mappingState != QStringLiteral("已映射"))
            continue;
        const quint64 key = ioaKey(m_points[i].ioa, m_points[i].pointType);
        m_ioaToRows[key].append(i);
    }

    endResetModel();
}

// ================= 值更新 =================
void Simu104Model::updateYXValue(int ioa, bool on, quint8 quality,
                                 const QDateTime &ts)
{
    const QDateTime t = ts.isValid() ? ts : QDateTime::currentDateTime();
    const auto rows = m_ioaToRows.value(ioaKey(ioa, PointType::YX));
    for (int row : rows) {
        m_points[row].currentValue = on ? "合" : "分";
        m_points[row].quality = qualityText(quality);
        m_points[row].updateTime = t;
        if (on) m_points[row].actionTime = t;
        else m_points[row].resetTime = t;
        emit dataChanged(index(row, ColValue), index(row, ColResetTime), {Qt::DisplayRole});
    }
    if (!rows.isEmpty()) emit pointChanged(ioa, on ? QStringLiteral("合") : QStringLiteral("分"));
}

void Simu104Model::setManualResult(int row, const QString &result)
{
    if (row < 0 || row >= m_points.size())
        return;
    m_points[row].manualResult = result;
    const QModelIndex idx = index(row, ColManualResult);
    emit dataChanged(idx, idx, {Qt::DisplayRole});
}

void Simu104Model::updateYCValue(int ioa, float value, quint8 quality,
                                 const QDateTime &ts)
{
    const auto rows = m_ioaToRows.value(ioaKey(ioa, PointType::YC));
    const QString text = QString::number(value, 'f', 2);
    for (int row : rows) {
        m_points[row].currentValue = text;
        m_points[row].quality = qualityText(quality);
        m_points[row].updateTime = ts.isValid() ? ts : QDateTime::currentDateTime();
        emit dataChanged(index(row, ColValue), index(row, ColTime), {Qt::DisplayRole});
    }
    if (!rows.isEmpty()) emit pointChanged(ioa, text);
}

int Simu104Model::findRowByIOA(int ioa, int pointType) const
{
    if (pointType != PointType::Unknown)
        return m_ioaToRows.value(ioaKey(ioa, pointType)).value(0, -1);
    // 不带类型调用（兼容旧语义）：按 IOA 返回首行
    for (int i = 0; i < m_points.size(); ++i)
        if (m_points[i].mappingState == QStringLiteral("已映射")
                && m_points[i].ioa == ioa)
            return i;
    return -1;
}

QList<int> Simu104Model::distinctAsdu() const
{
    QSet<int> asdus;
    for (const auto &pt : m_points)
        // 类型冲突和未映射行不参与协议收发，也不能污染通道 ASDU 校验。
        if (pt.mappingState == QStringLiteral("已映射") && pt.asdu > 0)
            asdus.insert(pt.asdu);
    QList<int> list = asdus.values();
    std::sort(list.begin(), list.end());
    return list;
}

int Simu104Model::yxCount() const
{
    int cnt = 0;
    for (const auto &pt : m_points)
        if (pt.pointType == PointType::YX) cnt++;
    return cnt;
}

int Simu104Model::ycCount() const
{
    int cnt = 0;
    for (const auto &pt : m_points)
        if (pt.pointType == PointType::YC) cnt++;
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
