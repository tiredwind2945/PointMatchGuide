#include "filecontentmodel.h"

int FileContentModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_visible.size(); }

QVariant FileContentModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size()) return {};
    const auto &row = m_rows.at(m_visible.at(index.row()));
    if (role == Qt::UserRole + 1) return row.cells;
    if (role == Qt::UserRole + 2) return row.details;
    return {};
}

QHash<int, QByteArray> FileContentModel::roleNames() const { return {{Qt::UserRole + 1,"cells"},{Qt::UserRole + 2,"details"}}; }

QVector<QStringList> FileContentModel::visibleRows() const
{
    QVector<QStringList> result;
    result.reserve(m_visible.size());
    for (const int row : m_visible) result.append(m_rows.at(row).cells);
    return result;
}

QVariantMap FileContentModel::pointAt(int visibleRow) const
{
    if (visibleRow < 0 || visibleRow >= m_visible.size()) return {};
    const auto &row = m_rows.at(m_visible.at(visibleRow));
    return {{QStringLiteral("cells"), row.cells}, {QStringLiteral("details"), row.details},
        {QStringLiteral("type"), row.type}, {QStringLiteral("ied"), row.ied},
        {QStringLiteral("reference"), row.reference}};
}

void FileContentModel::replace(QVector<FileContentRow> rows)
{
    beginResetModel(); m_rows = std::move(rows); m_visible.clear();
    for (int i = 0; i < m_rows.size(); ++i) m_visible.append(i);
    endResetModel(); emit countChanged();
}

void FileContentModel::filter(const QString &keyword, const QString &type, const QString &ied)
{
    const QString key = keyword.trimmed();
    QList<int> visible;
    for (int i = 0; i < m_rows.size(); ++i) {
        const auto &row = m_rows.at(i);
        if ((!type.isEmpty() && row.type != type) || (!ied.isEmpty() && row.ied != ied)) continue;
        bool matches = key.isEmpty() || row.details.contains(key, Qt::CaseInsensitive);
        for (const auto &cell : row.cells) matches = matches || cell.contains(key, Qt::CaseInsensitive);
        if (matches) visible.append(i);
    }
    if (visible == m_visible) return;
    beginResetModel(); m_visible = std::move(visible);
    endResetModel(); emit countChanged();
}
