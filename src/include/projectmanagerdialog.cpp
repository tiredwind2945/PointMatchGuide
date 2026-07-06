#include "projectmanagerdialog.h"
#include "projecteditdialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QFrame>
#include <QMessageBox>
#include <QDateTime>

ProjectManagerDialog::ProjectManagerDialog(QWidget *parent)
    : QDialog(parent)
{
    initUI();
    refreshProjectList();
    setWindowTitle("项目管理");
}

void ProjectManagerDialog::initUI()
{
    setMinimumSize(820, 520);
    resize(860, 560);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(16, 12, 16, 12);
    mainLayout->setSpacing(12);

    // ========== 顶栏 ==========
    auto *headerLayout = new QHBoxLayout();

    auto *lblHeader = new QLabel("项目管理");
    lblHeader->setStyleSheet("font-size: 20px; font-weight: bold; color: #1976D2;");
    headerLayout->addWidget(lblHeader);
    headerLayout->addStretch();

    m_btnNew = new QPushButton("  + 新建工程");
    m_btnNew->setFixedHeight(32);
    m_btnNew->setStyleSheet(
        "QPushButton { background: #1976D2; color: white; padding: 4px 18px;"
        " border-radius: 4px; font-weight: bold; font-size: 13px; }"
        "QPushButton:hover { background: #1565C0; }");
    headerLayout->addWidget(m_btnNew);

    m_btnOpen = new QPushButton("  打开工程");
    m_btnOpen->setFixedHeight(32);
    m_btnOpen->setStyleSheet(
        "QPushButton { background: #424242; color: white; padding: 4px 18px;"
        " border-radius: 4px; font-weight: bold; font-size: 13px; }"
        "QPushButton:hover { background: #616161; }");
    headerLayout->addWidget(m_btnOpen);

    mainLayout->addLayout(headerLayout);

    // ========== 分割线 ==========
    auto *line = new QFrame();
    line->setFrameShape(QFrame::HLine);
    line->setStyleSheet("color: #E0E0E0;");
    mainLayout->addWidget(line);

    // ========== 主体：左列表 + 右详情 ==========
    auto *bodyLayout = new QHBoxLayout();
    bodyLayout->setSpacing(16);

    // ---- 左侧：最近工程列表 ----
    auto *leftGroup = new QGroupBox("最近工程");
    leftGroup->setStyleSheet(
        "QGroupBox { font-weight: bold; font-size: 13px; border: none; }"
        "QGroupBox::title { color: #616161; padding-bottom: 4px; }");
    auto *leftLayout = new QVBoxLayout(leftGroup);
    leftLayout->setContentsMargins(0, 20, 0, 0);

    m_projectList = new QListWidget();
    m_projectList->setMinimumWidth(260);
    m_projectList->setMaximumWidth(300);
    m_projectList->setStyleSheet(
        "QListWidget { border: 1px solid #E0E0E0; border-radius: 4px; background: #FAFAFA; }"
        "QListWidget::item { padding: 10px 12px; border-bottom: 1px solid #F0F0F0; }"
        "QListWidget::item:selected { background: #E3F2FD; color: #1565C0; }"
        "QListWidget::item:hover { background: #F5F5F5; }");
    leftLayout->addWidget(m_projectList);

    bodyLayout->addWidget(leftGroup);

    // ---- 右侧：工程详情 ----
    auto *rightGroup = new QGroupBox("工程详情");
    rightGroup->setStyleSheet(
        "QGroupBox { font-weight: bold; font-size: 13px; border: none; }"
        "QGroupBox::title { color: #616161; padding-bottom: 4px; }");
    auto *rightLayout = new QVBoxLayout(rightGroup);
    rightLayout->setContentsMargins(16, 24, 16, 8);
    rightLayout->setSpacing(6);

    m_lblTitle = new QLabel("请选择一个工程");
    m_lblTitle->setStyleSheet("font-size: 18px; font-weight: bold; color: #212121;");
    rightLayout->addWidget(m_lblTitle);

    auto makeRow = [&](const QString &label, QLabel *&valueLabel) -> QHBoxLayout* {
        auto *row = new QHBoxLayout();
        auto *lbl = new QLabel(label);
        lbl->setStyleSheet("color: #757575; font-size: 12px; min-width: 70px;");
        lbl->setAlignment(Qt::AlignRight | Qt::AlignTop);
        valueLabel = new QLabel();
        valueLabel->setStyleSheet("color: #424242; font-size: 12px;");
        valueLabel->setWordWrap(true);
        row->addWidget(lbl);
        row->addWidget(valueLabel, 1);
        return row;
    };

    rightLayout->addLayout(makeRow("变电站:", m_lblStation));
    rightLayout->addLayout(makeRow("电压等级:", m_lblVoltage));
    rightLayout->addLayout(makeRow("厂商:", m_lblManufacturer));
    rightLayout->addLayout(makeRow("描述:", m_lblDesc));

    auto *detailFrame = new QFrame();
    detailFrame->setFrameShape(QFrame::HLine);
    detailFrame->setStyleSheet("color: #E0E0E0;");
    rightLayout->addWidget(detailFrame);

    rightLayout->addLayout(makeRow("SCD:",   m_lblScdPath));
    rightLayout->addLayout(makeRow("RCD:",   m_lblRcdPath));
    rightLayout->addLayout(makeRow("CIME:",  m_lblCimePath));

    auto *detailFrame2 = new QFrame();
    detailFrame2->setFrameShape(QFrame::HLine);
    detailFrame2->setStyleSheet("color: #E0E0E0;");
    rightLayout->addWidget(detailFrame2);

    rightLayout->addLayout(makeRow("创建时间:", m_lblCreateTime));

    rightLayout->addStretch();

    // 操作按钮
    auto *actionLayout = new QHBoxLayout();
    actionLayout->addStretch();

    m_btnDelete = new QPushButton("删除工程");
    m_btnDelete->setStyleSheet(
        "QPushButton { color: #D32F2F; border: 1px solid #FFCDD2;"
        " padding: 4px 14px; border-radius: 4px; font-size: 12px; }"
        "QPushButton:hover { background: #FFEBEE; }");
    actionLayout->addWidget(m_btnDelete);

    m_btnConfirm = new QPushButton("打开此工程");
    m_btnConfirm->setStyleSheet(
        "QPushButton { background: #1976D2; color: white; padding: 6px 24px;"
        " border-radius: 4px; font-weight: bold; font-size: 13px; }"
        "QPushButton:hover { background: #1565C0; }");
    actionLayout->addWidget(m_btnConfirm);

    rightLayout->addLayout(actionLayout);

    bodyLayout->addWidget(rightGroup, 1);
    mainLayout->addLayout(bodyLayout, 1);

    // ========== 底部按钮 ==========
    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->addStretch();

    auto *btnClose = new QPushButton("关闭");
    btnClose->setFixedWidth(80);
    bottomLayout->addWidget(btnClose);

    mainLayout->addLayout(bottomLayout);

    // ---- signals ----
    connect(m_projectList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_projects.size()) showProjectDetail(row);
    });
    connect(m_projectList, &QListWidget::itemDoubleClicked, this, &ProjectManagerDialog::onDoubleClicked);
    connect(m_btnNew,     &QPushButton::clicked, this, &ProjectManagerDialog::onNewProject);
    connect(m_btnOpen,    &QPushButton::clicked, this, &ProjectManagerDialog::onOpenProject);
    connect(m_btnDelete,  &QPushButton::clicked, this, &ProjectManagerDialog::onDeleteProject);
    connect(m_btnConfirm, &QPushButton::clicked, this, &ProjectManagerDialog::onOpenProject);
    connect(btnClose,     &QPushButton::clicked, this, &QDialog::reject);
}

void ProjectManagerDialog::refreshProjectList()
{
    m_projects = DBManager::instance().getAllProjects();
    m_projectList->clear();

    for (const auto &p : m_projects) {
        QString display = p.name;
        if (!p.voltageLevel.isEmpty())
            display += "  (" + p.voltageLevel + ")";
        auto *item = new QListWidgetItem(display, m_projectList);
        item->setToolTip(QString("站: %1\n创建: %2").arg(p.stationName, p.description));
    }

    if (!m_projects.isEmpty()) {
        m_projectList->setCurrentRow(0);
    } else {
        // 无工程时显示欢迎
        m_lblTitle->setText("欢迎使用自动对点向导");
        m_lblStation->setText("还没有工程，点击左上角 \"新建工程\" 开始");
        m_lblVoltage->setText("");
        m_lblManufacturer->setText("");
        m_lblDesc->setText("");
        m_lblScdPath->setText("");
        m_lblRcdPath->setText("");
        m_lblCimePath->setText("");
        m_lblCreateTime->setText("");
        m_btnDelete->setEnabled(false);
        m_btnConfirm->setEnabled(false);
    }
}

void ProjectManagerDialog::showProjectDetail(int index)
{
    if (index < 0 || index >= m_projects.size()) return;

    const auto &p = m_projects[index];

    m_lblTitle->setText(p.name);
    m_lblStation->setText(p.stationName.isEmpty() ? "—" : p.stationName);
    m_lblVoltage->setText(p.voltageLevel.isEmpty() ? "—" : p.voltageLevel);
    m_lblManufacturer->setText(p.manufacturer.isEmpty() ? "—" : p.manufacturer);
    m_lblDesc->setText(p.description.isEmpty() ? "—" : p.description);
    m_lblScdPath->setText(p.scdPath.isEmpty()  ? "—" : p.scdPath);
    m_lblRcdPath->setText(p.rcdPath.isEmpty()  ? "—" : p.rcdPath);
    m_lblCimePath->setText(p.cimePath.isEmpty() ? "—" : p.cimePath);
    m_lblCreateTime->setText("—");

    m_btnDelete->setEnabled(true);
    m_btnConfirm->setEnabled(true);
}

void ProjectManagerDialog::onProjectSelected()
{
    // 由 currentRowChanged 驱动
}

void ProjectManagerDialog::onNewProject()
{
    ProjectEditDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        ProjectInfo p = dlg.projectInfo();
        int id = DBManager::instance().saveProject(p);
        if (id > 0) {
            refreshProjectList();
            // 选中新建的项目
            for (int i = 0; i < m_projects.size(); ++i) {
                if (m_projects[i].id == id) {
                    m_projectList->setCurrentRow(i);
                    break;
                }
            }
        } else {
            QMessageBox::warning(this, "错误", "保存工程失败（站名可能重复）");
        }
    }
}

void ProjectManagerDialog::onOpenProject()
{
    int row = m_projectList->currentRow();
    if (row < 0 || row >= m_projects.size()) {
        QMessageBox::information(this, "提示", "请先选择一个工程");
        return;
    }
    m_selectedId = m_projects[row].id;
    m_selectedProj = m_projects[row];
    accept();
}

void ProjectManagerDialog::onDeleteProject()
{
    int row = m_projectList->currentRow();
    if (row < 0 || row >= m_projects.size()) return;

    const auto &p = m_projects[row];
    auto ret = QMessageBox::question(this, "确认删除",
        QString("确定要删除工程 \"%1\" 吗？\n此操作不可撤销，相关的通信配置也会一并删除。").arg(p.name),
        QMessageBox::Yes | QMessageBox::No);

    if (ret == QMessageBox::Yes) {
        if (DBManager::instance().deleteProject(p.id)) {
            refreshProjectList();
        } else {
            QMessageBox::warning(this, "错误", "删除工程失败");
        }
    }
}

void ProjectManagerDialog::onDoubleClicked(QListWidgetItem *item)
{
    Q_UNUSED(item);
    onOpenProject();
}
