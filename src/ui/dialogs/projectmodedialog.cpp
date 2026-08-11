#include "projectmodedialog.h"
#include "ui_projectmodedialog.h"
#include "projectmode.h"

#include <QComboBox>
#include <QPushButton>

ProjectModeDialog::ProjectModeDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::ProjectModeDialog>())
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    // 下拉项绑定模式标识（userData），显示名与 projectmode.h 保持一致
    const QStringList keys = {
        QString::fromLatin1(ProjectMode::kStation),
        QString::fromLatin1(ProjectMode::kMasterSim),
        QString::fromLatin1(ProjectMode::kFormal),
    };
    for (const QString &key : keys)
        ui->cmb_mode->addItem(ProjectMode::displayName(key), key);
    ui->cmb_mode->setCurrentIndex(0);

    connect(ui->cmb_mode, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ProjectModeDialog::updateDescription);
    connect(ui->btn_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->btn_cancel, &QPushButton::clicked, this, &QDialog::reject);

    updateDescription(0);
}

ProjectModeDialog::~ProjectModeDialog() = default;

QString ProjectModeDialog::mode() const
{
    return ui->cmb_mode->currentData().toString();
}

void ProjectModeDialog::updateDescription(int index)
{
    const QString key = ui->cmb_mode->itemData(index).toString();
    ui->lbl_desc->setText(ProjectMode::description(key));
}
