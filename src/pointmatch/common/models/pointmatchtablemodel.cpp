#include "pointmatchtablemodel.h"
PointMatchTableModel::PointMatchTableModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}
int PointMatchTableModel::rowCount(const QModelIndex& p) const
{
    return p.isValid() ? 0 : m_rows.size();
}
int PointMatchTableModel::columnCount(const QModelIndex& p) const
{
    return p.isValid() ? 0 : m_headers.size();
}
QHash<int, QByteArray> PointMatchTableModel::roleNames() const
{
    return { { Qt::DisplayRole, "display" }, { Qt::UserRole, "pointKey" }, { Qt::UserRole + 1, "choices" },
        { Qt::UserRole + 2, "choice" }, { Qt::UserRole + 3, "choiceEnabled" },
        { Qt::UserRole + 4, "pointStatus" } };
}
QVariant PointMatchTableModel::data(const QModelIndex& i, int role) const
{
    if (!i.isValid() || i.row() < 0 || i.row() >= m_rows.size() || i.column() >= m_headers.size())
        return { };
    const auto& r = m_rows[i.row()];
    switch (role)
    {
    case Qt::DisplayRole:
        return r.cells.value(i.column());
    case Qt::UserRole:
        return r.key;
    case Qt::UserRole + 1:
        return r.choices;
    case Qt::UserRole + 2:
        return r.choice;
    case Qt::UserRole + 3:
        return r.choiceEnabled;
    case Qt::UserRole + 4:
        return r.status;
    default:
        return { };
    }
}
QVariant PointMatchTableModel::headerData(int s, Qt::Orientation o, int r) const
{
    return o == Qt::Horizontal && r == Qt::DisplayRole ? m_headers.value(s) : QVariant();
}
void PointMatchTableModel::load(const QStringList& headers, QVector<PointMatchTableRow> rows)
{
    beginResetModel();
    m_headers = headers;
    m_rows = std::move(rows);
    m_index.clear();
    for (int i = 0; i < m_rows.size(); ++i)
        m_index.insert(m_rows[i].key, i);
    endResetModel();
}
void PointMatchTableModel::apply(const PointMatchTableRow& r)
{
    const int i = m_index.value(r.key, -1);
    if (i < 0)
    {
        const int n = m_rows.size();
        beginInsertRows({ }, n, n);
        m_index.insert(r.key, n);
        m_rows.append(r);
        endInsertRows();
    }
    else
    {
        m_rows[i] = r;
        emit dataChanged(index(i, 0), index(i, m_headers.size() - 1));
    }
}
PointMatchTableRow PointMatchTableModel::row(const QString& key) const
{
    return m_rows.value(m_index.value(key, -1));
}
PointMatchTableFilter::PointMatchTableFilter(QObject* p)
    : QSortFilterProxyModel(p)
{
    setDynamicSortFilter(true);
}
void PointMatchTableFilter::filter(int t, const QString& s, bool f)
{
    m_type = t;
    m_search = s.trimmed();
    m_failuresOnly = f;
    invalidateFilter();
}
QString PointMatchTableFilter::keyAt(int r) const
{
    return data(index(r, 0), Qt::UserRole).toString();
}
void PointMatchTableFilter::setSearchColumns(const QVector<int>& columns)
{
    m_searchColumns = columns;
    invalidateFilter();
}
bool PointMatchTableFilter::isException(const PointMatchTableRow& row)
{
    return !(row.status.isEmpty() || row.status == "UPDATED" || row.status == "COMPLETED"
        || row.status == "PENDING" || row.status == "ACCEPTED" || row.status == "PASS"
        || row.status == "PAUSED");
}
bool PointMatchTableFilter::filterAcceptsRow(int i, const QModelIndex&) const
{
    auto* model = qobject_cast<PointMatchTableModel*>(sourceModel());
    if (!model || i >= model->rows().size())
        return false;
    const auto& r = model->rows()[i];
    if (m_type && r.type != m_type)
        return false;
    if (m_failuresOnly && !isException(r))
        return false;
    if (m_search.isEmpty()) return true;
    if (m_searchColumns.isEmpty())
        return r.cells.join(' ').contains(m_search, Qt::CaseInsensitive);
    QStringList searchable;
    for (int column : m_searchColumns)
        searchable.append(r.cells.value(column));
    return searchable.join(' ').contains(m_search, Qt::CaseInsensitive);
}
