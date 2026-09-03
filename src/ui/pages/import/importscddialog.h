#pragma once

#include <QDialog>
#include <QList>
#include <memory>
#include "ui_importscddialog.h"

class QStandardItem;

/// 导入 SCD 时选择要导入的 IED 的对话框
///
/// 展示从 SCD 解析出的 IED 列表，支持全选/全不选与逐项勾选，
/// 确认后返回被勾选的 IED 节点（节点所有权仍归调用方）。
class ImportScdDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ImportScdDialog(const QList<QStandardItem*> &iedItems,
                             QWidget *parent = nullptr);

    QList<QStandardItem*> selectedItems() const;

private slots:
    void onSelectAllStateChanged(int state);
    void onItemChanged(QListWidgetItem *item);

private:
    void updateSelectAllState();

    QList<QStandardItem*> m_items;
    std::unique_ptr<Ui::ImportScdDialog> ui;
};
