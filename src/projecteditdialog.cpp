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

// 从 SCD 文件名中提取电压等级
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

ProjectEditDialog::ProjectEditDialog(const ProjectInfo &proj, QWidget *parent)
    : QDialog(parent)
    , m_origProj(proj)
{
    initUI();
    setWindowTitle("编辑工程");

    m_editId = proj.id;
    m_editName->setText(proj.name);
    m_editStation->setText(proj.stationName);
    m_editManufacturer->setText(proj.manufacturer);
    m_editDesc->setPlainText(proj.description);

    // 还原 SCD 路径
    if (!proj.scdPath.isEmpty()) {
        m_scdPath = proj.scdPath;
        m_scdPathEdit->setText(proj.scdPath);
        m_scdStatusLabel->setText("已选择");
        m_scdStatusLabel->setStyleSheet("color: green;");
    }

    // 电压等级下拉选中
    int idx = m_cmbVoltage->findText(proj.voltageLevel);
    if (idx >= 0)
        m_cmbVoltage->setCurrentIndex(idx);
    else
        m_cmbVoltage->setCurrentText(proj.voltageLevel);
}

void ProjectEditDialog::initUI()
{
    setFixedSize(520, 460);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(12);
    mainLayout->setContentsMargins(20, 16, 20, 16);

    // ========== SCD 文件选择行 ==========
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

    // 分隔线
    auto *separator = new QLabel();
    separator->setFixedHeight(1);
    separator->setStyleSheet("background: #E0E0E0;");
    mainLayout->addWidget(separator);

    // 标题
    auto *titleLabel = new QLabel("工程信息");
    titleLabel->setStyleSheet("font-size: 16px; font-weight: bold; color: #1976D2;");
    mainLayout->addWidget(titleLabel);

    // 表单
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

    // 按钮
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

    // 解析 SCD 并自动填充
    fillFromScd(selectedFile);
}

void ProjectEditDialog::fillFromScd(const QString &scdPath)
{
    ScdParser parser;
    if (!parser.parse(scdPath))
        return;

    // 1. 获取 Substation 信息
    auto substations = parser.getSubstations();
    if (!substations.isEmpty()) {
        const auto &sub = substations.first();
        if (m_editStation->text().trimmed().isEmpty())
            m_editStation->setText(sub.name);
        if (m_editDesc->toPlainText().trimmed().isEmpty())
            m_editDesc->setPlainText(sub.desc);

        // 工程名称默认用站名
        if (m_editName->text().trimmed().isEmpty())
            m_editName->setText(sub.name);
    }

    // 2. 获取电压等级（从文件名推断）
    QString voltage = detectVoltageLevelFromFileName(scdPath);
    if (!voltage.isEmpty()) {
        int idx = m_cmbVoltage->findText(voltage);
        if (idx >= 0)
            m_cmbVoltage->setCurrentIndex(idx);
        else
            m_cmbVoltage->setCurrentText(voltage);
    }

    // 3. 获取厂商列表（从各 IED 的 manufacturer 合并去重）
    QSet<QString> manufacturers;
    for (const auto &ied : parser.getIED()) {
        if (!ied.manufacturer.isEmpty())
            manufacturers.insert(ied.manufacturer);
    }
    if (!manufacturers.isEmpty() && m_editManufacturer->text().trimmed().isEmpty())
        m_editManufacturer->setText(manufacturers.values().join("; "));
}

ProjectInfo ProjectEditDialog::projectInfo() const
{
    ProjectInfo p;
    p.id           = m_editId;
    p.name         = m_editName->text().trimmed();
    p.stationName  = m_editStation->text().trimmed();
    p.voltageLevel = m_cmbVoltage->currentText().trimmed();
    p.manufacturer = m_editManufacturer->text().trimmed();
    p.description  = m_editDesc->toPlainText().trimmed();
    p.scdPath      = m_scdPath;
    // 编辑模式下保留其他路径
    if (m_scdPath.isEmpty())
        p.scdPath = m_origProj.scdPath;
    p.rcdPath      = m_origProj.rcdPath;
    p.cimePath     = m_origProj.cimePath;
    p.excelPath    = m_origProj.excelPath;
    p.createTime   = m_origProj.createTime;
    return p;
}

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
