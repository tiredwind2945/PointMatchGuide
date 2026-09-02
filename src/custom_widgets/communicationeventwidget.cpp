#include "custom_widgets/communicationeventwidget.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QMenu>
#include <QSignalBlocker>
#include <memory>

CommunicationEventWidget::CommunicationEventWidget(QWidget *parent)
    : QListWidget(parent)
{
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QListWidget::customContextMenuRequested,
            this, &CommunicationEventWidget::showContextMenu);
}

void CommunicationEventWidget::appendEvent(const QString &event,
                                            const QDateTime &observedAt)
{
    const QDateTime timestamp = observedAt.isValid()
        ? observedAt : QDateTime::currentDateTime();
    addItem(QStringLiteral("[%1] %2")
                .arg(timestamp.toString(QStringLiteral("HH:mm:ss")), event));
    if (count() > MaxRows) {
        const QSignalBlocker blocker(this);
        while (count() > TrimmedRows)
            std::unique_ptr<QListWidgetItem> removed(takeItem(0));
    }
    // 批量恢复历史事件时调用方可暂时关闭更新，避免每条都触发布局和滚动。
    if (updatesEnabled())
        scrollToBottom();
}

void CommunicationEventWidget::showContextMenu(const QPoint &pos)
{
    if (QListWidgetItem *clicked = itemAt(pos); clicked && !clicked->isSelected()) {
        clearSelection();
        clicked->setSelected(true);
    }
    QMenu menu(this);
    QAction *copy = menu.addAction(QStringLiteral("复制"));
    QAction *clearEvents = menu.addAction(QStringLiteral("清空"));
    copy->setEnabled(!selectedItems().isEmpty());
    QAction *selected = menu.exec(viewport()->mapToGlobal(pos));
    if (selected == copy) {
        QStringList lines;
        for (const QListWidgetItem *item : selectedItems())
            lines.append(item->text());
        QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
    } else if (selected == clearEvents) {
        clear();
    }
}
