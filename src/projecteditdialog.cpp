#include "projecteditdialog.h"
#include "scdparser.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QPushButton>
#include <QLabel>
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
{
    initUI();
    setWindowTitle("新建工程");
}

void ProjectEditDialog::initUI()
{
    setFixedSize(520, 460);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(12);
    mainLayout->setContentsMargins(20, 16, 20, 16);

    auto *scdLayout = new QHBoxLayout();
    auto *scdLabel = new QLabel("SCD文件:");
    scdLabel->setStyleSheet("font-weight: bold;");
    m_scdPathEdit = new QLineEdit();
    m_scdPathEdit->setReadOnly(true);
    m_scdPathEdit->setPlaceholderText("选择 SCD 文件后将自动填充工程信息...");
    m_btnBrowseSCD = new QPushButton("选择文件");
    m_btnBrowseSCD->setFixedWidth(80);
    m_scdStatusLabel = new QLabel("");
    m_scdStatusLabel->setFixedWidth(60);
    scdLayout->addWidget(scdLabel);
    scdLayout->addWidget(m_scdPathEdit, 1);
    scdLayout->addWidget(m_btnBrowseSCD);
    scdLayout->addWidget(m_scdStatusLabel);
    mainLayout->addLayout(scdLayout);

    auto *separator = new QLabel();
    separator->setFixedHeight(1);
    separator->setStyleSheet("background: #E0E0E0;");
    mainLayout->addWidget(separator);

    auto *titleLabel = new QLabel("工程信息");
    titleLabel->setStyleSheet("font-size: 16px; font-weight: bold; color: #1976D2;");
    mainLayout->addWidget(titleLabel);

    auto *form = new QFormLayout();
    form->setSpacing(8);
    form->setLabelAlignment(Qt::AlignRight);

    m_editName = new QLineEdit();
    m_editName->setPlaceholderText("例如：泉水塘35kV工程");
    form->addRow("工程名称:", m_editName);

    m_editStation = new QLineEdit();
    m_editStation->setPlaceholderText("例如：泉水塘");
    form->addRow("变电站名称:", m_editStation);

    m_cmbVoltage = new QComboBox();
    m_cmbVoltage->setEditable(true);
    m_cmbVoltage->addItems({"", "35kV", "110kV", "220kV", "500kV", "750kV", "1000kV"});
    m_cmbVoltage->setCurrentIndex(0);
    form->addRow("电压等级:", m_cmbVoltage);

    m_editManufacturer = new QLineEdit();
    m_editManufacturer->setPlaceholderText("例如：南瑞继保");
    form->addRow("厂商:", m_editManufacturer);

    m_editDesc = new QTextEdit();
    m_editDesc->setPlaceholderText("工程描述（可选）");
    m_editDesc->setMaximumHeight(80);
    form->addRow("描述:", m_editDesc);

    mainLayout->addLayout(form);
    mainLayout->addStretch();

    auto *btnLayout = new QHBoxLayout();
    btnLayout->addStretch();
    auto *btnCancel = new QPushButton("取消");
    btnCancel->setFixedWidth(80);
    btnLayout->addWidget(btnCancel);
    auto *btnOk = new QPushButton("确定");
    btnOk->setFixedWidth(80);
    btnOk->setDefault(true);
    btnOk->setStyleSheet("QPushButton { background: #1976D2; color: white; padding: 6px 16px; border-radius: 4px; }");
    btnLayout->addWidget(btnOk);
    mainLayout->addLayout(btnLayout);

    connect(btnOk, &QPushButton::clicked, this, &ProjectEditDialog::onAccept);
    connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_btnBrowseSCD, &QPushButton::clicked, this, &ProjectEditDialog::onBrowseSCD);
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
    m_scdPathEdit->setText(selectedFile);
    m_scdStatusLabel->setText("已选择");
    m_scdStatusLabel->setStyleSheet("color: green;");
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
        if (m_editStation->text().trimmed().isEmpty())
            m_editStation->setText(sub.name);
        if (m_editDesc->toPlainText().trimmed().isEmpty())
            m_editDesc->setPlainText(sub.desc);
        if (m_editName->text().trimmed().isEmpty())
            m_editName->setText(sub.name);
    }

    QString voltage = detectVoltageLevelFromFileName(scdPath);
    if (!voltage.isEmpty()) {
        int idx = m_cmbVoltage->findText(voltage);
        if (idx >= 0)
            m_cmbVoltage->setCurrentIndex(idx);
        else
            m_cmbVoltage->setCurrentText(voltage);
    }

    QSet<QString> manufacturers;
    for (const auto &ied : parser.getIED()) {
        if (!ied.manufacturer.isEmpty())
            manufacturers.insert(ied.manufacturer);
    }
    if (!manufacturers.isEmpty() && m_editManufacturer->text().trimmed().isEmpty())
        m_editManufacturer->setText(manufacturers.values().join("; "));
}

QString ProjectEditDialog::projectName() const { return m_editName->text().trimmed(); }
QString ProjectEditDialog::stationName() const { return m_editStation->text().trimmed(); }
QString ProjectEditDialog::voltageLevel() const { return m_cmbVoltage->currentText().trimmed(); }
QString ProjectEditDialog::description() const { return m_editDesc->toPlainText().trimmed(); }

void ProjectEditDialog::onAccept()
{
    if (m_editName->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, "提示", "请输入工程名称");
        m_editName->setFocus();
        return;
    }
    if (m_editStation->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, "提示", "请输入变电站名称");
        m_editStation->setFocus();
        return;
    }
    accept();
}
