#include "columnfilterproxymodel.h"

ColumnFilterProxyModel::ColumnFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    // 不开启 dynamicSortFilter：模拟点表数据高频刷新，
    // 由业务代理在筛选条件变化时手动 invalidateFilter，避免每次
    // dataChanged 都触发全量重筛。
}

void ColumnFilterProxyModel::setColumnFilter(int column, const QString &text)
{
    const QString normalized = text.trimmed();

    if (normalized.isEmpty())
        m_filters.remove(column);
    else
        m_filters[column] = normalized;

    invalidateFilter();
}

void ColumnFilterProxyModel::clearAllFilters()
{
    if (m_filters.isEmpty())
        return;

    m_filters.clear();
    invalidateFilter();
}

QString ColumnFilterProxyModel::columnFilter(int column) const
{
    return m_filters.value(column);
}

bool ColumnFilterProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    if (!sourceModel())
        return QSortFilterProxyModel::lessThan(left, right);

    // 点号/序号等数值列若按字符串比较会出现 "10" < "9" 的错序，
    // 因此两侧都能转成数值时按数值比较。
    const QVariant lv = sourceModel()->data(left, Qt::DisplayRole);
    const QVariant rv = sourceModel()->data(right, Qt::DisplayRole);

    bool lok = false;
    bool rok = false;
    const double ln = lv.toDouble(&lok);
    const double rn = rv.toDouble(&rok);
    if (lok && rok)
        return ln < rn;

    return lv.toString().compare(rv.toString(), Qt::CaseInsensitive) < 0;
}

bool ColumnFilterProxyModel::filterAcceptsRow(int sourceRow,
                                              const QModelIndex &sourceParent) const
{
    if (!sourceModel())
        return true;

    // 所有已设置条件的列都须匹配（不区分大小写的包含比较）
    for (auto it = m_filters.cbegin(); it != m_filters.cend(); ++it) {
        const int column = it.key();
        const QString &filter = it.value();

        if (column < 0 || column >= sourceModel()->columnCount(sourceParent))
            continue;

        const QModelIndex index = sourceModel()->index(sourceRow, column, sourceParent);
        const QString value = sourceModel()->data(index, Qt::DisplayRole).toString();

        if (!value.contains(filter, Qt::CaseInsensitive))
            return false;
    }

    return true;
}
