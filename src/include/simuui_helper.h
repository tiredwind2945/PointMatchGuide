#pragma once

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

// 向事件列表追加一条带时间戳的记录，超出上限自动清理旧记录（104/61850 共用）
inline void appendEventToList(QListWidget *lw, const QString &event)
{
    if (!lw) return;
    const QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss");
    lw->addItem(QString("[%1] %2").arg(timestamp, event));
    // 事件列表上限1000条，自动清理旧记录
    if (lw->count() > 1000) {
        lw->blockSignals(true);
        while (lw->count() > 900)
            delete lw->takeItem(0);
        lw->blockSignals(false);
    }
    lw->scrollToBottom();
}

// 为事件日志列表挂接「复制/清空」右键菜单（104/61850 共用）
inline void setupEventListContextMenu(QListWidget *lw)
{
    lw->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(lw, &QListWidget::customContextMenuRequested, lw, [lw](const QPoint &pos) {
        QMenu menu;
        QAction *actCopy = menu.addAction("复制");
        QAction *actClear = menu.addAction("清空");
        QAction *selected = menu.exec(lw->viewport()->mapToGlobal(pos));
        if (selected == actCopy) {
            QListWidgetItem *item = lw->itemAt(pos);
            if (item)
                QApplication::clipboard()->setText(item->text());
        } else if (selected == actClear) {
            lw->clear();
        }
    });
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

// 列宽自适应：resizeColumnsToContents 后每列再加宽补偿。
// QSS 对单元格有 padding，仅 resizeColumnsToContents 会截断内容（61850 点表实测），
// 因此所有表格统一走此函数，extraPadding 为每列追加的宽度（默认 18）。
inline void resizeTableColumnsToContents(QTableView *table, int extraPadding = 18)
{
    if (!table || !table->horizontalHeader())
        return;
    table->resizeColumnsToContents();
    for (int c = 0; c < table->horizontalHeader()->count(); ++c)
        table->setColumnWidth(c, table->columnWidth(c) + extraPadding);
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
