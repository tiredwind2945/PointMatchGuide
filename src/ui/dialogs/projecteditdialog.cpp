#include "projecteditdialog.h"
#include "include/dataparsers.h"
#include "projectmode.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>
#include <QDir>
#include <QSet>
#include <QComboBox>

static QString detectVoltageLevelFromFileName(const QString &filePath)
{
    QFileInfo fi(filePath);
    QString fileName = fi.completeBaseName();
    static const QVector<QString> knownLevels = {
        "1000kV", "750kV", "500kV", "330kV", "220kV",
        "110kV", "66kV", "35kV", "20kV", "10kV", "6kV", "3kV"
    };
    for (const QString &level : knownLevels) {
        if (fileName.contains(level, Qt::CaseInsensitive))
            return level;
    }
    return {};
}

ProjectEditDialog::ProjectEditDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::ProjectEditDialog)
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    connect(ui->btnOk, &QPushButton::clicked, this, &ProjectEditDialog::onAccept);
    connect(ui->btnCancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ui->btnBrowseSCD, &QPushButton::clicked, this, &ProjectEditDialog::onBrowseSCD);

    // 对点模式下拉绑定模式标识，并随选择更新说明 tooltip
    ui->cmbMode->setItemData(0, QString::fromLatin1(ProjectMode::kStationRemoteCheck));
    ui->cmbMode->setItemData(1, QString::fromLatin1(ProjectMode::kMasterStationSimulation));
    ui->cmbMode->setItemData(2, QString::fromLatin1(ProjectMode::kMasterStationPointMatch));
    ui->cmbMode->setItemData(3, QString::fromLatin1(ProjectMode::kSequenceForwarding));
    connect(ui->cmbMode, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                ui->cmbMode->setToolTip(
                    ProjectMode::description(ui->cmbMode->currentData().toString()));
            });
    ui->cmbMode->setToolTip(
        ProjectMode::description(ui->cmbMode->currentData().toString()));
}

void ProjectEditDialog::setCreationMode(const QString &modeKey)
{
    const QString normalizedMode = ProjectMode::normalize(modeKey);
    const int modeIdx = ui->cmbMode->findData(normalizedMode);
    if (modeIdx >= 0)
        ui->cmbMode->setCurrentIndex(modeIdx);

    // 新建流程的模式由最先弹出的 ProjectModeDialog 确定，避免在此处产生二次选择。
    ui->cmbMode->setEnabled(false);
    ui->cmbMode->setToolTip(ProjectMode::description(normalizedMode));
    setScdImportVisible(normalizedMode != QLatin1String(ProjectMode::kMasterStationSimulation));
}

void ProjectEditDialog::setScdImportVisible(bool visible)
{
    // 使用布局内控件显隐保留 .ui 定义的排版；隐藏时同时清空路径，确保不会误导入。
    ui->scd_label->setVisible(visible);
    ui->scdPathEdit->setVisible(visible);
    ui->btnBrowseSCD->setVisible(visible);
    ui->scdStatusLabel->setVisible(visible);
    ui->separator->setVisible(visible);
    if (!visible) {
        m_scdPath.clear();
        ui->scdPathEdit->clear();
        ui->scdStatusLabel->clear();
    }
}

void ProjectEditDialog::setEditMode(const QString &name, const QString &station,
                                    const QString &voltage, const QString &desc,
                                    const QString &modeKey)
{
    // 编辑模式：标题提示 + 禁用 SCD 区（SCD 关联不在本对话框维护）
    setWindowTitle(QStringLiteral("编辑工程"));
    ui->scdPathEdit->setEnabled(false);
    ui->btnBrowseSCD->setEnabled(false);
    ui->scdStatusLabel->clear();

    ui->editName->setText(name);
    ui->editStation->setText(station);
    const int voltageIdx = ui->cmbVoltage->findText(voltage);
    if (voltageIdx >= 0)
        ui->cmbVoltage->setCurrentIndex(voltageIdx);
    else
        ui->cmbVoltage->setCurrentText(voltage);
    ui->editDesc->setPlainText(desc);
    const int modeIdx = ui->cmbMode->findData(modeKey);
    if (modeIdx >= 0)
        ui->cmbMode->setCurrentIndex(modeIdx);
}

void ProjectEditDialog::onBrowseSCD()
{
    QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    QString selectedFile = QFileDialog::getOpenFileName(this, tr("选择SCD文件"), lastDir, "SCD文件(*.scd *.SCD)");
    if (!QFileInfo(selectedFile).isFile())
        return;

    if (!ScdParser::isValidFile(selectedFile)) {
        QMessageBox::warning(this, "提示", "选择的文件不是规范的SCD文件！");
        return;
    }

    m_scdPath = selectedFile;
    ui->scdPathEdit->setText(selectedFile);
    ui->scdStatusLabel->setText("已选择");
    ui->scdStatusLabel->setStyleSheet("color: green;");
    QSettings().setValue("LastOpenDir", QFileInfo(selectedFile).absolutePath());
    fillFromScd(selectedFile);
}

void ProjectEditDialog::fillFromScd(const QString &scdPath)
{
    ScdParser parser;
    if (!parser.parse(scdPath))
        return;

    auto substations = parser.getSubstations();
    if (!substations.isEmpty()) {
        const auto &sub = substations.first();
        if (ui->editStation->text().trimmed().isEmpty())
            ui->editStation->setText(sub.name);
        if (ui->editDesc->toPlainText().trimmed().isEmpty())
            ui->editDesc->setPlainText(sub.desc);
        if (ui->editName->text().trimmed().isEmpty())
            ui->editName->setText(sub.name);
    }

    QString voltage = detectVoltageLevelFromFileName(scdPath);
    if (!voltage.isEmpty()) {
        int idx = ui->cmbVoltage->findText(voltage);
        if (idx >= 0)
            ui->cmbVoltage->setCurrentIndex(idx);
        else
            ui->cmbVoltage->setCurrentText(voltage);
    }

    QSet<QString> manufacturers;
    for (const auto &ied : parser.getIED()) {
        if (!ied.manufacturer.isEmpty())
            manufacturers.insert(ied.manufacturer);
    }
    if (!manufacturers.isEmpty() && ui->editManufacturer->text().trimmed().isEmpty())
        ui->editManufacturer->setText(manufacturers.values().join("; "));
}

QString ProjectEditDialog::projectName() const { return ui->editName->text().trimmed(); }
QString ProjectEditDialog::stationName() const { return ui->editStation->text().trimmed(); }
QString ProjectEditDialog::voltageLevel() const { return ui->cmbVoltage->currentText().trimmed(); }
QString ProjectEditDialog::description() const { return ui->editDesc->toPlainText().trimmed(); }
QString ProjectEditDialog::mode() const { return ui->cmbMode->currentData().toString(); }

void ProjectEditDialog::onAccept()
{
    if (ui->editName->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, "提示", "请输入工程名称");
        ui->editName->setFocus();
        return;
    }
    if (ui->editStation->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, "提示", "请输入变电站名称");
        ui->editStation->setFocus();
        return;
    }
    accept();
}
