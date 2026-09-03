#pragma once

#include <QMap>
#include <QSortFilterProxyModel>
#include <QString>

/// 逐列"包含匹配"过滤代理基类。
/// 每一列可独立设置一个不区分大小写的包含条件，多列条件之间为"与"关系；
/// 业务代理（Simu104FilterProxy 等）继承本类，在自身 filterAcceptsRow
/// 规则末尾调用基类实现即可叠加逐列过滤能力，避免模型被二次包裹。
class ColumnFilterProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit ColumnFilterProxyModel(QObject *parent = nullptr);

    /// 设置某一列的过滤文本；空串（自动去除首尾空白）表示取消该列过滤
    void setColumnFilter(int column, const QString &text);
    /// 清除全部列过滤条件
    void clearAllFilters();
    /// 读取某一列当前生效的过滤文本（未设置返回空串）
    QString columnFilter(int column) const;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;
    /// 数值感知排序：两侧均可转数值时按数值比较，否则退化为不区分大小写的字符串比较
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;

private:
    QMap<int, QString> m_filters;
};
