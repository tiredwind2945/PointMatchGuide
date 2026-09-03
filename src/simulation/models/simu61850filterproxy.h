#pragma once

#include "projectdata/pointtypes.h"
#include "ui/models/columnfilterproxymodel.h"

/// 61850 模拟点表筛选代理模型
/// 支持文本搜索 + 类型筛选 + IED筛选 + FC筛选 + 逐列过滤（基类）
class Simu61850FilterProxy : public ColumnFilterProxyModel
{
    Q_OBJECT
public:
    explicit Simu61850FilterProxy(QObject *parent = nullptr);

    void setSearchText(const QString &text);
    void setTypeFilter(int pointType);   // 0=全部 1=遥信 2=遥测 3=遥控 4=遥调
    void setIEDFilter(const QString &ied);
    void setFCFilter(const QString &fc);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QString m_searchText;
    int m_pointType = 0;       // PointType::Unknown=全部
    QString m_iedFilter;
    QString m_fcFilter;
};
