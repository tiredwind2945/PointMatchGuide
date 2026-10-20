#include "masterstationvalues.h"

int MasterStationValues::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }

QHash<int, QByteArray> MasterStationValues::roleNames() const
{
    return {{Qt::UserRole+1,"pointType"},{Qt::UserRole+2,"ioa"},{Qt::UserRole+3,"pointValue"},
            {Qt::UserRole+4,"quality"},{Qt::UserRole+5,"timestamp"},{Qt::UserRole+6,"updates"},{Qt::UserRole+7,"searchText"},{Qt::UserRole+8,"pointName"}};
}

QVariant MasterStationValues::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row()<0 || index.row()>=m_rows.size()) return {};
    const auto &r = m_rows.at(index.row());
    const QString type = QStringList{QStringLiteral("遥信"), QStringLiteral("遥测"), QStringLiteral("遥控"), QStringLiteral("遥调")}.value(r.type-1);
    switch (role) {
    case Qt::UserRole+1: return type;
    case Qt::UserRole+2: return r.ioa;
    case Qt::UserRole+3: return r.updates ? r.value : (r.type <= 2 ? QStringLiteral("待接收") : QStringLiteral("命令点"));
    case Qt::UserRole+4: if (!r.updates) return QStringLiteral("—"); return QStringLiteral("0x%1").arg(r.quality, 2, 16, QLatin1Char('0')).toUpper();
    case Qt::UserRole+5: if (!r.updates) return QStringLiteral("—"); return r.timestamp.isValid() ? r.timestamp.toString(Qt::ISODateWithMs) : QStringLiteral("无协议时标");
    case Qt::UserRole+6: return QVariant::fromValue(r.updates);
    case Qt::UserRole+7: return type + QLatin1Char(' ') + r.name;
    case Qt::UserRole+8: return r.name.isEmpty() ? QStringLiteral("未关联点名") : r.name;
    default: return {};
    }
}

bool MasterStationValues::receive(int type, quint32 ioa, const QString &value, quint8 quality, const QDateTime &timestamp)
{
    const quint64 key = (quint64(type) << 32) | ioa;
    auto it = m_indexes.constFind(key);
    if (it != m_indexes.cend()) {
        auto &r = m_rows[*it]; r.value = value; r.quality = quality; r.timestamp = timestamp; ++r.updates;
        emit dataChanged(index(*it), index(*it),
            {Qt::UserRole+3, Qt::UserRole+4, Qt::UserRole+5, Qt::UserRole+6});
    } else {
        if (m_rows.size() >= 10000) return false;
        const int row = m_rows.size(); beginInsertRows({}, row, row);
        m_rows.append({type, ioa, value, quality, timestamp, 1, {}}); m_indexes.insert(key, row); endInsertRows();
    }
    return true;
}

void MasterStationValues::clear()
{
    beginResetModel(); m_rows.clear(); m_indexes.clear();
    for (const auto &p : m_definitions) {
        m_indexes.insert((quint64(p.type) << 32) | p.ioa, m_rows.size());
        m_rows.append({p.type, p.ioa, {}, 0, {}, 0, p.name});
    }
    endResetModel();
}

void MasterStationValues::replace(const QVector<MasterStationPointDefinition> &points)
{
    m_definitions = points;
    clear();
}
