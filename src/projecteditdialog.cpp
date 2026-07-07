#include "projecteditdialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QPushButton>
#include <QLabel>
#include <QMessageBox>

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

    // 电压等级下拉选中（找不到则直接设文本，因为可编辑）
    int idx = m_cmbVoltage->findText(proj.voltageLevel);
    if (idx >= 0)
        m_cmbVoltage->setCurrentIndex(idx);
    else
        m_cmbVoltage->setCurrentText(proj.voltageLevel);
}

void ProjectEditDialog::initUI()
{
    setFixedSize(480, 380);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(12);
    mainLayout->setContentsMargins(20, 16, 20, 16);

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
    // 保留编辑时不显示的字段
    p.scdPath      = m_origProj.scdPath;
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
