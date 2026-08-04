#include "simu61850_filter_proxy.h"
#include "simu61850_model.h"

Simu61850FilterProxy::Simu61850FilterProxy(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void Simu61850FilterProxy::setSearchText(const QString &text)
{
    m_searchText = text.trimmed().toLower();
    invalidateFilter();
}

void Simu61850FilterProxy::setTypeFilter(int pointType)
{
    m_pointType = pointType;
    invalidateFilter();
}

void Simu61850FilterProxy::setIEDFilter(const QString &ied)
{
    m_iedFilter = ied.trimmed().toLower();
    invalidateFilter();
}

void Simu61850FilterProxy::setFCFilter(const QString &fc)
{
    m_fcFilter = fc.trimmed().toLower();
    invalidateFilter();
}

bool Simu61850FilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    auto *model = sourceModel();
    if (!model)
        return true;

    // 类型筛选（1=遥信 2=遥测 3=遥控 4=遥调，0=全部）
    if (m_pointType != 0) {
        QModelIndex typeIdx = model->index(sourceRow, Simu61850Model::ColType, sourceParent);
        QString typeStr = model->data(typeIdx, Qt::DisplayRole).toString();
        if (m_pointType == 1 && typeStr != "遥信") return false;
        if (m_pointType == 2 && typeStr != "遥测") return false;
        if (m_pointType == 3 && typeStr != "遥控") return false;
        if (m_pointType == 4 && typeStr != "遥调") return false;
    }

    // IED 筛选
    if (!m_iedFilter.isEmpty() && m_iedFilter != "全部") {
        QModelIndex iedIdx = model->index(sourceRow, Simu61850Model::ColIED, sourceParent);
        QString iedName = model->data(iedIdx, Qt::DisplayRole).toString().toLower();
        if (iedName != m_iedFilter) return false;
    }

    // FC 筛选
    if (!m_fcFilter.isEmpty() && m_fcFilter != "全部") {
        QModelIndex fcIdx = model->index(sourceRow, Simu61850Model::ColFC, sourceParent);
        QString fc = model->data(fcIdx, Qt::DisplayRole).toString().toLower();
        if (fc != m_fcFilter) return false;
    }

    // 文本搜索：匹配名称 / IED / Reference
    if (!m_searchText.isEmpty()) {
        static const int searchCols[] = {
            Simu61850Model::ColName,
            Simu61850Model::ColIED,
            Simu61850Model::ColRef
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
