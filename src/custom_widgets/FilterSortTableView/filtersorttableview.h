#pragma once

#include <QHeaderView>
#include <QMap>
#include <QPointer>
#include <QSortFilterProxyModel>
#include <QTableView>

class QLineEdit;

// 多列过滤代理模型：每一列都可以设置一个“包含”过滤条件。
class ColumnFilterProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit ColumnFilterProxyModel(QObject *parent = nullptr);

    void setColumnFilter(int column, const QString &text);
    void clearAllFilters();
    QString columnFilter(int column) const;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QMap<int, QString> m_filters;
};

// 带第二行过滤框、右键菜单的横向表头。
class FilterHeaderView : public QHeaderView
{
    Q_OBJECT
public:
    explicit FilterHeaderView(Qt::Orientation orientation, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    void clearFilters();
    QString filterText(int logicalIndex) const;

    void setFilterRowVisible(bool visible);
    bool isFilterRowVisible() const;

signals:
    void filterTextChanged(int logicalIndex, const QString &text);

protected:
    void paintSection(QPainter *painter, const QRect &rect, int logicalIndex) const override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private slots:
    void rebuildEditors();
    void updateEditorGeometries();

private:
    void ensureEditorCount();
    QLineEdit *editorForSection(int logicalIndex) const;
    int visibleSectionCount() const;

private:
    int m_filterRowHeight = 24;
    int m_topRowHeight = 26;
    bool m_filterRowVisible = true;
    QMap<int, QPointer<QLineEdit>> m_editors;
};

// 可直接替代普通 QTableView 使用。
// 调用 setModel(sourceModel) 后，内部会自动套一层 ColumnFilterProxyModel。
class FilterSortTableView : public QTableView
{
    Q_OBJECT
public:
    explicit FilterSortTableView(QWidget *parent = nullptr);

    void setModel(QAbstractItemModel *model) override;

    QAbstractItemModel *sourceModel() const;
    ColumnFilterProxyModel *proxyModel() const;
    FilterHeaderView *filterHeader() const;

public slots:
    void clearAllFilters();

private:
    ColumnFilterProxyModel *m_proxy = nullptr;
    FilterHeaderView *m_header = nullptr;
    QPointer<QAbstractItemModel> m_sourceModel;
};
