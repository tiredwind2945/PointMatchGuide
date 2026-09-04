#include "ui/widgets/filterheaderview.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QCursor>
#include <QPainter>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QStyle>
#include <QStyleOptionHeader>
#include <QTimer>

#include <functional>
#include <memory>
#include <utility>

namespace {

/// 在保留输入框原生复制/粘贴菜单的同时，提供表头列管理入口。
class FilterLineEdit final : public QLineEdit
{
public:
    explicit FilterLineEdit(std::function<void(const QPoint &)> showColumnMenu,
                            QWidget *parent = nullptr)
        : QLineEdit(parent)
        , m_showColumnMenu(std::move(showColumnMenu))
    {
    }

protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        std::unique_ptr<QMenu> menu(createStandardContextMenu());
        menu->addSeparator();
        QAction *columnMenuAction = menu->addAction(tr("列管理"));
        if (menu->exec(event->globalPos()) == columnMenuAction && m_showColumnMenu)
            m_showColumnMenu(event->globalPos());
    }

private:
    std::function<void(const QPoint &)> m_showColumnMenu;
};

} // namespace

FilterHeaderView::FilterHeaderView(Qt::Orientation orientation, QWidget *parent)
    : QHeaderView(orientation, parent)
{
    Q_ASSERT(orientation == Qt::Horizontal);

    setSectionsClickable(true);
    setSortIndicatorShown(true);
    updateRowHeights();
    // 使用默认上下文菜单事件，便于在 contextMenuEvent 中提供列管理菜单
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
        if (it.value()) {
            // 即使输入框本身已经为空，也显式通知使用方清除对应列条件，
            // 防止代理模型状态与视图文字在外部更新后出现残留。
            const QSignalBlocker blocker(it.value());
            it.value()->clear();
            emit filterTextChanged(it.key(), QString());
        }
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

    // 表头高度发生变化，通知布局系统重新计算
    updateGeometry();
    updateEditorGeometries();
    viewport()->update();
}

bool FilterHeaderView::isFilterRowVisible() const
{
    return m_filterRowVisible;
}

void FilterHeaderView::setSectionAlwaysHidden(int logicalIndex, bool hidden)
{
    if (logicalIndex < 0 || logicalIndex >= count())
        return;
    if (hidden) {
        m_alwaysHiddenSections.insert(logicalIndex);
        hideSection(logicalIndex);
    } else {
        m_alwaysHiddenSections.remove(logicalIndex);
        showSection(logicalIndex);
    }
    updateEditorGeometries();
}

void FilterHeaderView::showAllColumns()
{
    for (int i = 0; i < count(); ++i) {
        if (!m_alwaysHiddenSections.contains(i))
            showSection(i);
    }
    updateEditorGeometries();
}

void FilterHeaderView::paintSection(QPainter *painter,
                                    const QRect &rect,
                                    int logicalIndex) const
{
    if (!painter || !rect.isValid())
        return;

    // 隐藏过滤行时，整个区域都按普通表头绘制
    if (!m_filterRowVisible) {
        QHeaderView::paintSection(painter, rect, logicalIndex);
        return;
    }

    // 上半部分（标题行）：自行绘制背景与文字，排序箭头改画到右下角，
    // 避免默认样式把箭头挤在标题文字旁导致标题被压缩
    QRect topRect = rect;
    topRect.setHeight(qMax(1, rect.height() - m_filterRowHeight));

    const bool sorted = isSortIndicatorShown()
                        && logicalIndex == sortIndicatorSection();

    QStyleOptionHeader opt;
    initStyleOption(&opt);
    opt.rect = topRect;
    opt.section = logicalIndex;

    // initStyleOption 不含逐列数据：标题、省略与对齐必须在此填充，
    // 否则 opt.text 为空导致标题不显示；悬停/按压状态同样需自行补齐
    if (model()) {
        const QVariant textVar = model()->headerData(
            logicalIndex, Qt::Horizontal, Qt::DisplayRole);
        int availWidth = topRect.width() - 8;
        if (sorted)
            availWidth -= 18;   // 排序列右侧为箭头预留空间
        opt.text = fontMetrics().elidedText(
            textVar.toString(), textElideMode(), qMax(0, availWidth));

        const QVariant alignVar = model()->headerData(
            logicalIndex, Qt::Horizontal, Qt::TextAlignmentRole);
        opt.textAlignment = alignVar.isValid()
                                ? Qt::Alignment(alignVar.toInt())
                                : defaultAlignment();
    }
    if (underMouse() && logicalIndex == logicalIndexAt(mapFromGlobal(QCursor::pos())))
        opt.state |= QStyle::State_MouseOver;
    if (logicalIndex == m_pressedLogical)
        opt.state |= QStyle::State_Sunken;

    opt.sortIndicator = QStyleOptionHeader::None;   // 箭头由下方手绘，不交给样式
    style()->drawControl(QStyle::CE_HeaderSection, &opt, painter, this);
    style()->drawControl(QStyle::CE_HeaderLabel, &opt, painter, this);

    if (sorted) {
        QStyleOption arrowOpt;
        arrowOpt.initFrom(this);
        arrowOpt.rect = QRect(topRect.right() - 16,
                              topRect.bottom() - 13,
                              12, 12);
        arrowOpt.state |= QStyle::State_Enabled | QStyle::State_Active;
        const QStyle::PrimitiveElement pe = sortIndicatorOrder() == Qt::AscendingOrder
                                                ? QStyle::PE_IndicatorArrowUp
                                                : QStyle::PE_IndicatorArrowDown;
        style()->drawPrimitive(pe, &arrowOpt, painter, this);
    }

    // 下半部分作为过滤框背景
    QRect bottomRect = rect;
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

void FilterHeaderView::changeEvent(QEvent *event)
{
    QHeaderView::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        updateRowHeights();
        updateEditorGeometries();
    }
}

void FilterHeaderView::mousePressEvent(QMouseEvent *event)
{
    // 记录按压列供 paintSection 绘制按下高亮
    m_pressedLogical = logicalIndexAt(event->pos());
    QHeaderView::mousePressEvent(event);
}

void FilterHeaderView::mouseReleaseEvent(QMouseEvent *event)
{
    m_pressedLogical = -1;
    viewport()->update();
    QHeaderView::mouseReleaseEvent(event);
}

void FilterHeaderView::contextMenuEvent(QContextMenuEvent *event)
{
    const int logicalIndex = logicalIndexAt(event->pos());
    if (logicalIndex < 0) {
        QHeaderView::contextMenuEvent(event);
        return;
    }

    showColumnMenu(logicalIndex, event->globalPos());
}

void FilterHeaderView::showColumnMenu(int logicalIndex, const QPoint &globalPos)
{
    if (logicalIndex < 0 || logicalIndex >= count())
        return;
    QMenu menu(this);
    QAction *hideAction = menu.addAction(tr("隐藏列"));
    QAction *showAllAction = menu.addAction(tr("显示所有列"));
    menu.addSeparator();
    QAction *filterRowAction = menu.addAction(
        m_filterRowVisible ? tr("隐藏过滤行") : tr("显示过滤行"));
    menu.addSeparator();
    QAction *copyNameAction = menu.addAction(tr("复制列名"));

    // 至少保留一列，避免所有列都隐藏后无处右键恢复
    hideAction->setEnabled(visibleSectionCount() > 1 && !isSectionHidden(logicalIndex));

    QAction *chosen = menu.exec(globalPos);
    if (!chosen)
        return;

    if (chosen == hideAction) {
        hideSection(logicalIndex);
        updateEditorGeometries();
    } else if (chosen == showAllAction) {
        showAllColumns();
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
    // 删除已经超出当前列数的编辑器
    for (auto it = m_editors.begin(); it != m_editors.end();) {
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

        QLineEdit *edit = new FilterLineEdit(
            [this, logicalIndex](const QPoint &globalPos) {
                showColumnMenu(logicalIndex, globalPos);
            }, viewport());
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

void FilterHeaderView::updateRowHeights()
{
    // 高 DPI 或用户放大字体时，固定像素高度会截断表头文字和输入框。
    const int textHeight = fontMetrics().height();
    m_topRowHeight = qMax(26, textHeight + 10);
    m_filterRowHeight = qMax(28, textHeight + 10);
    updateGeometry();
}
