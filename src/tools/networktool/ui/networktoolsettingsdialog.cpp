#include "networktoolsettingsdialog.h"
#include "ui_networktoolsettingsdialog.h"

#include <QFileDialog>

NetworkToolSettingsDialog::NetworkToolSettingsDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::NetworkToolSettingsDialog>())
{
    ui->setupUi(this);
    connect(ui->btn_browse_capture_dir, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择抓包保存目录"), ui->le_capture_dir->text());
        if (!path.isEmpty()) ui->le_capture_dir->setText(path);
    });
    connect(ui->btn_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(ui->btn_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

NetworkToolSettingsDialog::~NetworkToolSettingsDialog() = default;

void NetworkToolSettingsDialog::setSettings(const NetworkTool::NetworkToolSettings &settings)
{
    ui->spb_ping_count->setValue(settings.pingCount);
    ui->spb_ping_timeout->setValue(settings.pingTimeoutMs);
    ui->spb_tcp_timeout->setValue(settings.tcpTimeoutMs);
    ui->spb_log_max->setValue(settings.logMaxEntries);
    ui->chk_auto_scroll->setChecked(settings.autoScrollResults);
    ui->chk_remember_target->setChecked(settings.rememberLastTarget);
    ui->le_capture_dir->setText(settings.captureSaveDir);
}

NetworkTool::NetworkToolSettings NetworkToolSettingsDialog::settings() const
{
    NetworkTool::NetworkToolSettings result;
    result.pingCount = ui->spb_ping_count->value();
    result.pingTimeoutMs = ui->spb_ping_timeout->value();
    result.tcpTimeoutMs = ui->spb_tcp_timeout->value();
    result.logMaxEntries = ui->spb_log_max->value();
    result.autoScrollResults = ui->chk_auto_scroll->isChecked();
    result.rememberLastTarget = ui->chk_remember_target->isChecked();
    result.captureSaveDir = ui->le_capture_dir->text().trimmed();
    return result;
}
