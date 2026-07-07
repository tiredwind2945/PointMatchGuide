#include "projectmanagerdialog.h"
#include "ui_projectmanagerdialog.h"
#include "projecteditdialog.h"

#include <cstdlib>
#include <QFile>
#include <QMessageBox>

ProjectManagerDialog::ProjectManagerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::ProjectManagerDialog)
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    ui->splitter->setSizes({3000, 6000});

    // 设置样式表
    QFile styleFile(":/resources/qss/qss.qss");
    if (styleFile.open(QIODevice::ReadOnly)) {
        QString styleSheet = QLatin1String(styleFile.readAll());
        this->setStyleSheet(styleSheet);
    }

    // 信号连接
    connect(ui->projectList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_projects.size())
            showProjectDetail(row);
    });
    connect(ui->projectList, &QListWidget::itemDoubleClicked, this, &ProjectManagerDialog::onDoubleClicked);
    connect(ui->btnNewProject,    &QPushButton::clicked, this, &ProjectManagerDialog::onNewProject);
    connect(ui->btnDeleteProject, &QPushButton::clicked, this, &ProjectManagerDialog::onDeleteProject);
    connect(ui->btnOpenProject, &QPushButton::clicked, this, &ProjectManagerDialog::onOpenProject);
    connect(ui->btnMainPage,         &QPushButton::clicked, this, &QDialog::reject);

    refreshProjectList();
}

ProjectManagerDialog::~ProjectManagerDialog()
{
    delete ui;
}

void ProjectManagerDialog::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event);
    std::exit(0);
}

void ProjectManagerDialog::refreshProjectList()
{
    m_projects = DBManager::instance().getAllProjects();
    ui->projectList->clear();

    for (const auto &p : m_projects) {
        QString display = p.name;
        if (!p.voltageLevel.isEmpty())
            display += "  (" + p.voltageLevel + ")";
        auto *item = new QListWidgetItem(display, ui->projectList);
        item->setToolTip(QString("站: %1\n创建: %2").arg(p.stationName, p.description));
    }

    if (!m_projects.isEmpty()) {
        ui->projectList->setCurrentRow(0);
    } else {
        ui->lblDetailTitle->setText("欢迎使用自动对点向导");
        ui->lblStationVal->setText("还没有工程，点击左上角 \"新建工程\" 开始");
        ui->lblVoltageVal->setText("");
        ui->lblManufacturerVal->setText("");
        ui->lblDescVal->setText("");
        ui->lblScdPathVal->setText("");
        ui->lblRcdPathVal->setText("");
        ui->lblExcelPathVal->setText("");
        ui->lblCimePathVal->setText("");
        ui->lblCreateTimeVal->setText("");
        ui->btnDeleteProject->setEnabled(false);
        ui->btnOpenProject->setEnabled(false);
    }
}

void ProjectManagerDialog::showProjectDetail(int index)
{
    if (index < 0 || index >= m_projects.size()) return;

    const auto &p = m_projects[index];

    ui->lblDetailTitle->setText(p.name);
    ui->lblStationVal->setText(p.stationName.isEmpty() ? "—" : p.stationName);
    ui->lblVoltageVal->setText(p.voltageLevel.isEmpty() ? "—" : p.voltageLevel);
    ui->lblManufacturerVal->setText(p.manufacturer.isEmpty() ? "—" : p.manufacturer);
    ui->lblDescVal->setText(p.description.isEmpty() ? "—" : p.description);
    ui->lblScdPathVal->setText(p.scdPath.isEmpty()   ? "—" : p.scdPath);
    ui->lblRcdPathVal->setText(p.rcdPath.isEmpty()   ? "—" : p.rcdPath);
    ui->lblExcelPathVal->setText(p.excelPath.isEmpty() ? "—" : p.excelPath);
    ui->lblCimePathVal->setText(p.cimePath.isEmpty()  ? "—" : p.cimePath);
    ui->lblCreateTimeVal->setText("—");

    ui->btnDeleteProject->setEnabled(true);
    ui->btnOpenProject->setEnabled(true);
}

void ProjectManagerDialog::onNewProject()
{
    ProjectEditDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        ProjectInfo p = dlg.projectInfo();
        int id = DBManager::instance().saveProject(p);
        if (id > 0) {
            refreshProjectList();
            for (int i = 0; i < m_projects.size(); ++i) {
                if (m_projects[i].id == id) {
                    ui->projectList->setCurrentRow(i);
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
    int row = ui->projectList->currentRow();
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
    int row = ui->projectList->currentRow();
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
