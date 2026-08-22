#include "projectmodedialog.h"
#include "ui_projectmodedialog.h"
#include "projectmode.h"

#include <QComboBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTimer>
#include <QDebug>

ProjectModeDialog::ProjectModeDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::ProjectModeDialog>())
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    // 三种模式的架构图（与 PDF《主厂站自动化信息智能对点解决方案》图5/6/7一致）
    m_archPixmaps = {
        QPixmap(QStringLiteral(":/resources/mode/stationremotecheck.png")),
        QPixmap(QStringLiteral(":/resources/mode/masterstationsimulation.png")),
        QPixmap(QStringLiteral(":/resources/mode/masterstationpointmatch.png")),
    };

    // 下拉项绑定模式标识（userData），显示名与 projectmode.h 保持一致
    const QStringList keys = {
        QString::fromLatin1(ProjectMode::kStationRemoteCheck),
        QString::fromLatin1(ProjectMode::kMasterStationSimulation),
        QString::fromLatin1(ProjectMode::kMasterStationPointMatch),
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
    updateArchImage();
}

void ProjectModeDialog::updateArchImage()
{
    const int index = ui->cmb_mode->currentIndex();
    if (index < 0 || index >= m_archPixmaps.size())
        return;
    const QPixmap &pixmap = m_archPixmaps.at(index);
    if (pixmap.isNull()) {
        qWarning("架构图资源加载失败，请确认 resources/mode/*.png 已打入资源");
        return;
    }
    // 布局尚未就绪时使用默认展示区大小，避免缩放为空图
    QSize area = ui->lbl_arch->size();
    if (area.width() <= 1 || area.height() <= 1)
        area = QSize(640, 440);
    // 按比例缩放到图片展示区，防止图像变形
    ui->lbl_arch->setPixmap(pixmap.scaled(area, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void ProjectModeDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    updateArchImage();
}

void ProjectModeDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // 延后到布局完成后渲染，确保 lbl_arch 已有实际尺寸
    QTimer::singleShot(0, this, &ProjectModeDialog::updateArchImage);
}
