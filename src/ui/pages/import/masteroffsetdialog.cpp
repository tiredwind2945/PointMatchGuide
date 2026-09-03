#include "masteroffsetdialog.h"
#include "ui_masteroffsetdialog.h"

#include <QSignalBlocker>

MasterOffsetDialog::MasterOffsetDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::MasterOffsetDialog>())
{
    ui->setupUi(this);

    connect(ui->spb_all_offset, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &MasterOffsetDialog::onAllOffsetChanged);

    connect(ui->btn_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->btn_cancel, &QPushButton::clicked, this, &QDialog::reject);
}

MasterOffsetDialog::~MasterOffsetDialog() = default;

int MasterOffsetDialog::yxOffset() const
{
    return ui->spb_yx_offset->value();
}

int MasterOffsetDialog::ycOffset() const
{
    return ui->spb_yc_offset->value();
}

int MasterOffsetDialog::ykOffset() const
{
    return ui->spb_yk_offset->value();
}

void MasterOffsetDialog::setOffsets(int yxOffset, int ycOffset, int ykOffset)
{
    const QSignalBlocker allOffsetBlocker(ui->spb_all_offset);
    ui->spb_yx_offset->setValue(yxOffset);
    ui->spb_yc_offset->setValue(ycOffset);
    ui->spb_yk_offset->setValue(ykOffset);
    // 三类值不一致时，统一偏移框只作为下一次批量修改入口。
    ui->spb_all_offset->setValue(yxOffset == ycOffset && ycOffset == ykOffset ? yxOffset : 0);
}

void MasterOffsetDialog::onAllOffsetChanged(int value)
{
    ui->spb_yx_offset->setValue(value);
    ui->spb_yc_offset->setValue(value);
    ui->spb_yk_offset->setValue(value);
}
