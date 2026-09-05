#include "projectmanagerdialog.h"
#include "ui_projectmanagerdialog.h"
#include "projecteditdialog.h"
#include "pointmatch/common/ui/projectmodedialog.h"
#include "pointmatch/common/core/projectmode.h"
#include "store/facade/dbmanager.h"
#include "ui/theme/themedicon.h"

#include <cstdlib>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QMenu>
#include <QMessageBox>
#include <QFileDialog>
#include <QDateTime>
#include <QSqlQuery>
#include <QSqlDatabase>
#include <QSettings>
#include <QInputDialog>
#include <QStandardPaths>
#include <QCloseEvent>
#include <QPainter>
#include <QPixmap>
#include <QApplication>

ProjectManagerDialog::ProjectManagerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::ProjectManagerDialog)
{
    ui->setupUi(this);
    // 任务栏图标：QDialog 默认类型为 Qt::Dialog（Dialog 已含 Window 位，直接 | 无效），
    // 需先清掉 WindowType_Mask 再设为 Qt::Window，否则启动阶段项目管理窗口不进任务栏、看不到图标
    setWindowFlags(((windowFlags() & ~Qt::WindowType_Mask) | Qt::Window)
                   & ~Qt::WindowContextHelpButtonHint);
    ui->splitter->setSizes({3000, 6000});

    // 与主页主题按钮及网络页刷新按钮共用着色规则：应用色板随主题切换后，
    // 统一由 paletteChanged 触发重新着色，避免图标停留在旧主题颜色。
    connect(qApp, &QApplication::paletteChanged, this,
            [this](const QPalette &) { refreshProjectsButtonIcon(); });

    // 与主页主题按钮使用相同的几何约束，图标颜色由当前主题色板统一生成。
    ui->btn_refresh_projects->setStyleSheet(QStringLiteral("QToolButton { padding: 0; }"));
    refreshProjectsButtonIcon();

    connect(ui->project_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_projects.size())
            showProjectDetail(row);
    });
    connect(ui->project_list, &QListWidget::itemDoubleClicked, this, &ProjectManagerDialog::onDoubleClicked);
    connect(ui->btn_newproject,    &QPushButton::clicked, this, &ProjectManagerDialog::onNewProject);
    connect(ui->btn_deleteproject, &QPushButton::clicked, this, &ProjectManagerDialog::onDeleteProject);
    connect(ui->btn_openproject,   &QPushButton::clicked, this, &ProjectManagerDialog::onOpenProject);
    connect(ui->btn_all_apps, &QPushButton::clicked,
            this, &ProjectManagerDialog::allAppsRequested);
    connect(ui->btn_refresh_projects, &QToolButton::clicked,
            this, &ProjectManagerDialog::onRefreshProjects);

    ui->project_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->project_list, &QWidget::customContextMenuRequested,
            this, &ProjectManagerDialog::onContextMenu);

    refreshProjectList();
}

ProjectManagerDialog::~ProjectManagerDialog() { delete ui; }

void ProjectManagerDialog::closeEvent(QCloseEvent *event)
{
    // 系统关闭结束工程选择，不打开工作页面。
    event->accept();
    done(ExitApplication);
}

void ProjectManagerDialog::refreshProjectList()
{
    // 手动刷新时尽量保持用户当前选择；目录失效时再自然回落到首项。
    QString selectedPath;
    const int selectedRow = ui->project_list->currentRow();
    if (selectedRow >= 0 && selectedRow < m_projects.size())
        selectedPath = m_projects[selectedRow].path;

    m_projects.clear();
    ui->project_list->clear();

    // 从 DBManager 的 config 库加载最近工程
    auto recentList = DBManager::instance().getRecentProjects();
    for (const auto &r : recentList) {
        if (!QDir(r.path).exists())
            continue;
        ProjectItem item;
        item.name = r.name;
        item.path = r.path;
        item.stationName = r.stationName;

        QSettings info(r.path + "/project_info.ini", QSettings::IniFormat);
        item.voltageLevel = info.value("Info/voltageLevel").toString();
        item.description  = info.value("Info/description").toString();
        item.createTime   = info.value("Info/createTime").toString();
        item.mode         = info.value("Info/mode").toString();

        m_projects.append(item);
    }

    for (const auto &p : m_projects) {
        QString display = p.name;
        if (!p.voltageLevel.isEmpty())
            display += "  (" + p.voltageLevel + ")";
        auto *item = new QListWidgetItem(display, ui->project_list);
        item->setToolTip(QString("路径: %1\n站: %2").arg(p.path, p.stationName));
    }

    if (!m_projects.isEmpty()) {
        int rowToSelect = 0;
        for (int i = 0; i < m_projects.size(); ++i) {
            if (m_projects[i].path == selectedPath) {
                rowToSelect = i;
                break;
            }
        }
        ui->project_list->setCurrentRow(rowToSelect);
    } else {
        ui->lbl_detailtitle->setText("欢迎使用自动对点向导");
        ui->lbl_stationval->setText("点击左上角 \"新建工程\" 或 \"浏览工程目录\" 打开已有工程");
        ui->lbl_voltageval->setText("");
        ui->lbl_manufacturerval->setText("");
        ui->lbl_descval->setText("");
        ui->lbl_modeval->setText("");
        ui->lbl_scdpathval->setText("");
        ui->lbl_rcdpathval->setText("");
        ui->lbl_excelpathval->setText("");
        ui->lbl_cimepathval->setText("");
        ui->lbl_createtimeval->setText("");
        ui->btn_deleteproject->setEnabled(false);
        ui->btn_openproject->setEnabled(false);
    }
}

void ProjectManagerDialog::onRefreshProjects()
{
    // 重新读取配置库并现场检查工程目录，已被移动或删除的工程不再显示。
    refreshProjectList();
}

void ProjectManagerDialog::refreshProjectsButtonIcon()
{
    QPixmap pixmap(QStringLiteral(":/theme/refresh.svg"));
    if (pixmap.isNull()) {
        ui->btn_refresh_projects->setIcon({});
        return;
    }

    // 控件未显示前（对话框构造阶段）其 palette 尚未生效，
    // 先 ensurePolished 让主题色板参与计算，与主题按钮一致，避免启动时取到默认色。
    ui->btn_refresh_projects->ensurePolished();

    // SVG 只描述轮廓；运行时按按钮前景色着色，保持与主题按钮完全一致。
    QPainter painter(&pixmap);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pixmap.rect(), ui->btn_refresh_projects->palette()
                                      .color(QPalette::ButtonText));
    painter.end();
    ui->btn_refresh_projects->setIcon(QIcon(pixmap));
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
    ui->lbl_modeval->setText(p.mode.isEmpty() ? "—"
                                              : ProjectMode::displayName(p.mode));

    // 从 project.db 查询文件信息
    QString dbPath = p.path + "/project.db";
    if (QFile::exists(dbPath)) {
        // 临时打开工程 DB 查询文件列表
        // 作用域结束、db 句柄销毁后才可移除连接，否则 removeDatabase 会报警告
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "detail_query");
            db.setDatabaseName(dbPath);
            if (db.open()) {
                auto getPath = [&](int fileType) -> QString {
                    QSqlQuery q(db);
                    q.prepare("SELECT file_path FROM project_file WHERE file_type = ? AND is_current = 1 LIMIT 1");
                    q.addBindValue(fileType);
                    if (q.exec() && q.next())
                        return q.value(0).toString();
                    return {};
                };
                ui->lbl_scdpathval->setText(getPath(1).isEmpty() ? "—" : getPath(1));
                ui->lbl_rcdpathval->setText(getPath(2).isEmpty() ? "—" : getPath(2));
                ui->lbl_cimepathval->setText(getPath(3).isEmpty() ? "—" : getPath(3));
                ui->lbl_excelpathval->setText(getPath(4).isEmpty() ? "—" : getPath(4));

                // 厂商信息
                {
                    QSqlQuery q(db);
                    q.exec("SELECT DISTINCT manufacturer FROM ied WHERE manufacturer IS NOT NULL AND manufacturer != ''");
                    QStringList mfgs;
                    while (q.next()) mfgs << q.value(0).toString();
                    ui->lbl_manufacturerval->setText(mfgs.isEmpty() ? "—" : mfgs.join("; "));
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase("detail_query");
    } else {
        ui->lbl_scdpathval->setText("—");
        ui->lbl_rcdpathval->setText("—");
        ui->lbl_excelpathval->setText("—");
        ui->lbl_cimepathval->setText("—");
        ui->lbl_manufacturerval->setText("—");
    }

    ui->btn_deleteproject->setEnabled(true);
    ui->btn_openproject->setEnabled(true);
}

bool ProjectManagerDialog::createProjectDir(const QString &parentDir, const QString &projectName)
{
    QDir dir(parentDir + "/" + projectName);
    if (dir.exists()) {
        QMessageBox::warning(this, "错误", "工程目录已存在:\n" + dir.absolutePath());
        return false;
    }
    if (!dir.mkpath(".")) {
        QMessageBox::warning(this, "错误", "无法创建工程目录:\n" + dir.absolutePath());
        return false;
    }
    dir.mkdir("files/scd");
    dir.mkdir("files/rcd");
    dir.mkdir("files/cime");
    dir.mkdir("files/point");
    dir.mkdir("files/alarm");
    dir.mkdir("report");
    dir.mkdir("logs");
    dir.mkdir("export");
    dir.mkdir("temp");
    return true;
}

void ProjectManagerDialog::onNewProject()
{
    // 工作模式会决定后续所需资料，因此必须在填写工程信息前显式选择。
    ProjectModeDialog modeDlg(this);
    if (modeDlg.exec() != QDialog::Accepted)
        return;
    const QString selectedMode = ProjectMode::normalize(modeDlg.mode());

    ProjectEditDialog dlg(this);
    dlg.setCreationMode(selectedMode);
    if (dlg.exec() != QDialog::Accepted)
        return;

    QString projName = dlg.projectName();
    if (projName.isEmpty()) return;

    // 选择父目录
    QString lastProjectsDir = QSettings().value("ProjectsDir",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/PointMatchProjects").toString();
    QString parentDir = QFileDialog::getExistingDirectory(this, "选择工程保存目录", lastProjectsDir);
    if (parentDir.isEmpty()) return;
    QSettings().setValue("ProjectsDir", parentDir);

    // 创建目录结构
    if (!createProjectDir(parentDir, projName))
        return;

    QString projectPath = parentDir + "/" + projName;

    // 保存工程信息到 project_info.ini
    QSettings info(projectPath + "/project_info.ini", QSettings::IniFormat);
    info.setValue("Info/name", projName);
    info.setValue("Info/stationName", dlg.stationName());
    info.setValue("Info/voltageLevel", dlg.voltageLevel());
    info.setValue("Info/description", dlg.description());
    info.setValue("Info/mode", selectedMode);
    info.setValue("Info/createTime", QDateTime::currentDateTime().toString(Qt::ISODate));

    // DBManager 只打开有效工程，因此先让 SQLite 创建数据库文件，再统一建表。
    bool databaseCreated = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "new_project");
        db.setDatabaseName(projectPath + "/project.db");
        databaseCreated = db.open();
        if (databaseCreated)
            db.close();
    }
    QSqlDatabase::removeDatabase("new_project");
    if (!databaseCreated) {
        QMessageBox::critical(this, QStringLiteral("创建失败"),
                              QStringLiteral("无法创建工程数据库。"));
        return;
    }

    // 初始化工程库并把模式作为工程元数据持久化，ini 仅作为目录级配置副本。
    if (!DBManager::instance().openProject(projectPath)) {
        QMessageBox::critical(this, QStringLiteral("创建失败"),
                              QStringLiteral("无法初始化工程数据库。"));
        return;
    }
    DBManager::instance().ensureProject(projName, dlg.stationName(), selectedMode);

    // 复制 SCD 文件到工程目录
    QString scdPath = dlg.scdFilePath();
    if (!scdPath.isEmpty()) {
        QString destDir = projectPath + "/files/scd/1";
        QDir().mkpath(destDir);
        QString destFile = destDir + "/" + QFileInfo(scdPath).fileName();
        if (QFile::copy(scdPath, destFile)) {
            // 保存到 project_file 表中
            DBManager::instance().saveProjectFile(1, "1", QFileInfo(destFile).fileName(), destFile);
        }
    }
    DBManager::instance().closeProject();

    // 记录到最近工程
    DBManager::instance().addRecentProject(projName, projectPath, dlg.stationName());

    refreshProjectList();
    for (int i = 0; i < m_projects.size(); ++i) {
        if (m_projects[i].path == projectPath) {
            ui->project_list->setCurrentRow(i);
            break;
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
    openSelectedProject(m_projects[row].path, m_projects[row].name);
}

void ProjectManagerDialog::openSelectedProject(const QString &path, const QString &name)
{
    // 只有真实打开数据库后才结束选择；失败保留当前页面以便重试。
    QSettings info(path + "/project_info.ini", QSettings::IniFormat);
    auto &db = DBManager::instance();
    if (!db.openProject(path)
        || db.ensureProject(name, info.value("Info/stationName").toString(),
                            ProjectMode::normalize(info.value("Info/mode").toString())) <= 0) {
        db.closeProject();
        QMessageBox::warning(this, QStringLiteral("打开失败"),
                             QStringLiteral("无法打开工程数据库：\n%1/project.db").arg(path));
        return;
    }
    m_selectedPath = path;
    m_selectedName = name;
    accept();
}

void ProjectManagerDialog::onBrowseProject()
{
    QString dir = QFileDialog::getExistingDirectory(this, "选择工程目录");
    if (dir.isEmpty()) return;

    QString dbPath = dir + "/project.db";
    if (!QFile::exists(dbPath)) {
        QMessageBox::warning(this, "提示", "所选目录不是有效的工程目录（未找到 project.db）");
        return;
    }

    // 尝试读取工程信息
    QSettings info(dir + "/project_info.ini", QSettings::IniFormat);
    QString name = info.value("Info/name", QDir(dir).dirName()).toString();

    openSelectedProject(dir, name);
}

void ProjectManagerDialog::onDeleteProject()
{
    int row = ui->project_list->currentRow();
    if (row < 0 || row >= m_projects.size()) return;

    const auto &p = m_projects[row];
    auto ret = QMessageBox::question(this, "确认删除",
        QString("确定要从列表中移除工程 \"%1\" 吗？\n（工程文件不会被删除）").arg(p.name),
        QMessageBox::Yes | QMessageBox::No);

    if (ret == QMessageBox::Yes) {
        DBManager::instance().removeRecentProject(p.path);
        refreshProjectList();
    }
}

void ProjectManagerDialog::onDeleteProjectFiles()
{
    int row = ui->project_list->currentRow();
    if (row < 0 || row >= m_projects.size()) return;

    const auto &p = m_projects[row];

    // 彻底删除具有不可逆后果，先加载工程名与路径供确认提示展示。
    auto ret = QMessageBox::warning(this, "确认彻底删除",
        QString("确定要彻底删除工程 \"%1\" 吗？\n"
                "该操作将从磁盘删除整个工程文件夹及其全部数据：\n%2\n\n"
                "删除后不可恢复，请谨慎操作。").arg(p.name, p.path),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (ret != QMessageBox::Yes)
        return;

    // 先删除最近工程记录，再删除文件；顺序反过来时若文件删除失败，
    // 记录已移除会将工程从列表消失，需保证要么都成功要么都失败。
    QDir dir(p.path);
    if (dir.exists()) {
        if (!dir.removeRecursively()) {
            QMessageBox::critical(this, "删除失败",
                QString("无法删除工程文件夹：\n%1\n\n请确认文件未被占用后重试。").arg(p.path));
            return;
        }
    }

    DBManager::instance().removeRecentProject(p.path);
    refreshProjectList();
}

void ProjectManagerDialog::onContextMenu(const QPoint &pos)
{
    QListWidgetItem *item = ui->project_list->itemAt(pos);
    if (!item) return;
    ui->project_list->setCurrentItem(item);

    QMenu menu(this);
    menu.setObjectName(QStringLiteral("menu_project_actions"));
    menu.ensurePolished();

    QAction *actEdit = menu.addAction(
        createThemedIcon(QStringLiteral(":/theme/projectedit.svg"), menu.palette()),
        QStringLiteral("编辑此项目"));
    actEdit->setObjectName(QStringLiteral("act_project_edit"));
    actEdit->setIconVisibleInMenu(true);
    connect(actEdit, &QAction::triggered, this, &ProjectManagerDialog::onEditProject);
    menu.addSeparator();
    QAction *actDelete = menu.addAction(
        createThemedIcon(QStringLiteral(":/theme/listremove.svg"), menu.palette()),
        QStringLiteral("从列表中移除"));
    actDelete->setObjectName(QStringLiteral("act_project_remove"));
    actDelete->setIconVisibleInMenu(true);
    connect(actDelete, &QAction::triggered, this, &ProjectManagerDialog::onDeleteProject);
    menu.addSeparator();
    QAction *actDeleteFiles = menu.addAction(
        createThemedIcon(QStringLiteral(":/theme/projectdelete.svg"), menu.palette()),
        QStringLiteral("删除此工程"));
    actDeleteFiles->setObjectName(QStringLiteral("act_project_delete"));
    actDeleteFiles->setIconVisibleInMenu(true);
    connect(actDeleteFiles, &QAction::triggered, this, &ProjectManagerDialog::onDeleteProjectFiles);
    menu.exec(ui->project_list->mapToGlobal(pos));
}

void ProjectManagerDialog::onEditProject()
{
    const int row = ui->project_list->currentRow();
    if (row < 0 || row >= m_projects.size())
        return;
    const ProjectItem &p = m_projects[row];

    ProjectEditDialog dlg(this);
    dlg.setEditMode(p.name, p.stationName, p.voltageLevel, p.description, p.mode);
    if (dlg.exec() != QDialog::Accepted)
        return;

    // 写回工程信息（名称/变电站/电压/描述/对点模式），目录与数据库不变
    QSettings info(p.path + "/project_info.ini", QSettings::IniFormat);
    info.setValue("Info/name", dlg.projectName());
    info.setValue("Info/stationName", dlg.stationName());
    info.setValue("Info/voltageLevel", dlg.voltageLevel());
    info.setValue("Info/description", dlg.description());
    info.setValue("Info/mode", dlg.mode());

    // 工程库是业务元数据的权威副本，编辑后同步更新。
    if (DBManager::instance().openProject(p.path)) {
        DBManager::instance().ensureProject(
            dlg.projectName(), dlg.stationName(), dlg.mode());
        DBManager::instance().closeProject();
    }

    // 同步最近工程记录（名称/变电站），并刷新列表
    DBManager::instance().updateRecentProject(p.path, dlg.projectName(), dlg.stationName());
    refreshProjectList();
    for (int i = 0; i < m_projects.size(); ++i) {
        if (m_projects[i].path == p.path) {
            ui->project_list->setCurrentRow(i);
            break;
        }
    }
}

void ProjectManagerDialog::onDoubleClicked(QListWidgetItem *item)
{
    Q_UNUSED(item);
    onOpenProject();
}
