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
    connect(ui->spb_yx_offset, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &MasterOffsetDialog::updatePointPreview);
    connect(ui->spb_yc_offset, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &MasterOffsetDialog::updatePointPreview);
    connect(ui->spb_yk_offset, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &MasterOffsetDialog::updatePointPreview);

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
    updatePointPreview();
}

void MasterOffsetDialog::setPointSummaries(const MasterPointTypeSummary &yx,
                                           const MasterPointTypeSummary &yc,
                                           const MasterPointTypeSummary &yk)
{
    m_yxSummary = yx;
    m_ycSummary = yc;
    m_ykSummary = yk;
    updatePointPreview();
}

void MasterOffsetDialog::onAllOffsetChanged(int value)
{
    ui->spb_yx_offset->setValue(value);
    ui->spb_yc_offset->setValue(value);
    ui->spb_yk_offset->setValue(value);
}

void MasterOffsetDialog::updatePointPreview()
{
    updateTypePreview(m_yxSummary, ui->spb_yx_offset->value(),
                      ui->lbl_yx_original, ui->lbl_yx_adjusted, ui->lbl_yx_count);
    updateTypePreview(m_ycSummary, ui->spb_yc_offset->value(),
                      ui->lbl_yc_original, ui->lbl_yc_adjusted, ui->lbl_yc_count);
    updateTypePreview(m_ykSummary, ui->spb_yk_offset->value(),
                      ui->lbl_yk_original, ui->lbl_yk_adjusted, ui->lbl_yk_count);
}

void MasterOffsetDialog::updateTypePreview(const MasterPointTypeSummary &summary,
                                           int offset, QLabel *originalLabel,
                                           QLabel *adjustedLabel, QLabel *countLabel)
{
    if (!summary.hasPoints) {
        originalLabel->setText(QStringLiteral("无数据"));
        adjustedLabel->setText(QStringLiteral("—"));
        countLabel->setText(QStringLiteral("0"));
        return;
    }

    // 点号可能不连续，因此明确展示文件中的最小点号，不暗示连续范围。
    originalLabel->setText(QString::number(summary.minimumPointNo));
    adjustedLabel->setText(QString::number(
        static_cast<qint64>(summary.minimumPointNo) + offset));
    countLabel->setText(QString::number(summary.pointCount));
}
