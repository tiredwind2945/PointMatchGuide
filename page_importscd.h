#pragma once

#include <QDialog>
#include <QList>

class QCheckBox;
class QListWidget;
class QListWidgetItem;
class QStandardItem;

class Page_ImportSCD : public QDialog
{
    Q_OBJECT
public:
    explicit Page_ImportSCD(const QList<QStandardItem*> &iedItems,
                            QWidget *parent = nullptr);

    QList<QStandardItem*> selectedItems() const;

private slots:
    void onSelectAllStateChanged(int state);
    void onItemChanged(QListWidgetItem *item);

private:
    void updateSelectAllState();

private:
    QCheckBox      *m_checkAll = nullptr;
    QListWidget    *m_listWidget = nullptr;
    QList<QStandardItem*> m_items;
};

