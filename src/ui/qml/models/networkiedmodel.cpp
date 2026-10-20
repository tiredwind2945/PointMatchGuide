#include "networkiedmodel.h"
#include <QSet>

NetworkIedModel::NetworkIedModel(QObject *parent) : QAbstractListModel(parent) {}

int NetworkIedModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant NetworkIedModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0
        || index.row() < 0 || index.row() >= m_rows.size()) return {};
    const auto &row = m_rows.at(index.row());
    switch (role) {
    case NameRole: return row.name;
    case IpRole: return row.ip;
    case IpBRole: return row.ipB;
    case SelectedRole: return row.selected;
    case SourceIndexRole: return index.row();
    case SearchARole: return row.searchA;
    case SearchBRole: return row.searchB;
    default: return {};
    }
}

QHash<int, QByteArray> NetworkIedModel::roleNames() const
{
    return {{NameRole, "iedName"}, {IpRole, "ip"}, {IpBRole, "ipB"},
            {SelectedRole, "selected"}, {SourceIndexRole, "sourceIndex"},
            {SearchARole, "searchA"}, {SearchBRole, "searchB"}};
}

void NetworkIedModel::replace(const QVector<QVariantMap> &ieds, const QStringList &selected)
{
    const QSet<QString> selection(selected.cbegin(), selected.cend());
    beginResetModel();
    m_rows.clear(); m_rowByName.clear();
    m_snapshot.clear(); m_snapshotDirty = true;
    m_rows.reserve(ieds.size()); m_rowByName.reserve(ieds.size());
    for (const auto &ied : ieds) {
        Row row;
        row.name = ied.value("name").toString();
        row.ip = ied.value("ip").toString();
        row.ipB = ied.value("ip_b").toString();
        row.searchA = row.name + QLatin1Char(' ') + row.ip;
        row.searchB = row.searchA + QLatin1Char(' ') + row.ipB;
        row.selected = selection.contains(row.name);
        m_rowByName.insert(row.name, m_rows.size());
        m_rows.append(std::move(row));
    }
    endResetModel();
}

int NetworkIedModel::rowForName(const QString &name) const
{
    return m_rowByName.value(name, -1);
}

bool NetworkIedModel::isSelected(int row) const
{
    return row >= 0 && row < m_rows.size() && m_rows.at(row).selected;
}

bool NetworkIedModel::setSelected(int row, bool selected)
{
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).selected == selected) return false;
    m_rows[row].selected = selected;
    m_snapshotDirty = true;
    emit dataChanged(index(row), index(row), {SelectedRole});
    return true;
}

bool NetworkIedModel::setAllSelected(bool selected)
{
    int first = -1, last = -1;
    for (int row = 0; row < m_rows.size(); ++row) {
        if (m_rows.at(row).selected == selected) continue;
        m_rows[row].selected = selected;
        if (first < 0) first = row;
        last = row;
    }
    if (first < 0) return false;
    m_snapshotDirty = true;
    emit dataChanged(index(first), index(last), {SelectedRole});
    return true;
}

QVariantList NetworkIedModel::snapshot() const
{
    // Protocol readiness also reads snapshots; reuse them until selection or source data changes.
    if (!m_snapshotDirty) return m_snapshot;
    QVariantList rows;
    rows.reserve(m_rows.size());
    for (const auto &row : m_rows)
        rows.append(QVariantMap{{"name", row.name}, {"ip", row.ip}, {"ipB", row.ipB}, {"selected", row.selected}});
    m_snapshot = std::move(rows);
    m_snapshotDirty = false;
    return m_snapshot;
}
