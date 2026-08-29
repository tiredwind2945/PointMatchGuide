#pragma once

#include "core/simucommunicationeventpolicy.h"

#include <QListWidget>
#include <QDateTime>
#include <QMenu>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QTableView>
#include <QHeaderView>
#include <QAbstractItemModel>
#include <QColor>
#include <memory>

// 向事件列表追加一条带时间戳的记录，超出上限自动清理旧记录（104/61850 共用）
inline void appendEventToList(QListWidget *lw, const QString &event)
{
    if (!lw) return;
    const QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss");
    lw->addItem(QString("[%1] %2").arg(timestamp, event));
    // 事件列表上限1000条，自动清理旧记录
    if (lw->count() > 1000) {
        lw->blockSignals(true);
        while (lw->count() > 900) {
            std::unique_ptr<QListWidgetItem> removed(lw->takeItem(0));
        }
        lw->blockSignals(false);
    }
    lw->scrollToBottom();
}

// 为事件日志列表挂接「复制/清空」右键菜单（104/61850 共用）
inline void setupEventListContextMenu(QListWidget *lw)
{
    if (!lw) return;
    lw->setSelectionMode(QAbstractItemView::ExtendedSelection);
    lw->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(lw, &QListWidget::customContextMenuRequested, lw, [lw](const QPoint &pos) {
        if (QListWidgetItem *clicked = lw->itemAt(pos); clicked && !clicked->isSelected()) {
            lw->clearSelection();
            clicked->setSelected(true);
        }
        QMenu menu(lw);
        QAction *actCopy = menu.addAction("复制");
        QAction *actClear = menu.addAction("清空");
        actCopy->setEnabled(!lw->selectedItems().isEmpty());
        QAction *selected = menu.exec(lw->viewport()->mapToGlobal(pos));
        if (selected == actCopy) {
            QStringList lines;
            for (const QListWidgetItem *item : lw->selectedItems())
                lines.append(item->text());
            QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
        } else if (selected == actClear) {
            lw->clear();
        }
    });
}

// 追加原始协议帧，统一展示方向、毫秒时间戳和十六进制内容。
inline void appendFrameToList(QListWidget *lw, const QByteArray &raw, bool sent)
{
    if (!lw || raw.isEmpty()) return;
    const QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss.zzz");
    auto item = std::make_unique<QListWidgetItem>(
        QString("[%1] %2  %3").arg(timestamp, sent ? "TX" : "RX",
            QString::fromLatin1(raw.toHex(' ').toUpper())));
    item->setForeground(sent ? QColor(0, 90, 180) : QColor(0, 130, 70));
    lw->addItem(item.release());
    // 原始帧转为十六进制后体积较大，最多保留最近固定条数，避免报告突发拖慢主界面。
    while (SimuCommunicationEventPolicy::rawFrameRowsToDiscard(lw->count()) > 0) {
        std::unique_ptr<QListWidgetItem> removed(lw->takeItem(0));
    }
    lw->scrollToBottom();
}

// 重建下拉项（首项"全部" + items），并尽量恢复原选中项
inline void reloadComboItems(QComboBox *cmb, const QStringList &items)
{
    if (!cmb) return;
    cmb->blockSignals(true);
    const QString prev = cmb->currentText();
    cmb->clear();
    cmb->addItem("全部");
    for (const auto &item : items)
        cmb->addItem(item);
    const int idx = cmb->findText(prev);
    cmb->setCurrentIndex(idx >= 0 ? idx : 0);
    cmb->blockSignals(false);
}

// 列宽自适应：同时按单元格和表头文本取最大宽度，再追加 QSS padding 补偿。
// 仅 resizeColumnsToContents 不会以表头为基准；FilterHeaderView 会省略放不下的
// 表头文字，导致内容为空的列显示“...”。
inline void resizeTableColumnsToContents(QTableView *table, int extraPadding = 24)
{
    if (!table || !table->horizontalHeader())
        return;
    table->resizeColumnsToContents();
    QHeaderView *header = table->horizontalHeader();
    const QAbstractItemModel *model = table->model();
    for (int c = 0; c < header->count(); ++c) {
        const QString title = model
            ? model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString() : QString();
        const int titleWidth = header->fontMetrics().horizontalAdvance(title);
        table->setColumnWidth(c, qMax(table->columnWidth(c), titleWidth) + extraPadding);
    }
}

// 表头右键菜单：勾选显示/隐藏表格列（61850/104 点表共用），
// 含"全部显示"入口；隐藏状态为视图级，模型 reset 后保留
inline void setupTableHeaderContextMenu(QTableView *table)
{
    if (!table || !table->horizontalHeader())
        return;
    QHeaderView *header = table->horizontalHeader();
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(header, &QWidget::customContextMenuRequested, table,
                     [table, header](const QPoint &pos) {
        QMenu menu(table);
        QAbstractItemModel *model = table->model();
        if (!model)
            return;
        for (int c = 0; c < model->columnCount(); ++c) {
            QAction *act = menu.addAction(
                model->headerData(c, Qt::Horizontal).toString());
            act->setCheckable(true);
            act->setChecked(!table->isColumnHidden(c));
            act->setData(c);
        }
        menu.addSeparator();
        QAction *actAll = menu.addAction("全部显示");

        QAction *sel = menu.exec(header->viewport()->mapToGlobal(pos));
        if (!sel)
            return;
        if (sel == actAll) {
            for (int c = 0; c < model->columnCount(); ++c)
                table->setColumnHidden(c, false);
            return;
        }
        const int col = sel->data().toInt();
        if (col >= 0)
            table->setColumnHidden(col, !sel->isChecked());
    });
}
