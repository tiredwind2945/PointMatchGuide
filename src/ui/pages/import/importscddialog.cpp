#include "importscddialog.h"

#include <QListWidget>
#include <QStandardItem>

ImportScdDialog::ImportScdDialog(const QList<QStandardItem*> &iedItems,
                                 QWidget *parent)
    : QDialog(parent)
    , m_items(iedItems)
    , ui(new Ui::ImportScdDialog)
{
    ui->setupUi(this);

    // 列表项由数据动态构建；禁止整行选中，只允许通过复选框勾选
    ui->listWidget->setSelectionMode(QAbstractItemView::NoSelection);

    // 填充IED列表
    for (int i = 0; i < m_items.size(); ++i) {
        QStandardItem *stdItem = m_items.at(i);
        if (!stdItem) continue;

        auto *item = new QListWidgetItem(stdItem->text(), ui->listWidget);
        item->setToolTip(stdItem->toolTip());
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        item->setData(Qt::UserRole, i);
    }

    connect(ui->checkAll, &QCheckBox::stateChanged,
            this, &ImportScdDialog::onSelectAllStateChanged);
    connect(ui->listWidget, &QListWidget::itemChanged,
            this, &ImportScdDialog::onItemChanged);
    connect(ui->buttonBox, &QDialogButtonBox::accepted,
            this, &ImportScdDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected,
            this, &ImportScdDialog::reject);

    updateSelectAllState();
}

QList<QStandardItem*> ImportScdDialog::selectedItems() const
{
    QList<QStandardItem*> result;

    for (int row = 0; row < ui->listWidget->count(); ++row) {
        QListWidgetItem *item = ui->listWidget->item(row);
        if (!item) continue;

        if (item->checkState() == Qt::Checked) {
            int idx = item->data(Qt::UserRole).toInt();
            if (idx >= 0 && idx < m_items.size()) {
                result.append(m_items.at(idx));
            }
        }
    }

    return result;
}

void ImportScdDialog::onSelectAllStateChanged(int state)
{
    Qt::CheckState targetState = (state == Qt::Checked) ? Qt::Checked : Qt::Unchecked;

    // 批量更新时临时断开 itemChanged 信号，避免重复计算
    QObject::disconnect(ui->listWidget, &QListWidget::itemChanged,
                        this, &ImportScdDialog::onItemChanged);

    for (int row = 0; row < ui->listWidget->count(); ++row) {
        QListWidgetItem *item = ui->listWidget->item(row);
        if (!item) continue;
        item->setCheckState(targetState);
    }

    QObject::connect(ui->listWidget, &QListWidget::itemChanged,
                     this, &ImportScdDialog::onItemChanged);
}

void ImportScdDialog::onItemChanged(QListWidgetItem *)
{
    updateSelectAllState();
}

void ImportScdDialog::updateSelectAllState()
{
    if (ui->listWidget->count() == 0) {
        ui->checkAll->setCheckState(Qt::Unchecked);
        return;
    }

    bool allChecked = true;
    bool anyChecked = false;

    for (int row = 0; row < ui->listWidget->count(); ++row) {
        QListWidgetItem *item = ui->listWidget->item(row);
        if (!item) continue;

        if (item->checkState() == Qt::Checked) {
            anyChecked = true;
        } else {
            allChecked = false;
        }
    }

    if (allChecked) {
        ui->checkAll->setCheckState(Qt::Checked);
    } else if (!anyChecked) {
        ui->checkAll->setCheckState(Qt::Unchecked);
    } else {
        ui->checkAll->setCheckState(Qt::PartiallyChecked);
    }
}
