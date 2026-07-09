#include "projectmanagerdialog.h"
#include "ui_projectmanagerdialog.h"
#include "projecteditdialog.h"
#include "appconfig.h"
#include "projectmanager.h"

#include <cstdlib>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QSqlQuery>
#include <QSqlDatabase>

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
    connect(ui->project_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_projects.size())
            showProjectDetail(row);
    });
    connect(ui->project_list, &QListWidget::itemDoubleClicked, this, &ProjectManagerDialog::onDoubleClicked);
    connect(ui->btn_newproject,    &QPushButton::clicked, this, &ProjectManagerDialog::onNewProject);
    connect(ui->btn_deleteproject, &QPushButton::clicked, this, &ProjectManagerDialog::onDeleteProject);
    connect(ui->btn_openproject, &QPushButton::clicked, this, &ProjectManagerDialog::onOpenProject);
    connect(ui->btn_mainpage,         &QPushButton::clicked, this, &QDialog::reject);

    // 右键菜单
    ui->project_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->project_list, &QWidget::customContextMenuRequested,
            this, &ProjectManagerDialog::onContextMenu);

    refreshProjectList();
}

ProjectManagerDialog::~ProjectManagerDialog()
{
    delete ui;
}

void ProjectManagerDialog::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event);
    reject();
}

void ProjectManagerDialog::refreshProjectList()
{
    m_projects = DBManager::instance().getAllProjects();
    ui->project_list->clear();

    for (const auto &p : m_projects) {
        QString display = p.name;
        if (!p.voltageLevel.isEmpty())
            display += "  (" + p.voltageLevel + ")";
        auto *item = new QListWidgetItem(display, ui->project_list);
        item->setToolTip(QString("站: %1\n创建: %2").arg(p.stationName, p.description));
    }

    if (!m_projects.isEmpty()) {
        ui->project_list->setCurrentRow(0);
    } else {
        ui->lbl_detailtitle->setText("欢迎使用自动对点向导");
        ui->lbl_stationval->setText("还没有工程，点击左上角 \"新建工程\" 开始");
        ui->lbl_voltageval->setText("");
        ui->lbl_manufacturerval->setText("");
        ui->lbl_descval->setText("");
        ui->lbl_scdpathval->setText("");
        ui->lbl_rcdpathval->setText("");
        ui->lbl_excelpathval->setText("");
        ui->lbl_cimepathval->setText("");
        ui->lbl_createtimeval->setText("");
        ui->btn_deleteproject->setEnabled(false);
        ui->btn_openproject->setEnabled(false);
    }
}

void ProjectManagerDialog::showProjectDetail(int index)
{
    if (index < 0 || index >= m_projects.size()) return;

    const auto &p = m_projects[index];

    ui->lbl_detailtitle->setText(p.name);
    ui->lbl_stationval->setText(p.stationName.isEmpty() ? "—" : p.stationName);
    ui->lbl_voltageval->setText(p.voltageLevel.isEmpty() ? "—" : p.voltageLevel);
    ui->lbl_descval->setText(p.description.isEmpty() ? "—" : p.description);
    ui->lbl_createtimeval->setText(p.createTime.isEmpty() ? "—" : p.createTime);

    // 从 project_file 表查询各类型文件的当前版本路径
    auto &db = DBManager::instance();
    auto showFilePath = [&](int fileType, QLabel *lbl) {
        auto files = db.getProjectFiles(p.id, fileType);
        QString path;
        for (const auto &f : files) {
            if (f["is_current"].toInt() == 1) {
                path = f["file_path"].toString();
                break;
            }
        }
        if (path.isEmpty() && !files.isEmpty())
            path = files.first()["file_path"].toString();
        lbl->setText(path.isEmpty() ? "—" : path);
    };

    // 显示厂商信息（从 project 关联的 ied 表获取）
    {
        QSqlDatabase db = QSqlDatabase::database();
        QSqlQuery q(db);
        q.prepare("SELECT DISTINCT manufacturer FROM ied WHERE project_id = ? AND manufacturer IS NOT NULL AND manufacturer != ''");
        q.addBindValue(p.id);
        QStringList mfgs;
        if (q.exec()) {
            while (q.next())
                mfgs << q.value(0).toString();
        }
        ui->lbl_manufacturerval->setText(mfgs.isEmpty() ? "—" : mfgs.join("; "));
    }

    showFilePath(1, ui->lbl_scdpathval);   // SCD
    showFilePath(2, ui->lbl_rcdpathval);   // RCD
    showFilePath(3, ui->lbl_cimepathval);  // CIME
    showFilePath(4, ui->lbl_excelpathval); // 主站点表

    ui->btn_deleteproject->setEnabled(true);
    ui->btn_openproject->setEnabled(true);
}

void ProjectManagerDialog::onNewProject()
{
    ProjectEditDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        ProjectInfo p = dlg.projectInfo();
        int id = DBManager::instance().saveProject(p);
        if (id > 0) {
            // 如果对话框中有 SCD 文件，复制到工程目录
            QString scdPath = dlg.scdFilePath();
            if (!scdPath.isEmpty()) {
                ProjectManager &pm = ProjectManager::instance();
                QString projDir = AppConfig::instance().defaultProjectsDir() + p.name + "/";
                pm.setProjectDir(projDir);
                pm.ensureSubDir("files/scd");
                pm.importFile(scdPath, ProjectManager::FT_SCD, id);
            }
            refreshProjectList();
            for (int i = 0; i < m_projects.size(); ++i) {
                if (m_projects[i].id == id) {
                    ui->project_list->setCurrentRow(i);
                    break;
                }
            }

            // 询问是否立即打开此工程
            auto ret = QMessageBox::question(this, "新建工程",
                QString("工程 \"%1\" 创建成功！\n是否立即打开？").arg(p.name),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            if (ret == QMessageBox::Yes) {
                m_selectedId = id;
                m_selectedProj = p;
                m_selectedProj.id = id;
                accept();
                return;
            }
        } else {
            QMessageBox::warning(this, "错误", "保存工程失败（站名可能重复）");
        }
    }
}

void ProjectManagerDialog::onOpenProject()
{
    int row = ui->project_list->currentRow();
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
    int row = ui->project_list->currentRow();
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

void ProjectManagerDialog::onEditProject()
{
    int row = ui->project_list->currentRow();
    if (row < 0 || row >= m_projects.size()) {
        QMessageBox::information(this, "提示", "请先选择一个工程");
        return;
    }

    ProjectEditDialog dlg(m_projects[row], this);
    if (dlg.exec() == QDialog::Accepted) {
        ProjectInfo p = dlg.projectInfo();
        if (DBManager::instance().saveProject(p) > 0) {
            // 编辑时如果换了 SCD 文件，复制到工程目录
            QString scdPath = dlg.scdFilePath();
            if (!scdPath.isEmpty()) {
                ProjectManager &pm = ProjectManager::instance();
                QString projDir = AppConfig::instance().defaultProjectsDir() + p.name + "/";
                pm.setProjectDir(projDir);
                pm.ensureSubDir("files/scd");
                pm.importFile(scdPath, ProjectManager::FT_SCD, p.id);
            }
            refreshProjectList();
            for (int i = 0; i < m_projects.size(); ++i) {
                if (m_projects[i].id == p.id) {
                    ui->project_list->setCurrentRow(i);
                    break;
                }
            }
        } else {
            QMessageBox::warning(this, "错误", "保存工程失败（站名可能重复）");
        }
    }
}

void ProjectManagerDialog::onContextMenu(const QPoint &pos)
{
    QListWidgetItem *item = ui->project_list->itemAt(pos);
    if (!item) return;

    // 选中右键点击的项
    ui->project_list->setCurrentItem(item);

    QMenu menu(this);
    QAction *actEdit = menu.addAction("编辑工程详情");
    connect(actEdit, &QAction::triggered, this, &ProjectManagerDialog::onEditProject);
    menu.addSeparator();
    QAction *actDelete = menu.addAction("删除工程");
    connect(actDelete, &QAction::triggered, this, &ProjectManagerDialog::onDeleteProject);
    menu.exec(ui->project_list->mapToGlobal(pos));
}

void ProjectManagerDialog::onDoubleClicked(QListWidgetItem *item)
{
    Q_UNUSED(item);
    onOpenProject();
}
