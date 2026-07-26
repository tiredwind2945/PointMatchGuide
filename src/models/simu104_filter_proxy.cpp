#include "simu104_filter_proxy.h"
#include "simu104_model.h"

Simu104FilterProxy::Simu104FilterProxy(QObject *parent)
    : QSortFilterProxyModel(parent)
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

    // 类型筛选
    if (m_pointType != 0) {
        QModelIndex typeIdx = model->index(sourceRow, Simu104Model::ColType, sourceParent);
        QString typeStr = model->data(typeIdx, Qt::DisplayRole).toString();
        if (m_pointType == 1 && typeStr != "遥信") return false;
        if (m_pointType == 2 && typeStr != "遥测") return false;
    }

    // IED 筛选
    if (!m_iedFilter.isEmpty() && m_iedFilter != "全部") {
        QModelIndex iedIdx = model->index(sourceRow, Simu104Model::ColIED, sourceParent);
        QString iedName = model->data(iedIdx, Qt::DisplayRole).toString().toLower();
        if (iedName != m_iedFilter) return false;
    }

    // 文本搜索：匹配 IOA / 名称 / IED / 当前值
    if (!m_searchText.isEmpty()) {
        static const int searchCols[] = {
            Simu104Model::ColIOA,
            Simu104Model::ColName,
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

    return true;
}
