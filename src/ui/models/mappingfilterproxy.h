#pragma once

#include "projectdata/pointtypes.h"
#include "columnfilterproxymodel.h"

/// 点映射表格筛选代理模型
/// 支持文本搜索（多列匹配）+ 类型筛选（遥信/遥测）+ 逐列过滤（基类），
/// 参照 Simu104FilterProxy
class MappingFilterProxy : public ColumnFilterProxyModel
{
    Q_OBJECT
public:
    explicit MappingFilterProxy(QObject *parent = nullptr);

    void setSearchText(const QString &text);
    void setTypeFilter(int pointType);   // 0=全部 1=遥信 2=遥测

    /// 强制刷新过滤/排序映射，触发视图重绘
    void refresh() { invalidateFilter(); }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QString m_searchText;
    int m_pointType = 0;   // PointType::Unknown=全部
};
