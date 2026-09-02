#include "projectmodedialog.h"
#include "ui_projectmodedialog.h"
#include "pointmatch/common/core/projectmode.h"
#include "custom_widgets/modeslideshow/modeslideshow.h"

#include <QPushButton>

ProjectModeDialog::ProjectModeDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::ProjectModeDialog>())
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    // 模式标识键（顺序与 carousel 卡片一致）
    m_modeKeys << QString::fromLatin1(ProjectMode::kStationRemoteCheck)
               << QString::fromLatin1(ProjectMode::kMasterStationSimulation)
               << QString::fromLatin1(ProjectMode::kMasterStationPointMatch)
               << QString::fromLatin1(ProjectMode::kSequenceForwarding);

    // 模式架构图资源路径（与 m_modeKeys 顺序一致）
    const QStringList imagePaths = {
        QStringLiteral(":/resources/mode/stationremotecheck.png"),
        QStringLiteral(":/resources/mode/masterstationsimulation.png"),
        QStringLiteral(":/resources/mode/masterstationpointmatch.png"),
        QStringLiteral(":/resources/mode/sequenceforwarding.png"),
    };

    // 向轮播控件添加模式卡片（图片 + 标题 + 说明）
    for (int i = 0; i < m_modeKeys.size(); ++i)
    {
        const QString &key = m_modeKeys.at(i);
        QPixmap pix(imagePaths.value(i));
        ui->slide_mode->addMode(
            ProjectMode::displayName(key),
            ProjectMode::description(key),
            pix);
    }

    // 双击当前卡片 → 确认选择
    connect(ui->slide_mode, &ModeSlideShow::modeActivated,
            this, &QDialog::accept);

    // 按钮
    connect(ui->btn_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->btn_cancel, &QPushButton::clicked, this, &QDialog::reject);
}

ProjectModeDialog::~ProjectModeDialog() = default;

QString ProjectModeDialog::mode() const
{
    int idx = ui->slide_mode->currentIndex();
    if (idx < 0 || idx >= m_modeKeys.size())
        return m_modeKeys.value(0);
    return m_modeKeys.at(idx);
}
