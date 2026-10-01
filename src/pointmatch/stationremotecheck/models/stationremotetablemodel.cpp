#include "stationremotetablemodel.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "projectdata/pointtypes.h"

namespace {
const QStringList headers = {"选择", "RCD 点号", "类型", "RCD 点名称", "RCD Reference", "61850 Reference", "测试值", "实际值", "最近状态", "误差(%)", "失败原因"};
QString statusText(const QString &s) {
    if (s == "PASS") return QStringLiteral("通过");
    if (s == "FAIL") return QStringLiteral("失败");
    if (s == "TIMEOUT") return QStringLiteral("超时");
    if (s == "SKIP") return QStringLiteral("跳过");
    return QStringLiteral("未测");
}
}
StationRemoteTableModel::StationRemoteTableModel(QObject *parent) : QAbstractTableModel(parent) {}
int StationRemoteTableModel::rowCount(const QModelIndex &p) const { return p.isValid() ? 0 : m_rows.size(); }
int StationRemoteTableModel::columnCount(const QModelIndex &p) const { return p.isValid() ? 0 : headers.size(); }
QHash<int,QByteArray> StationRemoteTableModel::roleNames() const { return {{Qt::DisplayRole,"display"},{Qt::UserRole,"chosen"},{Qt::UserRole+1,"executable"},{Qt::UserRole+2,"sessionText"},{Qt::UserRole+3,"currentPoint"}}; }
QVariant StationRemoteTableModel::headerData(int s, Qt::Orientation o, int role) const { return role == Qt::DisplayRole && o == Qt::Horizontal ? headers.value(s) : QVariant{}; }
const PointMappingRecord &StationRemoteTableModel::row(int i) const { static const PointMappingRecord empty; return i >= 0 && i < m_rows.size() ? m_rows.at(i) : empty; }
bool StationRemoteTableModel::selected(int i) const { return i >= 0 && i < m_rows.size() && m_selected.contains(m_rows.at(i).rcdPointId); }
QVariant StationRemoteTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const auto &m = m_rows.at(index.row());
    if (role == Qt::UserRole) return selected(index.row());
    if (role == Qt::UserRole+1) return StationRemoteCheckPolicy::hasRcdScdMapping(m);
    if (role == Qt::UserRole+3) return m_currentMapping > 0 && m.id == m_currentMapping;
    if (role == Qt::UserRole+2) {
        if (!m_hasSession) return m.checkStatus.isEmpty() || m.checkStatus == "UNTESTED"
            ? QStringLiteral("尚未执行") : QStringLiteral("历史结果");
        if (!m_sessionIds.contains(m.id)) return QStringLiteral("未参与本轮");
        if (m_results.contains(m.id)) return QStringLiteral("本轮已完成");
        if (m.id == m_currentMapping) return QStringLiteral("本轮执行中");
        return m_sessionEnded ? QStringLiteral("本轮未完成") : QStringLiteral("本轮待执行");
    }
    if (role != Qt::DisplayRole) return {};
    const bool fresh = m_results.contains(m.id); const auto r = m_results.value(m.id);
    switch (index.column()) {
    case 0: return QString();
    case 1: return m.rcdPointNo;
    case 2: return pointTypeName(m.rcdPointType);
    case 3: return m.rcdPointName;
    case 4: return m.rcdReference;
    case 5: return m.scdReference;
    case 6: return fresh ? r.sent : m.testValueSent;
    case 7: return fresh ? r.recv : m.testValueRecv;
    case 8: return !StationRemoteCheckPolicy::hasRcdScdMapping(m) ? QStringLiteral("未关联") : statusText(fresh ? r.status : m.checkStatus);
    case 9: return (fresh ? r.status : m.checkStatus) == "PASS" || (fresh ? r.status : m.checkStatus) == "FAIL" ? QString::number(fresh ? r.error : m.testError,'f',2) : QString();
    case 10: return fresh ? r.reason : m.testReason;
    } return {};
}
void StationRemoteTableModel::load(QVector<PointMappingRecord> rows)
{
    beginResetModel(); m_rows = std::move(rows); m_selected.clear(); m_results.clear(); m_byMapping.clear();
    m_sessionIds.clear(); m_currentMapping = 0; m_hasSession = false; m_sessionEnded = false;
    for (int i=0; i<m_rows.size(); ++i) { const auto &m=m_rows.at(i); if (m.id>0) m_byMapping.insert(m.id,i); if (StationRemoteCheckPolicy::hasRcdScdMapping(m)) m_selected.insert(m.rcdPointId); }
    endResetModel();
}
void StationRemoteTableModel::selectRow(int i, bool enabled)
{
    if (i<0 || i>=m_rows.size() || !StationRemoteCheckPolicy::hasRcdScdMapping(m_rows.at(i))) return;
    if (enabled) m_selected.insert(m_rows.at(i).rcdPointId); else m_selected.remove(m_rows.at(i).rcdPointId);
    emit dataChanged(index(i,0),index(i,0),{Qt::UserRole});
}
void StationRemoteTableModel::apply(const PtmResult &r)
{
    const int i=m_byMapping.value(r.mappingId,-1); if (i<0) return;
    m_results.insert(r.mappingId,r);
    if (m_currentMapping == r.mappingId) m_currentMapping = 0;
    auto &m=m_rows[i]; m.checkStatus=r.status; m.testValueSent=r.sent; m.testValueRecv=r.recv; m.testReason=r.reason; m.testError=r.error;
    emit dataChanged(index(i,0),index(i,columnCount()-1));
}
void StationRemoteTableModel::clearSessionResults() { m_results.clear(); if (rowCount()) emit dataChanged(index(0,0),index(rowCount()-1,columnCount()-1)); }
void StationRemoteTableModel::beginSession(const QVector<int> &mappingIds)
{
    m_sessionIds = QSet<int>(mappingIds.cbegin(), mappingIds.cend());
    m_currentMapping = 0; m_hasSession = true; m_sessionEnded = false;
    clearSessionResults();
}
void StationRemoteTableModel::setCurrentMapping(int mappingId)
{
    const int previous = m_byMapping.value(m_currentMapping, -1);
    m_currentMapping = m_byMapping.contains(mappingId) ? mappingId : 0;
    const int current = m_byMapping.value(m_currentMapping, -1);
    for (const int row : {previous, current}) if (row >= 0)
        emit dataChanged(index(row,0), index(row,columnCount()-1), {Qt::UserRole+2, Qt::UserRole+3});
}
void StationRemoteTableModel::endSession()
{
    m_currentMapping = 0; m_sessionEnded = true;
    if (rowCount()) emit dataChanged(index(0,0), index(rowCount()-1,columnCount()-1), {Qt::UserRole+2, Qt::UserRole+3});
}
StationRemoteFilter::StationRemoteFilter(QObject *parent) : QSortFilterProxyModel(parent) { setDynamicSortFilter(true); }
void StationRemoteFilter::filter(int type, const QString &scope, const QString &search, bool failed)
{ m_type=type; m_scope=scope; m_search=search.trimmed(); m_failed=failed; invalidateFilter(); }
void StationRemoteFilter::setColumnFilter(int column, const QString &text)
{
    if (!sourceModel() || column <= 0 || column >= sourceModel()->columnCount())
        return;
    const QString value = text.trimmed();
    if (m_columnFilters.value(column) == value)
        return;
    if (value.isEmpty())
        m_columnFilters.remove(column);
    else
        m_columnFilters.insert(column, value);
    invalidateFilter();
}
QString StationRemoteFilter::columnFilter(int column) const
{
    return m_columnFilters.value(column);
}
void StationRemoteFilter::clearColumnFilters()
{
    m_columnFilters.clear();
    invalidateFilter();
}
bool StationRemoteFilter::filterAcceptsRow(int i, const QModelIndex &) const
{
    const auto *model=qobject_cast<const StationRemoteTableModel*>(sourceModel()); if (!model) return false;
    const auto &m=model->row(i);
    if (m_type && m.rcdPointType!=m_type) return false;
    if (!StationRemoteCheckPolicy::matchesScope(m,m_scope)) return false;
    if (m_scope=="UNTESTED" && !m.checkStatus.isEmpty() && m.checkStatus!="UNTESTED") return false;
    if ((m_scope=="FAILED" || m_failed) && m.checkStatus!="FAIL" && m.checkStatus!="TIMEOUT") return false;
    // Match what the operator sees, including the latest execution status/value.
    for (auto it = m_columnFilters.cbegin(); it != m_columnFilters.cend(); ++it) {
        if (!model->data(model->index(i, it.key()), Qt::DisplayRole).toString().contains(it.value(), Qt::CaseInsensitive))
            return false;
    }
    return m_search.isEmpty() || (QString::number(m.rcdPointNo)+" "+m.rcdPointName+" "+m.rcdReference+" "+m.scdReference).contains(m_search,Qt::CaseInsensitive);
}
