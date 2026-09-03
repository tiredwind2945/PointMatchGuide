#include "projectdata/pointtypes.h"
#include "mappingfilterproxy.h"
#include "mappingmodel.h"

MappingFilterProxy::MappingFilterProxy(QObject *parent)
    : ColumnFilterProxyModel(parent)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void MappingFilterProxy::setSearchText(const QString &text)
{
    m_searchText = text.trimmed().toLower();
    invalidateFilter();
}

void MappingFilterProxy::setTypeFilter(int pointType)
{
    m_pointType = pointType;
    invalidateFilter();
}

bool MappingFilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    auto *model = sourceModel();
    if (!model)
        return true;

    // 类型筛选：RCD 类型优先，异常数据依次回退到 SCD、主站类型。
    if (m_pointType != PointType::Unknown) {
        int type = model->data(
            model->index(sourceRow, MappingModel::ColMasterName, sourceParent), Qt::UserRole).toInt();
        if (type == 0)
            type = model->data(
                model->index(sourceRow, MappingModel::ColMasterName, sourceParent),
                Qt::UserRole + 1).toInt();
        if (type == 0)
            type = model->data(
                model->index(sourceRow, MappingModel::ColMasterName, sourceParent),
                Qt::UserRole + 2).toInt();
        if (type != m_pointType)
            return false;
    }

    // 文本搜索：主站名称/点号、RCD名称/点号、SCD引用、IED、备注
    if (!m_searchText.isEmpty()) {
        static const int searchCols[] = {
            MappingModel::ColMasterName,
            MappingModel::ColMasterNo,
            MappingModel::ColRcdName,
            MappingModel::ColRcdNo,
            MappingModel::ColScdRef,
            MappingModel::ColIed,
            MappingModel::ColNotes
        };
        bool matched = false;
        for (int col : searchCols) {
            const QString val = model->data(
                model->index(sourceRow, col, sourceParent), Qt::DisplayRole)
                .toString().toLower();
            if (val.contains(m_searchText)) {
                matched = true;
                break;
            }
        }
        if (!matched)
            return false;
    }

    // 叠加基类逐列过滤条件（表头过滤框），与业务规则为"与"关系
    return ColumnFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
}
