#include "pointmatchtablemodel.h"
#include <algorithm>
PointMatchTableModel::PointMatchTableModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}
void PointMatchTableModel::setStatusPresentation(StatusPresentation presentation, int statusColumn, int reasonColumn)
{
    beginResetModel();
    m_statusPresentation = presentation;
    m_statusColumn = statusColumn;
    m_reasonColumn = reasonColumn;
    endResetModel();
}
QString PointMatchTableModel::presentationStatus(const PointMatchTableRow& row) const
{
    const auto& status = row.status;
    if (status == "PASS" || status == "UPDATED" || status == "COMPLETED" || status == "ACCEPTED") return "PASS";
    if (status == "SENDING" || status == "IN_PROGRESS") return "SENDING";
    if (status == "UNMAPPED" || status == "UNAVAILABLE" || status == "AMBIGUOUS" || status == "UNEXPECTED") return "BLOCKED";
    if (status.isEmpty() || status == "PENDING" || status == "UNTESTED" || status == "PAUSED" || status == "OUT_OF_SCOPE") {
        if (row.availability == "BLOCKED" || (row.availability == "WAITING"
                && m_statusPresentation != StatusPresentation::ManualConfirmation)) return "BLOCKED";
        return "UNTESTED";
    }
    return "FAIL";
}
QString PointMatchTableModel::presentationText(const PointMatchTableRow& row) const
{
    const auto status = presentationStatus(row);
    const bool manual = m_statusPresentation == StatusPresentation::ManualConfirmation;
    if (status == "BLOCKED") return manual ? QStringLiteral("不可校核") : QStringLiteral("不可执行");
    if (status == "UNTESTED") return manual
        ? row.availability == "WAITING" ? QStringLiteral("待接收") : QStringLiteral("待人工确认")
        : QStringLiteral("待执行");
    if (status == "SENDING") return QStringLiteral("执行中");
    if (status == "PASS") return manual ? QStringLiteral("通过（人工确认）") : QStringLiteral("模型已更新");
    return QStringLiteral("异常");
}
QString PointMatchTableModel::presentationReason(const PointMatchTableRow& row) const
{
    auto reason = row.cells.value(m_reasonColumn);
    const auto original = row.cells.value(m_statusColumn);
    const auto status = presentationStatus(row);
    // Keep the detailed outcome when the status cell is reduced to one of five groups.
    if (m_statusPresentation != StatusPresentation::ManualConfirmation
        && (status == "PASS" || status == "FAIL" || row.status == "PAUSED" || row.status == "OUT_OF_SCOPE")
        && presentationText(row) != original && !original.isEmpty() && !reason.contains(original))
        reason = original + (reason.isEmpty() ? QString() : QStringLiteral("：") + reason);
    if (!row.availabilityReason.isEmpty() && !reason.contains(row.availabilityReason)
        && (status == "BLOCKED" || status == "UNTESTED"))
        reason += (reason.isEmpty() ? QString() : QStringLiteral("；")) + row.availabilityReason;
    return reason;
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
        { Qt::UserRole + 4, "pointStatus" }, { Qt::UserRole + 5, "pointAvailability" },
        { Qt::UserRole + 6, "availabilityReason" }, { Qt::UserRole + 7, "pointStatusDetail" } };
}
QVariant PointMatchTableModel::data(const QModelIndex& i, int role) const
{
    if (!i.isValid() || i.row() < 0 || i.row() >= m_rows.size() || i.column() >= m_headers.size())
        return { };
    const auto& r = m_rows[i.row()];
    switch (role)
    {
    case Qt::DisplayRole:
        if (m_statusPresentation != StatusPresentation::None) {
            if (i.column() == m_statusColumn) return presentationText(r);
            if (i.column() == m_reasonColumn) return presentationReason(r);
        }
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
        if (m_statusPresentation != StatusPresentation::None && i.column() == m_statusColumn)
            return presentationStatus(r);
        return r.status;
    case Qt::UserRole + 5:
        return r.availability;
    case Qt::UserRole + 6:
        return r.availabilityReason;
    case Qt::UserRole + 7:
        return m_statusPresentation == StatusPresentation::None ? r.availabilityReason : presentationReason(r);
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
    m_bayOptionsDirty = true;
    endResetModel();
    emit bayOptionsChanged();
}
void PointMatchTableModel::apply(const PointMatchTableRow& r)
{
    const int i = m_index.value(r.key, -1);
    const bool baysChanged = i < 0 ? r.bayId > 0
        : m_rows[i].bayId != r.bayId || m_rows[i].bayName != r.bayName;
    if (baysChanged) m_bayOptionsDirty = true;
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
    if (baysChanged) emit bayOptionsChanged();
}
QVariantList PointMatchTableModel::bayOptions() const
{
    if (m_bayOptionsDirty) {
        QMap<int, QString> bays;
        for (const auto &row : m_rows) if (row.bayId > 0) bays[row.bayId] = row.bayName;
        m_bayOptions = PointMatchTableFilter::bayOptions(bays);
        m_bayOptionsDirty = false;
    }
    return m_bayOptions;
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
bool PointMatchTableFilter::matchesBay(int selected,int point)
{
    return selected==0 || (selected==-1?point==0:selected==point);
}
void PointMatchTableFilter::setBay(int bayId)
{
    if(bayId < -1 || m_bayId==bayId)return;
    m_bayId=bayId;invalidateFilter();
}
QVariantList PointMatchTableFilter::bayOptions(const QMap<int,QString> &bays)
{
    QVariantList result{QVariantMap{{"id",0},{"name",QStringLiteral("全部间隔")}},
                        QVariantMap{{"id",-1},{"name",QStringLiteral("未归属间隔")}}};
    QVector<QPair<int,QString>> entries;
    for(auto it=bays.cbegin();it!=bays.cend();++it)if(it.key()>0)entries.append({it.key(),it.value()});
    std::sort(entries.begin(),entries.end(),[](const auto &a,const auto &b){return a.second.localeAwareCompare(b.second)<0;});
    for(const auto &entry:entries)result.append(QVariantMap{{"id",entry.first},{"name",entry.second}});
    return result;
}
QVariantList PointMatchTableFilter::bayOptions() const
{
    if(auto *model=qobject_cast<PointMatchTableModel*>(sourceModel()))
        return model->bayOptions();
    return bayOptions({});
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
        || row.status == "PAUSED" || row.status == "OUT_OF_SCOPE");
}
bool PointMatchTableFilter::filterAcceptsRow(int i, const QModelIndex&) const
{
    auto* model = qobject_cast<PointMatchTableModel*>(sourceModel());
    if (!model || i >= model->rows().size())
        return false;
    const auto& r = model->rows()[i];
    if(!matchesBay(m_bayId,r.bayId))return false;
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
