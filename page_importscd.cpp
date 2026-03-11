#include "page_importscd.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QStandardItem>
#include <QVBoxLayout>

Page_ImportSCD::Page_ImportSCD(const QList<QStandardItem*> &iedItems,
                               QWidget *parent)
    : QDialog(parent)
    , m_items(iedItems)
{
    this->setWindowTitle(tr("选择要导入的IED"));
    this->setModal(true);
    this->resize(400, 500);

    auto *mainLayout = new QVBoxLayout(this);

    auto *topLayout = new QHBoxLayout();
    auto *label = new QLabel(tr("导入的IED列表："), this);
    m_checkAll = new QCheckBox(tr("全选 / 全不选"), this);
    m_checkAll->setTristate(false);
    topLayout->addWidget(label);
    topLayout->addStretch();
    topLayout->addWidget(m_checkAll);

    m_listWidget = new QListWidget(this);
    m_listWidget->setSelectionMode(QAbstractItemView::NoSelection);

    // 填充IED列表
    for (int i = 0; i < m_items.size(); ++i) {
        QStandardItem *stdItem = m_items.at(i);
        if (!stdItem) continue;

        auto *item = new QListWidgetItem(stdItem->text(), m_listWidget);
        item->setToolTip(stdItem->toolTip());
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        item->setData(Qt::UserRole, i);
    }

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);

    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(m_listWidget);
    mainLayout->addWidget(buttonBox);

    connect(m_checkAll, &QCheckBox::stateChanged,
            this, &Page_ImportSCD::onSelectAllStateChanged);
    connect(m_listWidget, &QListWidget::itemChanged,
            this, &Page_ImportSCD::onItemChanged);
    connect(buttonBox, &QDialogButtonBox::accepted,
            this, &Page_ImportSCD::accept);
    connect(buttonBox, &QDialogButtonBox::rejected,
            this, &Page_ImportSCD::reject);

    updateSelectAllState();
}

QList<QStandardItem*> Page_ImportSCD::selectedItems() const
{
    QList<QStandardItem*> result;

    for (int row = 0; row < m_listWidget->count(); ++row) {
        QListWidgetItem *item = m_listWidget->item(row);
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

void Page_ImportSCD::onSelectAllStateChanged(int state)
{
    Qt::CheckState targetState = (state == Qt::Checked) ? Qt::Checked : Qt::Unchecked;

    // 批量更新时临时断开 itemChanged 信号，避免重复计算
    QObject::disconnect(m_listWidget, &QListWidget::itemChanged,
                        this, &Page_ImportSCD::onItemChanged);

    for (int row = 0; row < m_listWidget->count(); ++row) {
        QListWidgetItem *item = m_listWidget->item(row);
        if (!item) continue;
        item->setCheckState(targetState);
    }

    QObject::connect(m_listWidget, &QListWidget::itemChanged,
                     this, &Page_ImportSCD::onItemChanged);
}

void Page_ImportSCD::onItemChanged(QListWidgetItem *)
{
    updateSelectAllState();
}

void Page_ImportSCD::updateSelectAllState()
{
    if (m_listWidget->count() == 0) {
        m_checkAll->setCheckState(Qt::Unchecked);
        return;
    }

    bool allChecked = true;
    bool anyChecked = false;

    for (int row = 0; row < m_listWidget->count(); ++row) {
        QListWidgetItem *item = m_listWidget->item(row);
        if (!item) continue;

        if (item->checkState() == Qt::Checked) {
            anyChecked = true;
        } else {
            allChecked = false;
        }
    }

    if (allChecked) {
        m_checkAll->setCheckState(Qt::Checked);
    } else if (!anyChecked) {
        m_checkAll->setCheckState(Qt::Unchecked);
    } else {
        m_checkAll->setCheckState(Qt::PartiallyChecked);
    }
}

