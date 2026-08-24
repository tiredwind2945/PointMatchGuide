#include "simu104filterproxy.h"
#include "simu104model.h"
#include "dbtypes.h"

Simu104FilterProxy::Simu104FilterProxy(QObject *parent)
    : ColumnFilterProxyModel(parent)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void Simu104FilterProxy::setSearchText(const QString &text)
{
    m_searchText = text.trimmed().toLower();
    invalidateFilter();
}

void Simu104FilterProxy::setTypeFilter(int pointType)
{
    m_pointType = pointType;
    invalidateFilter();
}

void Simu104FilterProxy::setIEDFilter(const QString &ied)
{
    m_iedFilter = ied.trimmed().toLower();
    invalidateFilter();
}

bool Simu104FilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    auto *model = sourceModel();
    if (!model)
        return true;

    // 类型筛选（0=全部，其余按点类型中文名比较）
    if (m_pointType != PointType::Unknown) {
        QModelIndex typeIdx = model->index(sourceRow, Simu104Model::ColType, sourceParent);
        QString typeStr = model->data(typeIdx, Qt::DisplayRole).toString();
        if (pointTypeFromName(typeStr) != m_pointType) return false;
    }

    // IED 筛选
    if (!m_iedFilter.isEmpty() && m_iedFilter != "全部") {
        QModelIndex iedIdx = model->index(sourceRow, Simu104Model::ColIED, sourceParent);
        QString iedName = model->data(iedIdx, Qt::DisplayRole).toString().toLower();
        if (iedName != m_iedFilter) return false;
    }

    // 文本搜索：同时覆盖 RCD 基准字段与关联的主站字段。
    if (!m_searchText.isEmpty()) {
        static const int searchCols[] = {
            Simu104Model::ColIOA,
            Simu104Model::ColRcdPointNo,
            Simu104Model::ColRcdName,
            Simu104Model::ColRcdReference,
            Simu104Model::ColName,
            Simu104Model::ColMappingState,
            Simu104Model::ColIED,
            Simu104Model::ColValue
        };

        bool matched = false;
        for (int col : searchCols) {
            QModelIndex idx = model->index(sourceRow, col, sourceParent);
            QString val = model->data(idx, Qt::DisplayRole).toString().toLower();
            if (val.contains(m_searchText)) {
                matched = true;
                break;
            }
        }
        if (!matched) return false;
    }

    // 叠加基类逐列过滤条件（表头过滤框），与业务规则为"与"关系
    return ColumnFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
}
