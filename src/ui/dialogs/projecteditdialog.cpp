#include "projecteditdialog.h"
#include "scdparser.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>
#include <QDir>
#include <QSet>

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
