#include "filtersorttableview.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTimer>

// ========================= ColumnFilterProxyModel =========================

ColumnFilterProxyModel::ColumnFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void ColumnFilterProxyModel::setColumnFilter(int column, const QString &text)
{
    const QString normalized = text.trimmed();

    if (normalized.isEmpty())
        m_filters.remove(column);
    else
        m_filters[column] = normalized;

    invalidateFilter();
}

void ColumnFilterProxyModel::clearAllFilters()
{
    if (m_filters.isEmpty())
        return;

    m_filters.clear();
    invalidateFilter();
}

QString ColumnFilterProxyModel::columnFilter(int column) const
{
    return m_filters.value(column);
}

bool ColumnFilterProxyModel::filterAcceptsRow(int sourceRow,
                                              const QModelIndex &sourceParent) const
{
    if (!sourceModel())
        return true;

    for (auto it = m_filters.cbegin(); it != m_filters.cend(); ++it) {
        const int column = it.key();
        const QString &filter = it.value();

        if (column < 0 || column >= sourceModel()->columnCount(sourceParent))
            continue;

        const QModelIndex index = sourceModel()->index(sourceRow, column, sourceParent);
        const QString value = sourceModel()->data(index, Qt::DisplayRole).toString();

        if (!value.contains(filter, Qt::CaseInsensitive))
            return false;
    }

    return true;
}

// ============================= FilterHeaderView =============================

FilterHeaderView::FilterHeaderView(Qt::Orientation orientation, QWidget *parent)
    : QHeaderView(orientation, parent)
{
    Q_ASSERT(orientation == Qt::Horizontal);

    setSectionsClickable(true);
    setSortIndicatorShown(true);
    setContextMenuPolicy(Qt::DefaultContextMenu);

    connect(this, &QHeaderView::sectionResized,
            this, &FilterHeaderView::updateEditorGeometries);
    connect(this, &QHeaderView::sectionMoved,
            this, &FilterHeaderView::updateEditorGeometries);
    connect(this, &QHeaderView::geometriesChanged,
            this, &FilterHeaderView::updateEditorGeometries);
    connect(this, &QHeaderView::sectionCountChanged,
            this, &FilterHeaderView::rebuildEditors);
}

QSize FilterHeaderView::sizeHint() const
{
    QSize size = QHeaderView::sizeHint();
    size.setHeight(m_topRowHeight + (m_filterRowVisible ? m_filterRowHeight : 0) + 2);
    return size;
}

void FilterHeaderView::clearFilters()
{
    for (auto it = m_editors.begin(); it != m_editors.end(); ++it) {
        if (it.value())
            it.value()->clear();
    }
}

QString FilterHeaderView::filterText(int logicalIndex) const
{
    QLineEdit *editor = editorForSection(logicalIndex);
    return editor ? editor->text() : QString();
}

void FilterHeaderView::setFilterRowVisible(bool visible)
{
    if (m_filterRowVisible == visible)
        return;

    m_filterRowVisible = visible;

    // 表头高度发生变化，通知布局系统重新计算�?    updateGeometry();
    updateEditorGeometries();
    viewport()->update();
}

bool FilterHeaderView::isFilterRowVisible() const
{
    return m_filterRowVisible;
}

void FilterHeaderView::paintSection(QPainter *painter,
                                    const QRect &rect,
                                    int logicalIndex) const
{
    if (!painter || !rect.isValid())
        return;

    // 隐藏过滤行时，整个区域都按普通表头绘制�?    if (!m_filterRowVisible) {
        QHeaderView::paintSection(painter, rect, logicalIndex);
        return;
    }

    // 上半部分交给 QHeaderView 自己画，这样排序箭头、hover、pressed 状态都保留�?    QRect topRect = rect;
    topRect.setHeight(qMax(1, rect.height() - m_filterRowHeight));
    QHeaderView::paintSection(painter, topRect, logicalIndex);

    // 下半部分作为过滤框背景�?    QRect bottomRect = rect;
    bottomRect.setTop(topRect.bottom() + 1);
    painter->save();
    painter->fillRect(bottomRect, palette().window());
    painter->setPen(palette().mid().color());
    painter->drawLine(bottomRect.topLeft(), bottomRect.topRight());
    painter->restore();
}

void FilterHeaderView::resizeEvent(QResizeEvent *event)
{
    QHeaderView::resizeEvent(event);
    updateEditorGeometries();
}

void FilterHeaderView::showEvent(QShowEvent *event)
{
    QHeaderView::showEvent(event);
    ensureEditorCount();
    QTimer::singleShot(0, this, &FilterHeaderView::updateEditorGeometries);
}

void FilterHeaderView::contextMenuEvent(QContextMenuEvent *event)
{
    const int logicalIndex = logicalIndexAt(event->pos());
    if (logicalIndex < 0) {
        QHeaderView::contextMenuEvent(event);
        return;
    }

    QMenu menu(this);
    QAction *hideAction = menu.addAction(tr("隐藏�?));
    QAction *showAllAction = menu.addAction(tr("显示所有列"));
    menu.addSeparator();
    QAction *filterRowAction = menu.addAction(
        m_filterRowVisible ? tr("隐藏过滤�?) : tr("显示过滤�?));
    menu.addSeparator();
    QAction *copyNameAction = menu.addAction(tr("复制列名"));

    // 至少保留一列，避免所有列都隐藏后无处右键恢复�?    hideAction->setEnabled(visibleSectionCount() > 1 && !isSectionHidden(logicalIndex));

    QAction *chosen = menu.exec(event->globalPos());
    if (!chosen)
        return;

    if (chosen == hideAction) {
        hideSection(logicalIndex);
        updateEditorGeometries();
    } else if (chosen == showAllAction) {
        for (int i = 0; i < count(); ++i)
            showSection(i);
        updateEditorGeometries();
    } else if (chosen == filterRowAction) {
        setFilterRowVisible(!m_filterRowVisible);
    } else if (chosen == copyNameAction) {
        QString title;
        if (model())
            title = model()->headerData(logicalIndex, Qt::Horizontal, Qt::DisplayRole).toString();
        QApplication::clipboard()->setText(title);
    }
}

void FilterHeaderView::rebuildEditors()
{
    // 删除已经超出当前列数的编辑器�?    for (auto it = m_editors.begin(); it != m_editors.end();) {
        if (it.key() >= count()) {
            if (it.value())
                it.value()->deleteLater();
            it = m_editors.erase(it);
        } else {
            ++it;
        }
    }

    ensureEditorCount();
    updateEditorGeometries();
}

void FilterHeaderView::ensureEditorCount()
{
    for (int logicalIndex = 0; logicalIndex < count(); ++logicalIndex) {
        if (m_editors.contains(logicalIndex) && m_editors.value(logicalIndex))
            continue;

        QLineEdit *edit = new QLineEdit(viewport());
        edit->setPlaceholderText(tr("过滤"));
        edit->setClearButtonEnabled(true);
        edit->setFrame(true);

        connect(edit, &QLineEdit::textChanged, this,
                [this, logicalIndex](const QString &text) {
                    emit filterTextChanged(logicalIndex, text);
                });

        m_editors[logicalIndex] = edit;
    }
}

void FilterHeaderView::updateEditorGeometries()
{
    ensureEditorCount();

    if (!m_filterRowVisible) {
        for (auto it = m_editors.begin(); it != m_editors.end(); ++it) {
            if (it.value())
                it.value()->hide();
        }
        return;
    }

    const int margin = 2;
    const int editorHeight = qMax(18, m_filterRowHeight - margin * 2);
    const int y = height() - m_filterRowHeight + margin;

    for (int logicalIndex = 0; logicalIndex < count(); ++logicalIndex) {
        QLineEdit *edit = editorForSection(logicalIndex);
        if (!edit)
            continue;

        if (isSectionHidden(logicalIndex)) {
            edit->hide();
            continue;
        }

        const int x = sectionViewportPosition(logicalIndex) + margin;
        const int width = qMax(0, sectionSize(logicalIndex) - margin * 2);

        edit->setGeometry(x, y, width, editorHeight);
        edit->setVisible(width > 0);
        edit->raise();
    }
}

QLineEdit *FilterHeaderView::editorForSection(int logicalIndex) const
{
    return m_editors.value(logicalIndex, nullptr);
}

int FilterHeaderView::visibleSectionCount() const
{
    int visible = 0;
    for (int i = 0; i < count(); ++i) {
        if (!isSectionHidden(i))
            ++visible;
    }
    return visible;
}

// ============================= FilterSortTableView =============================

FilterSortTableView::FilterSortTableView(QWidget *parent)
    : QTableView(parent)
    , m_proxy(new ColumnFilterProxyModel(this))
    , m_header(new FilterHeaderView(Qt::Horizontal, this))
{
    setHorizontalHeader(m_header);

    // 点击表头即可升序/降序切换�?    setSortingEnabled(true);

    // 常用体验设置，可按项目需要删除�?    setAlternatingRowColors(true);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);

    connect(m_header, &FilterHeaderView::filterTextChanged,
            m_proxy, &ColumnFilterProxyModel::setColumnFilter);
}

void FilterSortTableView::setModel(QAbstractItemModel *model)
{
    // 防止内部设置代理模型时再次被包装�?    if (model == m_proxy) {
        QTableView::setModel(model);
        return;
    }

    m_sourceModel = model;
    m_proxy->setSourceModel(model);
    QTableView::setModel(m_proxy);

    // 如果切换数据模型，清除旧过滤条件更符合直觉�?    clearAllFilters();

    QTimer::singleShot(0, m_header, &FilterHeaderView::updateEditorGeometries);
}

QAbstractItemModel *FilterSortTableView::sourceModel() const
{
    return m_sourceModel.data();
}

ColumnFilterProxyModel *FilterSortTableView::proxyModel() const
{
    return m_proxy;
}

FilterHeaderView *FilterSortTableView::filterHeader() const
{
    return m_header;
}

void FilterSortTableView::clearAllFilters()
{
    m_proxy->clearAllFilters();
    m_header->clearFilters();
}
