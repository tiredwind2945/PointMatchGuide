#include "simu_table_model.h"

SimuTableModel::SimuTableModel(const QStringList &headers, QObject *parent)
    : QAbstractTableModel(parent), m_headers(headers)
{
}

int SimuTableModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_rows.size();
}

int SimuTableModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_headers.size();
}

QVariant SimuTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};

    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        int col = index.column();
        if (col < m_rows[index.row()].size())
            return m_rows[index.row()][col];
    }
    return {};
}

bool SimuTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role != Qt::EditRole)
        return false;

    int row = index.row();
    int col = index.column();
    if (row >= m_rows.size() || col >= m_headers.size())
        return false;

    m_rows[row][col] = value.toString();
    emit dataChanged(index, index, {role});
    return true;
}

Qt::ItemFlags SimuTableModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable;
}

QVariant SimuTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};

    if (orientation == Qt::Horizontal && section < m_headers.size())
        return m_headers[section];

    if (orientation == Qt::Vertical)
        return section + 1;

    return {};
}

void SimuTableModel::setRowCount(int rows)
{
    if (rows < 0) return;

    if (rows > m_rows.size()) {
        beginInsertRows(QModelIndex(), m_rows.size(), rows - 1);
        int cols = m_headers.size();
        for (int i = m_rows.size(); i < rows; ++i) {
            QStringList row;
            for (int c = 0; c < cols; ++c)
                row += QString();
            m_rows.append(row);
        }
        endInsertRows();
    } else if (rows < m_rows.size()) {
        beginRemoveRows(QModelIndex(), rows, m_rows.size() - 1);
        m_rows.remove(rows, m_rows.size() - rows);
        endRemoveRows();
    }
}

void SimuTableModel::setCellData(int row, int col, const QVariant &value)
{
    if (row < 0 || row >= m_rows.size() || col < 0 || col >= m_headers.size())
        return;

    m_rows[row][col] = value.toString();
    QModelIndex idx = index(row, col);
    emit dataChanged(idx, idx, {Qt::EditRole});
}

void SimuTableModel::clearData()
{
    if (m_rows.isEmpty()) return;
    beginRemoveRows(QModelIndex(), 0, m_rows.size() - 1);
    m_rows.clear();
    endRemoveRows();
}
