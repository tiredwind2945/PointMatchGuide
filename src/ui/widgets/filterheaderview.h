#pragma once

#include <QHeaderView>
#include <QEvent>
#include <QMap>
#include <QPoint>
#include <QPointer>
#include <QSet>

class QLineEdit;

/// 带第二行过滤输入框的横向表头。
/// 每列下方嵌入一个 QLineEdit，输入变化通过 filterTextChanged 信号抛出，
/// 由使用方连接到代理模型的逐列过滤接口（如 ColumnFilterProxyModel::setColumnFilter），
/// 本组件不感知任何模型与业务。右键菜单提供隐藏列 / 显示所有列 /
/// 显隐过滤行 / 复制列名，至少保留一列可见以便恢复。
/// 用法：table->setHorizontalHeader(new FilterHeaderView(Qt::Horizontal, table));
class FilterHeaderView : public QHeaderView
{
    Q_OBJECT
public:
    explicit FilterHeaderView(Qt::Orientation orientation, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    /// 清空所有过滤输入框，并为每列发出空过滤条件。
    void clearFilters();
    QString filterText(int logicalIndex) const;

    void setFilterRowVisible(bool visible);
    bool isFilterRowVisible() const;
    /// 标记业务上必须隐藏的列；“显示所有列”不会恢复这些列。
    void setSectionAlwaysHidden(int logicalIndex, bool hidden);
    void showAllColumns();

signals:
    void filterTextChanged(int logicalIndex, const QString &text);

protected:
    void paintSection(QPainter *painter, const QRect &rect, int logicalIndex) const override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void rebuildEditors();
    void updateEditorGeometries();

private:
    void ensureEditorCount();
    QLineEdit *editorForSection(int logicalIndex) const;
    int visibleSectionCount() const;
    void showColumnMenu(int logicalIndex, const QPoint &globalPos);
    void updateRowHeights();

private:
    int m_filterRowHeight = 28;
    int m_topRowHeight = 26;
    bool m_filterRowVisible = true;
    int m_pressedLogical = -1;   // 按压中的列（用于绘制按下高亮）
    QMap<int, QPointer<QLineEdit>> m_editors;
    QSet<int> m_alwaysHiddenSections;
};
