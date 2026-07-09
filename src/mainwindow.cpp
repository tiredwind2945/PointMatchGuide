#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "netbridge_const.h"
#include "page_61850.h"
#include "page_importscd.h"
#include "./include/constexpr_string.h"
#include "./include/network_helper.h"
#include "powerdictmanager.h"
#include "powerpointenginepro.h"
#include "dbmanager.h"
#include "appconfig.h"
#include "projectmanager.h"
#include "usermanagerdialog.h"
#include "./delegate/flowalarmdelegate.h"
#include "cimeparser.h"
#include "rcdparser.h"
#include "xlsxparser.h"
#include "netbridge.h"
#include "scdworker.h"
#include "projectmanagerdialog.h"
#include "projecteditdialog.h"

#include <QAction>
#include <QCoreApplication>
#include <QApplication>
#include <QEvent>
#include <QFileDialog>
#include <QDateTime>
#include <QDebug>
#include <QMessageBox>
#include <QProcess>
#include <QRegularExpressionValidator>
#include <QThread>
#include <QHostAddress>
#include <QSettings>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QtGlobal>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QButtonGroup>
#include <QLineEdit>
#include <QList>
#include <QStandardItemModel>
#include <QPushButton>
#include <QSet>
#include <QProgressDialog>
#include <QSqlQuery>
#include <QSqlDatabase>
#include <QSqlError>
#include <unistd.h>


MainWindow *MainWindow::mainwindow_pointer = nullptr;
MainWindow::MainWindow(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    mainwindow_pointer = this;
    
    this->initUI();
    this->initNetbridge();
}

MainWindow::~MainWindow()
{
    delete m_page61850;
    delete ui;
}

void MainWindow::initUI()
{
    this->setWindowTitle("自动对点向导");
    this->setWindowIcon(QIcon(":/resources/appicon.svg"));
    ui->lbl_logo->setPixmap(QPixmap(":/resources/stategrid_h1_white.svg").scaled(150, 50, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    // temp hide (保留 btn_login 隐藏)
    ui->btn_login->hide();

    // 项目管理按钮
    if (ui->btn_manager) {
        ui->btn_manager->setText("项目管理");
        ui->btn_manager->show();
    }

    // ---- 工程菜单按钮（QPushButton + QMenu 模拟下拉菜单）----
    {
        auto *btnProject = new QPushButton("工程", this);
        auto *menuProject = new QMenu(btnProject);

        // 新建工程
        QAction *actNew = menuProject->addAction("新建工程");
        connect(actNew, &QAction::triggered, this, [this]() {
            slot_openProjectManager();
            // 注：slot_openProjectManager 弹出对话框，
            // 用户选择后会自动调 loadProjectContext
        });

        // 打开工程
        QAction *actOpen = menuProject->addAction("打开工程");
        connect(actOpen, &QAction::triggered, this, [this]() {
            slot_openProjectManager();
        });

        // 关闭工程
        QAction *actClose = menuProject->addAction("关闭工程");
        connect(actClose, &QAction::triggered, this, [this]() {
            closeCurrentProject();
        });

        menuProject->addSeparator();

        // 最近打开（子菜单）
        m_recentMenu = menuProject->addMenu("最近打开");
        refreshRecentProjectsMenu();

        menuProject->addSeparator();

        // 退出
        QAction *actExit = menuProject->addAction("退出");
        connect(actExit, &QAction::triggered, this, []() {
            QApplication::quit();
        });

        btnProject->setMenu(menuProject);
        btnProject->setStyleSheet("padding: 4px 12px;");

        // 插入到顶部栏（btn_manager 之前）
        auto *topLayout = this->findChild<QHBoxLayout*>("horizontalLayout");
        if (topLayout) {
            // 插入到 spacer 和 btn_manager 之间（倒数第二个位置）
            int insertIdx = qMax(0, topLayout->count() - 2);
            topLayout->insertWidget(insertIdx, btnProject);
        }
    }

    ui->stepBar->setStepCount(5);
    ui->stepBar->setStepTitles(QStringList() << "数据导入" << "静态校验" << "通道建立" << "模拟子站" << "查看报告");

    this->initPage1();
    this->initPage2();
    this->initPage3();
    this->initPage4();

    // signal-slot
    connect(ui->btn_manager, &QPushButton::clicked, this, &MainWindow::slot_openProjectManager);

    connect(ui->stepBar, &StepBar::stepClicked, this, [=](int step){
        ui->stepBar->setCurrentStep(step);
        ui->stk_main->setCurrentIndex(step - 1);

        if(step == 2)
            this->refreshDataVerifyTable();
        
        // if(step == 3) {
        //     this->slot_104_netcard_changed(ui->cmb_104_netcard->currentText());
        //     this->slot_61850_netcard_changed(ui->cmb_61850_netcard->currentText());
        // }
    });
    
    connect(ui->btn_mainpage, &QPushButton::clicked, this, [=](){
    });
}

void MainWindow::initNetbridge()
{
    if(m_client == nullptr) {
        QStringList topics = QStringList() <<  TopicRes_simu104AI_All << TopicRes_simu104AI_ParseRcd << TopicGetAllValRes << TopicParseScdRes << TopicSetDiRes;
        m_client = new netbridge_client("PointMatchGuide", QUrl(BRIDGE_URL), topics, this);
        connect(m_client, &netbridge_client::onMessageReceived, this, &MainWindow::slot_messageReceived);
    }
}

// 前向声明：从 SCD 文件名中提取电压等级
static QString detectVoltageLevelFromFileName(const QString &filePath);

void MainWindow::initPage1()
{
    connect(ui->btn_importExcel, &QPushButton::clicked, this, [=](){
        if (m_selected_SCDFile.isEmpty()) {
            QMessageBox::warning(this, "提示", "请先导入SCD文件！");
            return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString selectedFile = QFileDialog::getOpenFileName(this, tr("选择EXCEL文件"), lastDir, "EXCEL文件(*.xlsx *.XLSX *.xls *.XLS)");
        if(!QFileInfo(selectedFile).isFile()) {
            // QMessageBox::warning(this, "提示", "请选择有效的EXCEL文件！");
            ui->lbl_isimport_excel->setText("未导入EXCEL文件");
            ui->lbl_isimport_excel->setToolTip("");
            return;
        }

        // 复制文件到工程目录
        QString copiedFile = selectedFile;
        if (m_currentProjectId > 0) {
            ProjectManager &pm = ProjectManager::instance();
            ProjectInfo curProj = DBManager::instance().loadProject(m_currentProjectId);
            pm.setProjectDir(AppConfig::instance().defaultProjectsDir() + curProj.name + "/");
            pm.ensureSubDir("files/point");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_POINT,
                                    m_currentProjectId, &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_selected_ExcelFile = copiedFile;
        ui->lbl_isimport_excel->setText("当前已导入");
        ui->lbl_isimport_excel->setToolTip(copiedFile);
        QMessageBox::information(this, "提示", "EXCEL文件导入成功！");
        QFileInfo info(selectedFile);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });
    connect(ui->btn_importCIME, &QPushButton::clicked, this, [=](){
        if (m_selected_SCDFile.isEmpty()) {
            QMessageBox::warning(this, "提示", "请先导入SCD文件！");
            return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString selectedFile = QFileDialog::getOpenFileName(this, tr("选择CIME文件"), lastDir, "CIME点表(*.cime *.CIME)");
        if(!QFileInfo(selectedFile).isFile()){
            // QMessageBox::warning(this, "提示", "请选择有效的CIME文件！");
            ui->lbl_isimport_cime->setText("未导入CIME文件");
            ui->lbl_isimport_cime->setToolTip("");
            return;
        }

        // 复制文件到工程目录
        QString copiedFile = selectedFile;
        if (m_currentProjectId > 0) {
            ProjectManager &pm = ProjectManager::instance();
            ProjectInfo curProj = DBManager::instance().loadProject(m_currentProjectId);
            pm.setProjectDir(AppConfig::instance().defaultProjectsDir() + curProj.name + "/");
            pm.ensureSubDir("files/cime");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_CIME,
                                    m_currentProjectId, &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_selected_CIMEFile = copiedFile;
        ui->lbl_isimport_cime->setText("当前已导入");
        ui->lbl_isimport_cime->setToolTip(copiedFile);
        QMessageBox::information(this, "提示", "CIME文件导入成功！");
        QFileInfo info(selectedFile);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });

    connect(ui->btn_importSCD, &QPushButton::clicked, this, [=](){
        // 确定要解析的 SCD 文件路径
        QString scdFileToParse;

        if (m_currentProjectId == 0) {
            // ---- 场景1：未打开工程 → 新建工程并导入SCD ----
            ProjectEditDialog dlg(this);
            if (dlg.exec() == QDialog::Accepted) {
                ProjectInfo proj = dlg.projectInfo();
                int id = DBManager::instance().saveProject(proj);
                if (id > 0) {
                    proj.id = id;
                    loadProjectContext(proj);
                    // 如果用户在对话框中选了SCD文件，直接用它
                    scdFileToParse = dlg.scdFilePath();
                } else {
                    QMessageBox::warning(this, "错误", "保存工程失败（站名可能重复）");
                    return;
                }
            } else {
                return;
            }
        } else {
            // ---- 场景2：已打开工程 → 替换SCD并重新导入 ----
            auto ret = QMessageBox::question(this, "替换SCD",
                "将替换当前工程的SCD文件并重新导入，已有IED数据将被清除。\n是否继续？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;

            QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
            scdFileToParse = QFileDialog::getOpenFileName(this, tr("选择新的SCD文件"), lastDir, "SCD文件(*.scd *.SCD)");
            if (!QFileInfo(scdFileToParse).isFile())
                return;

            // 清除旧 IED/Point 数据（新文件稍后复制+解析）
            DBManager::instance().deleteProjectIEDs(m_currentProjectId);
            m_page61850->clearIEDTree();

            // 更新界面（保留原有的工程名不变）
            QFileInfo info(scdFileToParse);
            QSettings().setValue("LastOpenDir", info.absolutePath());
        }

        // 还没有 SCD 路径（场景1中用户没选SCD文件），弹窗选择
        if (scdFileToParse.isEmpty()) {
            QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
            scdFileToParse = QFileDialog::getOpenFileName(this, tr("选择SCD文件"), lastDir, "SCD文件(*.scd *.SCD)");
            if (!QFileInfo(scdFileToParse).isFile()) {
                ui->lbl_isimport_scd->setText("未导入SCD文件");
                ui->lbl_isimport_scd->setToolTip("");
                return;
            }
        }

        if (!ScdParser::isValidFile(scdFileToParse)) {
            QMessageBox::warning(this, "提示", "选择的文件不是规范的SCD文件！");
            return;
        }

        // 复制文件到工程目录（仅当有当前工程时）
        if (m_currentProjectId > 0) {
            ProjectManager &pm = ProjectManager::instance();
            // 设置工程目录为 <defaultProjectsDir>/<projectName>/
            ProjectInfo curProj = DBManager::instance().loadProject(m_currentProjectId);
            QString projDir = AppConfig::instance().defaultProjectsDir()
                              + curProj.name + "/";
            pm.setProjectDir(projDir);
            // 确保子目录存在
            pm.ensureSubDir("files/scd");

            QString copiedPath;
            int fileId = pm.importFile(scdFileToParse, ProjectManager::FT_SCD,
                                       m_currentProjectId, &copiedPath);
            if (fileId > 0 && !copiedPath.isEmpty()) {
                qDebug() << "SCD copied to project:" << copiedPath << "fileId:" << fileId;
                m_selected_SCDFile = copiedPath;
                scdFileToParse = copiedPath;
            } else {
                qWarning() << "Failed to copy SCD to project, using original path";
                m_selected_SCDFile = scdFileToParse;
            }
        } else {
            m_selected_SCDFile = scdFileToParse;
        }

        // 启动 SCD 解析与导入
        startScdImport(scdFileToParse);
    });

    connect(ui->btn_importRCD, &QPushButton::clicked, this, [=](){
        if (m_selected_SCDFile.isEmpty()) {
            QMessageBox::warning(this, "提示", "请先导入SCD文件！");
            return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString selectedFile = QFileDialog::getOpenFileName(this, tr("选择RCD文件"), lastDir, "RCD文件(*.rcd *.RCD)");
        if(!QFileInfo(selectedFile).isFile()){
            // QMessageBox::warning(this, "提示", "请选择有效的RCD文件！");
            ui->lbl_isimport_rcd->setText("未导入RCD文件");
            ui->lbl_isimport_rcd->setToolTip("");
            return;
        }

        if (!RcdParser::isValidFile(selectedFile)) {
            QMessageBox::warning(this, "提示", "选择的文件不是规范的RCD文件！");
            return;
        }

        // 复制文件到工程目录
        QString copiedFile = selectedFile;
        if (m_currentProjectId > 0) {
            ProjectManager &pm = ProjectManager::instance();
            ProjectInfo curProj = DBManager::instance().loadProject(m_currentProjectId);
            pm.setProjectDir(AppConfig::instance().defaultProjectsDir() + curProj.name + "/");
            pm.ensureSubDir("files/rcd");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_RCD,
                                    m_currentProjectId, &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_selected_RCDFile = copiedFile;

        // 解析 RCD 文件，将点号（IOA）回写到 Point 表
        if (m_currentProjectId > 0) {
            qDebug() << "Writing RCD IOA to Point table...";
            RcdParser rcdParser;
            if (rcdParser.parse(copiedFile)) {
                int matched = 0;
                // 遥信
                for (const YXInfo &yx : rcdParser.yxList()) {
                    if (DBManager::instance().updatePointIoa(
                            m_currentProjectId, yx.reference, yx.yxNo))
                        matched++;
                }
                // 遥测
                for (const YCInfo &yc : rcdParser.ycList()) {
                    if (DBManager::instance().updatePointIoa(
                            m_currentProjectId, yc.reference, yc.ycNo))
                        matched++;
                }
                qDebug() << "RCD IOA matched:" << matched;
            }
        }

        this->refreshSimuTable();
        ui->lbl_isimport_rcd->setText("当前已导入");
        ui->lbl_isimport_rcd->setToolTip(copiedFile);
        QMessageBox::information(this, "提示", "RCD文件导入成功！");
        QFileInfo info(selectedFile);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });

    connect(ui->btn_viewExcel, &QPushButton::clicked, this, [=](){
        if(QFileInfo(m_selected_ExcelFile).isFile()) {
            QProcess::startDetached("xdg-open", QStringList() << m_selected_ExcelFile);
        } else {
            QMessageBox::warning(this, "提示", "未选择EXCEL文件！");
        }
    });
    connect(ui->btn_viewCIME, &QPushButton::clicked, this, [=](){
        if(QFileInfo(m_selected_CIMEFile).isFile()) {
            QProcess::startDetached("xdg-open", QStringList() << m_selected_CIMEFile);
        } else {
            QMessageBox::warning(this, "提示", "未选择CIME文件！");
        }
    });
    connect(ui->btn_viewSCD, &QPushButton::clicked, this, [=](){
        if(QFileInfo(m_selected_SCDFile).isFile()) {
            QProcess::startDetached("xdg-open", QStringList() << m_selected_SCDFile);
        } else {
            QMessageBox::warning(this, "提示", "未选择SCD文件！");
        }
    });
    connect(ui->btn_viewRCD, &QPushButton::clicked, this, [=](){
        if(QFileInfo(m_selected_RCDFile).isFile()) {
            QProcess::startDetached("xdg-open", QStringList() << m_selected_RCDFile);
        } else {
            QMessageBox::warning(this, "提示", "未选择RCD文件！");
        }
    });
}

void MainWindow::initPage2()
{
    // 初始化数据校验表格
    ui->tbw_dataverify->setColumnCount(WISCOM::VAR::LBL_TABLEHEADERS_DATAVERIFY.size());
    ui->tbw_dataverify->setHorizontalHeaderLabels(WISCOM::VAR::LBL_TABLEHEADERS_DATAVERIFY);
    ui->tbw_dataverify->verticalHeader()->setVisible(false);
    ui->tbw_dataverify->setAlternatingRowColors(true);
    ui->tbw_dataverify->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_dataverify->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_dataverify->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::NoEditTriggers); // 整个表格不可编辑
    // 为告警列设置delegate
    FlowAlarmDelegate *delegate = new FlowAlarmDelegate(ui->tbw_dataverify);
    ui->tbw_dataverify->setItemDelegate(delegate);

    // signal-slot
    connect(ui->btn_dataverify, &QPushButton::clicked, this, &MainWindow::slot_dataverify);
    connect(ui->btn_exportpage2, &QPushButton::clicked, this, [=](){
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString savePath = QFileDialog::getSaveFileName(this, tr("保存校验结果"), lastDir + "/校验结果.xlsx", "Excel文件(*.xlsx)");
        if(!savePath.isEmpty()) {
            XlsxParser::exportDataTable(savePath, ui->tbw_dataverify);
            QMessageBox::information(this, "提示", "校验结果导出成功！");

            QFileInfo info(savePath);
            QSettings().setValue("LastOpenDir", info.absolutePath());
        }
    });
    connect(ui->rdo_all_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) {
            for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
                ui->tbw_dataverify->setRowHidden(row, false);
            }
        }
    });
    connect(ui->rdo_yx_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) {
            for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
                bool is_yx = ui->tbw_dataverify->item(row, 4)->text() == "遥信";
                ui->tbw_dataverify->setRowHidden(row, !is_yx);
            }
        }
    });
    connect(ui->rdo_yc_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) {
            for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
                bool is_yc = ui->tbw_dataverify->item(row, 4)->text() == "遥测";
                ui->tbw_dataverify->setRowHidden(row, !is_yc);
            }
        }
    });
}

void MainWindow::initPage3()
{
    // IP设置页面
    ui->le_104_remote_ip->setPlaceholderText("请输入IP地址");
    ui->le_104_remote_port->setPlaceholderText("请输入端口号");
    ui->le_104_ip->setPlaceholderText("请输入IP地址");
    ui->le_104_mask->setPlaceholderText("请输入子网掩码");
    ui->le_104_gateway->setPlaceholderText("请输入网关");

    // 名称输入限制：中英文、数字、下划线、括号、短横线、空格，长度适中
    QRegularExpression nameRegex("[\\u4e00-\\u9fa5A-Za-z0-9_\\- ()]{1,32}");
    QRegularExpressionValidator *nameValidator = new QRegularExpressionValidator(nameRegex, this);

    // 网卡下拉框
    QRegularExpression ipRegex(
            "^(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)$");
    QRegularExpressionValidator *ipValidator = new QRegularExpressionValidator(ipRegex, this);
    ui->le_104_ip->setValidator(ipValidator);
    ui->le_104_mask->setValidator(ipValidator);
    ui->le_104_gateway->setValidator(ipValidator);
    ui->le_104_remote_ip->setValidator(ipValidator);
    
    ui->le_61850_ip->setValidator(ipValidator);
    ui->le_61850_mask->setValidator(ipValidator);
    ui->le_61850_gateway->setValidator(ipValidator);
    ui->le_61850_remote_ip->setValidator(ipValidator);
    
    QIntValidator *portValidator = new QIntValidator(1, 65535, this);
    ui->le_104_remote_port->setValidator(portValidator);
    ui->le_61850_remote_port->setValidator(portValidator);

    // 监听输入框变化，重置样式
    auto resetStyle = [](QLineEdit* le) {
        QObject::connect(le, &QLineEdit::textChanged, [le]() {
            le->setStyleSheet("");
        });
    };
    QList<QLineEdit*> list_le = {
        ui->le_104_remote_ip, ui->le_104_remote_port, ui->le_104_ip, ui->le_104_mask, ui->le_104_gateway,
        ui->le_61850_remote_ip, ui->le_61850_remote_port, ui->le_61850_ip, ui->le_61850_mask, ui->le_61850_gateway
    };
    for(auto le : list_le) resetStyle(le);

    // 通道按钮互斥（兼容历史 objectName：btn_channelX / channelX）
    auto getChannelBtn = [this](int idx) -> QPushButton* {
        const QString n1 = QString("btn_channel%1").arg(idx);
        const QString n2 = QString("channel%1").arg(idx);
        if(auto *b = this->findChild<QPushButton*>(n1)) return b;
        return this->findChild<QPushButton*>(n2);
    };

    auto *channelGroup = new QButtonGroup(this);
    channelGroup->setExclusive(true);
    for(int i = 1; i <= 4; ++i) {
        if(auto *b = getChannelBtn(i)) {
            channelGroup->addButton(b, i - 1);
        }
    }

    // signal-slot
    connect(ui->btn_save_104_netconfig, &QPushButton::clicked, this, &MainWindow::saveNetConfig104);
    connect(ui->cmb_104_netcard, &QComboBox::currentTextChanged, this, &MainWindow::slot_104_netcard_changed);
    connect(ui->cmb_61850_netcard, &QComboBox::currentTextChanged, this, &MainWindow::slot_61850_netcard_changed);

    // add items after connect
    ui->cmb_104_netcard->addItems(WISCOM::NETWORK::getAllNetworkCards());
    ui->cmb_61850_netcard->addItems(WISCOM::NETWORK::getAllNetworkCards());

    // 选中通道高亮（用 :checked 样式即可区分）
    const QString channelBtnStyle = R"(
        QPushButton { padding: 6px 14px; border-radius: 6px; border: 1px solid #B7B7B7; }
        QPushButton:checked { background: #1976D2; color: white; border: 1px solid #1976D2; font-weight: 700; }
    )";
    for(int i = 1; i <= 4; ++i) {
        if(auto *b = this->findChild<QPushButton*>(QString("btn_channel%1").arg(i))) b->setStyleSheet(channelBtnStyle);
        if(auto *b = this->findChild<QPushButton*>(QString("channel%1").arg(i))) b->setStyleSheet(channelBtnStyle);
    }
    ui->btn_61850_channel1->setStyleSheet(channelBtnStyle);
    ui->btn_61850_channel2->setStyleSheet(channelBtnStyle);

    connect(channelGroup, &QButtonGroup::idClicked, this, [=](int id){
        this->switchChannel(id);
    });

    // 默认选中通道一并加载配置
    if(auto *b1 = getChannelBtn(1)) b1->setChecked(true);
    this->switchChannel(0);

    // 61850
    auto bg_61850 = new QButtonGroup(this);
    bg_61850->addButton(ui->btn_61850_channel1, 0);
    bg_61850->addButton(ui->btn_61850_channel2, 1);
    ui->btn_61850_channel1->setChecked(true);
    connect(bg_61850, QOverload<int>::of(&QButtonGroup::idClicked), this, &MainWindow::switchChannel_61850);
    connect(ui->btn_save_61850_netconfig, &QPushButton::clicked, this, &MainWindow::saveNetConfig61850);

    connect(ui->btn_test104, &QPushButton::clicked, this, &MainWindow::slot_test_104_connection);
    connect(ui->btn_test61850, &QPushButton::clicked, this, &MainWindow::slot_test_61850_connection);
    connect(ui->btn_set_104_net, &QPushButton::clicked, this, &MainWindow::slot_set_104_net);
    connect(ui->btn_set_61850_net, &QPushButton::clicked, this, &MainWindow::slot_set_61850_net);

    // init
    switchChannel_61850(0);
}

void MainWindow::initPage4()
{
    // 初始化Page_61850界面
     m_page61850 = new Page_61850();
     m_page61850->hide();

    // 初始化遥信表
    ui->tbw_simu_yx->setColumnCount(WISCOM::VAR::LBL_TABLEHEADERS_SIMU104.size());
    ui->tbw_simu_yx->setHorizontalHeaderLabels(WISCOM::VAR::LBL_TABLEHEADERS_SIMU104);
    ui->tbw_simu_yx->verticalHeader()->setVisible(false);
    ui->tbw_simu_yx->setAlternatingRowColors(true);
    ui->tbw_simu_yx->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_simu_yx->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_simu_yx->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_simu_yx->horizontalHeader()->setStretchLastSection(true);

    // 初始化遥测表
    ui->tbw_simu_yc->setColumnCount(WISCOM::VAR::LBL_TABLEHEADERS_SIMU104.size());
    ui->tbw_simu_yc->setHorizontalHeaderLabels(WISCOM::VAR::LBL_TABLEHEADERS_SIMU104);
    ui->tbw_simu_yc->verticalHeader()->setVisible(false);
    ui->tbw_simu_yc->setAlternatingRowColors(true);
    ui->tbw_simu_yc->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_simu_yc->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_simu_yc->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_simu_yc->horizontalHeader()->setStretchLastSection(true);

    // 初始化定时器
    m_timer = new QTimer(this);
    m_timer->setInterval(3000);
    //m_timer->start();

    // signal-slot
    connect(m_timer, &QTimer::timeout, this, [=](){
        ui->btn_getdata->click();
    });
    connect(ui->btn_getdata, &QPushButton::clicked, this, [=](){
        QFileInfo fi(m_selected_RCDFile);
        if(fi.exists() && fi.isFile()) {
            QJsonObject data;
            data["filePath"] = m_selected_RCDFile;
            // 发送104解析RCD请求到netbridge
            m_client->publish(TopicReq_simu104AI_ParseRcd, data);
        }
    });

    connect(ui->btn_61850, &QPushButton::clicked, this, [=](){
        m_page61850->show();
    });
    connect(ui->btn_simu_focusupdate, &QPushButton::clicked, this, [=](){
        ui->tbw_simu_yc->setFocus();
    });
    connect(ui->le_simu_search, &QLineEdit::textChanged, [=](const QString &text){
        // 如果搜索文本为空，则显示所有行
        if(text.isEmpty()) {
            for(int row = 0; row < ui->tbw_simu_yx->rowCount(); ++row) {
                ui->tbw_simu_yx->setRowHidden(row, false);
            }
            for(int row = 0; row < ui->tbw_simu_yc->rowCount(); ++row) {
                ui->tbw_simu_yc->setRowHidden(row, false);
            }
            return;
        }

        // 如果遥信遥测的名称列中包含搜索文本，则显示该行，否则隐藏
        for(int row = 0; row < ui->tbw_simu_yx->rowCount(); ++row) {
            bool match = ui->tbw_simu_yx->item(row, 2)->text().contains(text, Qt::CaseInsensitive);
            ui->tbw_simu_yx->setRowHidden(row, !match);
        }
        for(int row = 0; row < ui->tbw_simu_yc->rowCount(); ++row) {
            bool match = ui->tbw_simu_yc->item(row, 2)->text().contains(text, Qt::CaseInsensitive);
            ui->tbw_simu_yc->setRowHidden(row, !match);
        }
    });
}

void MainWindow::addRowYX(int row,
                        int point,
                        const QString &name,
                        qlonglong quality,
                        int value,
                        const QString &recvTime)
{
    ui->tbw_simu_yx->insertRow(row);

    QTableWidgetItem *checkItem = new QTableWidgetItem;                                                    // 起始（复选框）
    checkItem->setCheckState(Qt::Unchecked);
    ui->tbw_simu_yx->setItem(row, 0, checkItem);
    ui->tbw_simu_yx->setItem(row, 1, new QTableWidgetItem(QString::number(point)));     // 点号
    ui->tbw_simu_yx->setItem(row, 2, new QTableWidgetItem(name));                       // 通信名称
    ui->tbw_simu_yx->setItem(row, 3, new QTableWidgetItem(QString::number(quality)));   // 质量
    ui->tbw_simu_yx->setItem(row, 4, new QTableWidgetItem(value));
    ui->tbw_simu_yx->setItem(row, 5, new QTableWidgetItem(recvTime));

    // 手动模拟按钮
    // QPushButton *btn = new QPushButton("模拟");
    // btn->setProperty("row", row);
    // connect(btn, &QPushButton::clicked, this, &MainWindow::onSimuYXClicked);
    // ui->tbw_simu_yx->setCellWidget(row, 9, btn);
}

void MainWindow::addRowYC(int row,
                        int point,
                        const QString &name,
                        qlonglong quality,
                        float value,
                        const QString &recvTime)
{
    ui->tbw_simu_yc->insertRow(row);

    QTableWidgetItem *checkItem = new QTableWidgetItem;                                                 // 起始（复选框）
    checkItem->setCheckState(Qt::Unchecked);
    ui->tbw_simu_yc->setItem(row, 0, checkItem);
    ui->tbw_simu_yc->setItem(row, 1, new QTableWidgetItem(QString::number(point)));   // 点号
    ui->tbw_simu_yc->setItem(row, 2, new QTableWidgetItem(name));                     // 通信名称
    ui->tbw_simu_yc->setItem(row, 3, new QTableWidgetItem(QString::number(quality))); // 质量
    ui->tbw_simu_yc->setItem(row, 4, new QTableWidgetItem(QString::number(value)));   // 遥测值
    ui->tbw_simu_yc->setItem(row, 5, new QTableWidgetItem(recvTime));

    // 手动模拟按钮
    // QPushButton *btn = new QPushButton("模拟");
    // btn->setProperty("row", row);
    // connect(btn, &QPushButton::clicked, this, &MainWindow::onSimuYCClicked);
    // ui->tbw_simu_yc->setCellWidget(row, 9, btn);
}

void MainWindow::refreshSimuTable()
{   
    RcdParser parser;
    parser.parse(m_selected_RCDFile);

    // 清空表格
    ui->tbw_simu_yx->setRowCount(0);
    ui->tbw_simu_yc->setRowCount(0); 

    // 填充遥信表格
    auto time_now = QDateTime::currentDateTime().toString("HH:mm:ss");
    for(int i = 0; i < parser.yxList().size(); ++i) {
        const auto& yx = parser.yxList().at(i);
        this->addRowYX(i, yx.yxNo, yx.des, 0, 0, "");
    }
    ui->tbw_simu_yx->resizeColumnsToContents();

    // 填充遥测表格
    for(int i = 0; i < parser.ycList().size(); ++i) {
        const auto& yc = parser.ycList().at(i);
        this->addRowYC(i, yc.ycNo, yc.des, 0, 0, "");
    }
    ui->tbw_simu_yc->resizeColumnsToContents();
}

void MainWindow::refreshSimuTableYX(const QVariantList &ls_yx)
{
    if(ls_yx.size() - 1 == ui->tbw_simu_yx->rowCount()) {
        for(int row = 0; row < ui->tbw_simu_yx->rowCount(); ++row) {
            auto _map = ls_yx[row].toMap();
            ui->tbw_simu_yx->item(row, 2)->setToolTip(_map["ref"].toString());
            ui->tbw_simu_yx->item(row, 3)->setText(_map["quality"].toString());
            ui->tbw_simu_yx->item(row, 4)->setText(_map["value"].toString());
            ui->tbw_simu_yx->item(row, 5)->setText(_map["time"].toString());
        }
    }

    ui->tbw_simu_yx->resizeColumnToContents(3);
    ui->tbw_simu_yx->resizeColumnToContents(4);
    ui->tbw_simu_yx->resizeColumnToContents(5);
}

void MainWindow::refreshSimuTableYC(const QVariantList &ls_yc)
{
    if(ls_yc.size() - 1 == ui->tbw_simu_yc->rowCount()) {       // 多了一个合成点
        for(int row = 0; row < ui->tbw_simu_yc->rowCount(); ++row) {
            auto _map = ls_yc[row].toMap();
            ui->tbw_simu_yc->item(row, 2)->setToolTip(_map["ref"].toString());
            ui->tbw_simu_yc->item(row, 3)->setText(_map["quality"].toString());
            ui->tbw_simu_yc->item(row, 4)->setText(_map["value"].toString());
            ui->tbw_simu_yc->item(row, 5)->setText(_map["time"].toString());
        }
    }

    ui->tbw_simu_yc->resizeColumnToContents(3);
    ui->tbw_simu_yc->resizeColumnToContents(4);
    ui->tbw_simu_yc->resizeColumnToContents(5);
}

void MainWindow::refreshDataVerifyTable(){
    ui->tbw_dataverify->setRowCount(0);
    ui->lbl_dataverify_count->setText("共0个点（0遥信，0遥测）");

    this->refreshDataVerifyTableExcel();
    this->refreshDataVerifyTableCime();
    this->refreshDataVerifyTableRcd();
}

void MainWindow::refreshDataVerifyTableExcel(){
    // 判断m_selected_EcxelFile是否有效，无效则弹窗警告用户需要先导EXCEL文件
    if(!QFileInfo(m_selected_ExcelFile).isFile()) {
        qDebug() << "No valid XLSX file selected.";
        QMessageBox::warning(this, "警告", "请先导入有效的EXCEL文件！");
        return;
    }

    XlsxParser xlsx_parser;
    auto ls_yx = xlsx_parser.getYXPoints(m_selected_ExcelFile);
    auto ls_yc = xlsx_parser.getYCPoints(m_selected_ExcelFile);

    int main_yx_count = ls_yx.count();
    int main_yc_count = ls_yc.count();
    if(main_yx_count != 0 || main_yc_count != 0) {
        ui->lbl_dataverify_count->setText(QString("共%1个点（%2遥信，%3遥测）").arg(main_yx_count + main_yc_count).arg(main_yx_count).arg(main_yc_count));
        ui->tbw_dataverify->setRowCount(main_yx_count + main_yc_count);

        int row = 0;
        for(int i = 0; i < ls_yx.size(); ++i) {
            const auto &yx = ls_yx.at(i);
            ui->tbw_dataverify->setItem(row, 0, new QTableWidgetItem(QString::number(yx.id)));
            ui->tbw_dataverify->setItem(row, 1, new QTableWidgetItem(yx.name + yx.desc));
            ui->tbw_dataverify->setItem(row, 4, new QTableWidgetItem("遥信")); 
            row++;
        }
        for(int i = 0; i < ls_yc.size(); ++i) {
            const auto &yc = ls_yc.at(i);
            ui->tbw_dataverify->setItem(row, 0, new QTableWidgetItem(QString::number(yc.id)));
            ui->tbw_dataverify->setItem(row, 1, new QTableWidgetItem(yc.name + yc.desc));
            ui->tbw_dataverify->setItem(row, 4, new QTableWidgetItem("遥测"));
            row++;
        }
        ui->tbw_dataverify->resizeColumnsToContents();
    }
    
    // 测试用
    // auto delegate = dynamic_cast<FlowAlarmDelegate*>(ui->tbw_dataverify->itemDelegate());
    // if(delegate) {
    //     delegate->addAlarmRow(2);
    //     delegate->addAlarmRow(3);
    //     delegate->addAlarmRow(4);
    // }
}

void MainWindow::refreshDataVerifyTableRcd(){
    if(ui->tbw_dataverify->rowCount() == 0) {
        qDebug() << "Data verify table is empty, cannot refresh with RCD data.";
        return;
    }

    // 判断m_selected_RCDFile是否有效，无效则弹窗警告用户需要先导入RCD文件
    if(!QFileInfo(m_selected_RCDFile).isFile()) {
        qDebug() << "No valid RCD file selected.";
        QMessageBox::warning(this, "警告", "请先导入有效的RCD文件！");
        return;
    }

    // 填充数据验证表格
    int rcd_yx_count = 0, rcd_yc_count = 0;
    RcdParser rcd_parser;
    if(rcd_parser.parse(m_selected_RCDFile)) {
        auto ls_yx = rcd_parser.yxList();
        auto ls_yc = rcd_parser.ycList();
        rcd_yx_count = ls_yx.size();
        rcd_yc_count = ls_yc.size();

        if(rcd_yx_count + rcd_yc_count != ui->tbw_dataverify->rowCount()) {
            qDebug() << "Data count mismatch between CIME and RCD files.";
            QMessageBox::warning(this, "数据校验", "XLSX文件和RCD文件中的点数量不匹配，请检查文件内容！");
            return;
        }

        int row = 0;
        for(int i = 0; i < rcd_yx_count; i++){
            const auto &yx = rcd_parser.yxList().at(i);
            ui->tbw_dataverify->setItem(row, 2, new QTableWidgetItem(QString::number(yx.yxNo)));     // RCD点号
            ui->tbw_dataverify->item(row, 2)->setData(Qt::UserRole, yx.mergedReferences);
            ui->tbw_dataverify->setItem(row, 3, new QTableWidgetItem(yx.des));                       // RCD点名称
            ui->tbw_dataverify->item(row, 3)->setToolTip(yx.reference);
            row++;
        }
        for(int i = 0; i < rcd_yc_count; i++){
            const auto &yc = rcd_parser.ycList().at(i);
            ui->tbw_dataverify->setItem(row, 2, new QTableWidgetItem(QString::number(yc.ycNo)));     // RCD点号
            ui->tbw_dataverify->item(row, 2)->setData(Qt::UserRole, yc.mergedReferences);
            ui->tbw_dataverify->setItem(row, 3, new QTableWidgetItem(yc.des));                       // RCD点名称
            ui->tbw_dataverify->item(row, 3)->setToolTip(yc.reference);
            row++;
        }
        ui->tbw_dataverify->resizeColumnsToContents();
    }
}

void MainWindow::refreshDataVerifyTableCime(){
    if(ui->tbw_dataverify->rowCount() == 0) {
        qDebug() << "Data verify table is empty, cannot refresh with CIME data.";
        return;
    }

    // 判断m_selected_CIMEFile是否有效，无效则弹窗警告用户需要先导入CIME文件
    if(!QFileInfo(m_selected_CIMEFile).isFile()) {
        qDebug() << "No valid CIME file selected.";
        QMessageBox::warning(this, "警告", "请先导入有效的CIME文件！");
        return;
    }

    // 填充数据验证表格
    CIMEParser cime_parser;
    if(cime_parser.parseFile(m_selected_CIMEFile)) {
        auto sub_data = cime_parser.substations();
        if(sub_data.isEmpty()) {
            qDebug() << "No substation data found in CIME file.";
            return;
        }

        auto s = sub_data.first();
        auto ls_yx = s.yxPoints;
        auto ls_yc = s.ycPoints;
        int cime_yx_count = ls_yx.size();
        int cime_yc_count = ls_yc.size();

        if(cime_yx_count + cime_yc_count != ui->tbw_dataverify->rowCount()) {
            qDebug() << "Data count mismatch between EXCEL and CIME files.";
            QMessageBox::warning(this, "数据校验", "XLSX文件和CIME文件中的点数量不匹配，请检查文件内容！");
            return;
        }

        int row = 0;
        for(int i = 0; i < cime_yx_count; ++i) { 
            const auto &yx = ls_yx.at(i);
            ui->tbw_dataverify->setItem(row, 2, new QTableWidgetItem(yx.mRID));     // CIME点号
            ui->tbw_dataverify->setItem(row, 3, new QTableWidgetItem(yx.name));     // CIME点名称
            row++;
        }
        for(int i = 0; i < cime_yc_count; ++i) { 
            const auto &yc = ls_yc.at(i);
            ui->tbw_dataverify->setItem(row, 2, new QTableWidgetItem(yc.mRID));     // CIME点号
            ui->tbw_dataverify->setItem(row, 3, new QTableWidgetItem(yc.name));     // CIME点名称
            row++;
        }
        ui->tbw_dataverify->resizeColumnsToContents();
    }
}

void MainWindow::onSimuYXClicked()
{
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;

    // 通过 netbridge 发布遥信模拟数据
    int row = btn->property("row").toInt();
    QVariantMap map;
    map["ref"] = ui->tbw_simu_yx->item(row, 2)->toolTip();
    map["nodeType"] = "遥信";
    map["value"] = ui->tbw_simu_yx->item(row, 8)->text().toInt();

    auto json = QJsonDocument::fromVariant(map);
    m_client->publish(TopicReq_simu104AI_Status, "json", json.toJson());
}

void MainWindow::onSimuYCClicked()
{
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;

    // 通过 netbridge 发布遥测模拟数据
    int row = btn->property("row").toInt();
    QVariantMap map;
    map["ref"] = ui->tbw_simu_yc->item(row, 2)->toolTip();
    map["nodeType"] = "遥测";
    map["value"] = ui->tbw_simu_yc->item(row, 8)->text();
    auto json = QJsonDocument::fromVariant(map);
    m_client->publish(TopicReq_simu104AI_Analog, "json", json.toJson());
}

void MainWindow::slot_104_netcard_changed(const QString &netcard)
{
    WISCOM::NETWORK::NetcardInfo info = WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (info.valid) {
        ui->le_104_ip->setText(info.ip);
        ui->le_104_mask->setText(info.netmask);
        ui->le_104_gateway->setText(info.gateway);
    } else {
        ui->le_104_ip->clear();
        ui->le_104_mask->clear();
        ui->le_104_gateway->clear();
    }
}

void MainWindow::slot_61850_netcard_changed(const QString &netcard)
{
    WISCOM::NETWORK::NetcardInfo info = WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (info.valid) {
        ui->le_61850_ip->setText(info.ip);
        ui->le_61850_mask->setText(info.netmask);
        ui->le_61850_gateway->setText(info.gateway);
    } else {
        ui->le_61850_ip->clear();
        ui->le_61850_mask->clear();
        ui->le_61850_gateway->clear();
    }
}

void MainWindow::slot_messageReceived(MessageNano msgna)
{
    QJsonDocument jsonDocument = QJsonDocument::fromJson(msgna.msg.data.toLocal8Bit().data());
    if(jsonDocument.isNull()){
       qDebug()<<"cart parse json object";
       return;
    }
    if(m_client == nullptr){
       qDebug()<<"m_client is nullptr";
       return;
    }
    
    if(msgna.topic == TopicRes_simu104AI_ParseRcd) {         // 发送104解析RCD请求到netbridge
        m_client->publish(TopicReq_simu104AI_All, QJsonObject());
    }
    else if(msgna.topic == TopicRes_simu104AI_All) {         // 获取netbridge中所有模拟点数据
        auto all_map = jsonDocument.object().toVariantMap();
        auto _data = all_map["data"].toMap();
        auto ls_analog = _data["analog"].toList();
        auto ls_status = _data["status"].toList();
        // 104模拟界面刷新数据
        this->refreshSimuTableYX(ls_status);
        this->refreshSimuTableYC(ls_analog);
    }
    else if(msgna.topic == TopicParseScdRes) {
        // m_client->publish(TopicGetAllRef, QJsonObject());
        qDebug() << "------------------------SCD parse success, start netbridge service ------------------------";
        m_client->publish(TopicStart, QJsonObject());
    }
    else if(msgna.topic == TopicGetAllValRes) {
        qDebug() << "------------------------Received values from netbridge, refresh 61850 page------------------------";
        auto all_map = jsonDocument.object().toVariantMap();
        auto _data = all_map["data"].toList();
        m_page61850->updateSimuDataByRef(_data);
    }
    // 61850遥信遥测上送返回值
    else if(msgna.topic == TopicSetDiRes) { // 错误码200成功，400失败
        auto status = jsonDocument.object().value("code").toInt();
        if(status == 200) {
            qDebug() << "遥信模拟成功！";

            // QMessageBox::information(this, "提示", "遥信模拟成功！");
        } else if(status == 400) {
            qDebug() << "遥信模拟失败！";
            
            // QMessageBox::warning(this, "提示", "遥信模拟失败！");
        }
    }
    else if(msgna.topic == TopicSetAiRes) {
        auto status = jsonDocument.object().value("code").toInt();
        if(status == 200) {
            qDebug() << "遥测模拟成功！";
            // QMessageBox::information(this, "提示", "遥测模拟成功！");
        } else if(status == 400) {
            qDebug() << "遥测模拟失败！";
            // QMessageBox::warning(this, "提示", "遥测模拟失败！"); 
        }
    }
}

void MainWindow::saveNetConfig104()
{
    // 1. 合法性校验 (只校验远动连接信息)
    bool allValid = true;
    auto validate = [&](QLineEdit* le) {
        if (!le->hasAcceptableInput() || le->text().trimmed().isEmpty()) {
            le->setStyleSheet("border: 1px solid red;");
            allValid = false;
        } else {
            le->setStyleSheet("");
        }
    };

    validate(ui->le_104_remote_ip);
    validate(ui->le_104_remote_port);

    if (!allValid) {
        QMessageBox::warning(this, "错误", "104 远动连接信息不合法，请检查标红字段！");
        return;
    }

    // 2. 继续走 JSON 保存逻辑
    QString err;
    QJsonObject root = this->readIpConfigFile104(&err);
    if(!err.isEmpty()) {
        QMessageBox::warning(this, "错误", QString("读取配置文件失败：%1").arg(err));
        return;
    }

    // channels 数组
    QJsonArray channels = root.value("channels").toArray();
    while(channels.size() < 4) {
        channels.append(QJsonObject());
    }

    channels[m_currentChannelIndex] = this->uiToChannelJson();
    root["channels"] = channels;
    root["lastChannel"] = m_currentChannelIndex;
    root["version"] = 1;

    if(!this->writeIpConfigFile104(root, &err)) {
        QMessageBox::warning(this, "错误", QString("保存配置文件失败：%1").arg(err));
        return;
    }
    QMessageBox::information(this, "提示", "104 网络配置已保存。");
}

void MainWindow::saveNetConfig61850()
{
    // 1. 合法性校验 (只校验远动连接信息)
    bool allValid = true;
    auto validate = [&](QLineEdit* le) {
        if (!le->hasAcceptableInput() || le->text().trimmed().isEmpty()) {
            le->setStyleSheet("border: 1px solid red;");
            allValid = false;
        } else {
            le->setStyleSheet("");
        }
    };

    validate(ui->le_61850_remote_ip);
    validate(ui->le_61850_remote_port);

    if (!allValid) {
        QMessageBox::warning(this, "错误", "61850 远动连接信息不合法，请检查标红字段！");
        return;
    }

    const QString remoteIp   = ui->le_61850_remote_ip->text().trimmed();
    const QString remotePort = ui->le_61850_remote_port->text().trimmed();
    const QString netcard    = ui->cmb_61850_netcard->currentText().trimmed();

    // 2. 保存逻辑
    QString err;
    QJsonObject root = this->readIpConfigFile61850(&err);
    if(!err.isEmpty()) {
        QMessageBox::warning(this, "错误", QString("读取配置文件失败：%1").arg(err));
        return;
    }

    // 61850 channels
    QJsonArray channels_61850 = root.value("channels_61850").toArray();
    while(channels_61850.size() < 2) {
        channels_61850.append(QJsonObject());
    }
    QJsonObject remote;
    remote["ip"] = remoteIp;
    remote["port"] = remotePort;

    QJsonObject local;
    local["netcard"] = netcard;

    QJsonObject channel;
    channel["remote"] = remote;
    channel["local"] = local;
    channels_61850[m_current61850ChannelIndex] = channel;
    root["channels_61850"] = channels_61850;
    root["lastChannel"] = m_current61850ChannelIndex;
    root["version"] = 1;

    if(!this->writeIpConfigFile61850(root, &err)) {
        QMessageBox::warning(this, "错误", QString("保存配置文件失败：%1").arg(err));
        return;
    }
    QMessageBox::information(this, "提示", "61850 远动配置已保存。");
}

QString MainWindow::ipConfigFilePath104() const
{
    const QString appDir = QCoreApplication::applicationDirPath();
    QDir dir(appDir);
    QString etcDir = QDir::cleanPath(dir.filePath("../../etc"));
    return QDir(etcDir).filePath("pointmatch-104-config.json");
}

QString MainWindow::ipConfigFilePath61850() const
{
    const QString appDir = QCoreApplication::applicationDirPath();
    QDir dir(appDir);
    QString etcDir = QDir::cleanPath(dir.filePath("../../etc"));
    return QDir(etcDir).filePath("pointmatch-61850-config.json");
}

QJsonObject MainWindow::readIpConfigFile104(QString *errorOut) const
{
    if(errorOut) *errorOut = "";

    QFile f(this->ipConfigFilePath104());
    if(!f.exists()) {
        QJsonObject root;
        root["version"] = 1;
        QJsonArray channels;
        for(int i = 0; i < 4; ++i) {
            QJsonObject remote;
            remote["ip"] = "";
            remote["port"] = "2404";

            QJsonObject local;
            local["netcard"] = "";

            QJsonObject channel;
            channel["remote"] = remote;
            channel["local"] = local;
            channels.append(channel);
        }
        root["channels"] = channels;
        root["lastChannel"] = 0;
        return root;
    }

    if(!f.open(QIODevice::ReadOnly)) {
        if(errorOut) *errorOut = f.errorString();
        return QJsonObject();
    }

    const QByteArray data = f.readAll();
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if(pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if(errorOut) *errorOut = pe.errorString();
        return QJsonObject();
    }
    return doc.object();
}

QJsonObject MainWindow::readIpConfigFile61850(QString *errorOut) const
{
    if(errorOut) *errorOut = "";

    QFile f(this->ipConfigFilePath61850());
    if(!f.exists()) {
        QJsonObject root;
        root["version"] = 1;
        QJsonArray channels;
        for(int i = 0; i < 2; ++i) {
            QJsonObject remote;
            remote["ip"] = "";
            remote["port"] = "102";

            QJsonObject local;
            local["netcard"] = "";

            QJsonObject channel;
            channel["remote"] = remote;
            channel["local"] = local;
            channels.append(channel);
        }
        root["channels_61850"] = channels;
        root["lastChannel"] = 0;
        return root;
    }

    if(!f.open(QIODevice::ReadOnly)) {
        if(errorOut) *errorOut = f.errorString();
        return QJsonObject();
    }

    const QByteArray data = f.readAll();
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if(pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if(errorOut) *errorOut = pe.errorString();
        return QJsonObject();
    }
    return doc.object();
}

bool MainWindow::writeIpConfigFile104(const QJsonObject &root, QString *errorOut) const
{
    if(errorOut) *errorOut = "";
    const QString cfgPath = this->ipConfigFilePath104();
    QDir etcDir(QFileInfo(cfgPath).absolutePath());
    if(!etcDir.exists() && !etcDir.mkpath(".")) {
        if(errorOut) *errorOut = "无法创建 etc 目录";
        return false;
    }
    QFile f(cfgPath);
    if(!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if(errorOut) *errorOut = f.errorString();
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
    return true;
}

bool MainWindow::writeIpConfigFile61850(const QJsonObject &root, QString *errorOut) const
{
    if(errorOut) *errorOut = "";
    const QString cfgPath = this->ipConfigFilePath61850();
    QDir etcDir(QFileInfo(cfgPath).absolutePath());
    if(!etcDir.exists() && !etcDir.mkpath(".")) {
        if(errorOut) *errorOut = "无法创建 etc 目录";
        return false;
    }
    QFile f(cfgPath);
    if(!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if(errorOut) *errorOut = f.errorString();
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
    return true;
}

QJsonObject MainWindow::uiToChannelJson() const
{
    QJsonObject remote;
    remote["ip"] = ui->le_104_remote_ip->text().trimmed();
    remote["port"] = ui->le_104_remote_port->text().trimmed();

    QJsonObject local;
    local["netcard"] = ui->cmb_104_netcard->currentText().trimmed();

    QJsonObject channel;
    channel["remote"] = remote;
    channel["local"] = local;
    return channel;
}

void MainWindow::channelJsonToUi(const QJsonObject &channelObj)
{
    const QJsonObject remote = channelObj.value("remote").toObject();
    const QJsonObject local = channelObj.value("local").toObject();

    const QString remoteIp = remote.value("ip").toString();
    const QString remotePort = remote.value("port").toString("2404");

    ui->le_104_remote_ip->setText(remoteIp);
    ui->le_104_remote_port->setText(remotePort);

    const QString netcard = local.value("netcard").toString();
    QStringList cards = WISCOM::NETWORK::getAllNetworkCards();
    if(!netcard.isEmpty()) {
        const int idx = ui->cmb_104_netcard->findText(netcard);
        if(idx >= 0) {
            ui->cmb_104_netcard->setCurrentIndex(idx);
            this->slot_104_netcard_changed(ui->cmb_104_netcard->currentText());
        } else if(!cards.isEmpty()) {
            ui->cmb_104_netcard->setCurrentIndex(0);
            this->slot_104_netcard_changed(ui->cmb_104_netcard->currentText());
        }
    } else {
        if(!cards.isEmpty()) {
            ui->cmb_104_netcard->setCurrentIndex(0);
            this->slot_104_netcard_changed(ui->cmb_104_netcard->currentText());
        }
    }
}

void MainWindow::switchChannel(int channelIndex)
{
    if(channelIndex < 0 || channelIndex > 3) return;
    m_currentChannelIndex = channelIndex;

    QString err;
    QJsonObject root = this->readIpConfigFile104(&err);
    if(!err.isEmpty()) {
        // 读取失败不阻断切换，只提示
        QMessageBox::warning(this, "错误", QString("读取配置文件失败：%1").arg(err));
        return;
    }

    QJsonArray channels = root.value("channels").toArray();
    while(channels.size() < 4) {
        channels.append(QJsonObject());
    }

    const QJsonObject channelObj = channels[channelIndex].toObject();
    this->channelJsonToUi(channelObj);
    ui->btn_test104->setToolTip(QString("测试通道%1的104连接").arg(m_currentChannelIndex + 1));
}

void MainWindow::switchChannel_61850(int channelIndex)
{
    if(channelIndex < 0 || channelIndex > 1) return;
    m_current61850ChannelIndex = channelIndex;

    QString err;
    QJsonObject root = this->readIpConfigFile61850(&err);
    if(!err.isEmpty()) {
        QMessageBox::warning(this, "错误", QString("读取配置文件失败：%1").arg(err));
        return;
    }

    QJsonArray channels = root.value("channels_61850").toArray();
    while(channels.size() < 2) {
        channels.append(QJsonObject());
    }

    const QJsonObject channelObj = channels[channelIndex].toObject();
    const QJsonObject local = channelObj.value("local").toObject();
    const QString savedNetcard = local.value("netcard").toString();

    QStringList cards = WISCOM::NETWORK::getAllNetworkCards();
    if(!savedNetcard.isEmpty()) {
        const int idx = ui->cmb_61850_netcard->findText(savedNetcard);
        if(idx >= 0) {
            ui->cmb_61850_netcard->setCurrentIndex(idx);
            this->slot_61850_netcard_changed(ui->cmb_61850_netcard->currentText());
        } else if(!cards.isEmpty()) {
            int def = cards.size() >= 2 ? 1 : 0;
            ui->cmb_61850_netcard->setCurrentIndex(def);
            this->slot_61850_netcard_changed(ui->cmb_61850_netcard->currentText());
        }
    } else {
        if(!cards.isEmpty()) {
            int def = cards.size() >= 2 ? 1 : 0;
            ui->cmb_61850_netcard->setCurrentIndex(def);
            this->slot_61850_netcard_changed(ui->cmb_61850_netcard->currentText());
        }
    }

    const QJsonObject remote = channelObj.value("remote").toObject();
    const QString remote_ip = remote.value("ip").toString();
    const QString port = remote.value("port").toString("102");
    
    ui->le_61850_remote_ip->setText(remote_ip);
    ui->le_61850_remote_port->setText(port);
    ui->btn_test61850->setToolTip(QString("测试通道%1的61850连接").arg(m_current61850ChannelIndex + 1));
}

void MainWindow::slot_dataverify(){
    // 首先清空之前的校验结果和备注，并把背景色恢复默认
    for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem(""));  // 校验结果
        ui->tbw_dataverify->setItem(row, 8, new QTableWidgetItem(""));  // 备注
        for(int col = 0; col < ui->tbw_dataverify->columnCount(); ++col) {
            ui->tbw_dataverify->item(row, col)->setBackground(Qt::white);
        }
    }

    // 判断要导入的四个文件是否为空，如果有任意一个文件为空，则弹窗提示用户需要先导入
    if(!QFileInfo(m_selected_ExcelFile).isFile() ||
       !QFileInfo(m_selected_CIMEFile).isFile() ||
       !QFileInfo(m_selected_SCDFile).isFile() ||
       !QFileInfo(m_selected_RCDFile).isFile()) {
        QMessageBox::warning(this, "警告", "请先导入EXCEL、CIME、SCD和RCD文件！");
        return;
    }

    // 获取scd中的所有reference
    QSet<QString> scd_refs = m_page61850->getScdReferences();
    // 获取delegate指针，用于后续设置单元格背景色
    auto delegate = dynamic_cast<FlowAlarmDelegate*>(ui->tbw_dataverify->itemDelegate());

    // 遍历表格进行对比校验
    PowerDictManager::instance().load("./dict");
    PowerPointEnginePro::init();
    for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        // 1. 首先比对表格中的点号，以远动点号为基准，如果RCD点号或者CIME点号与其不匹配，则把校验结果那一列填充成"不匹配"，备注那一列填充成"点号不匹配"，整行背景设置为红色
        QString main_point = ui->tbw_dataverify->item(row, 0)->text();
        QString cime_point = ui->tbw_dataverify->item(row, 2)->text();
        QString rcd_point = ui->tbw_dataverify->item(row, 4)->text();
        if(main_point != rcd_point || main_point != cime_point) {
            ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem("不匹配"));
            ui->tbw_dataverify->setItem(row, 8, new QTableWidgetItem("点号不匹配"));
            delegate->addAlarmRow(row);
            continue;
        }

        // 2. 然后对比表格中的名称，以远动名称为基准，如果RCD点名称或者CIME名称与其没有百分之80以上的相似度（模糊匹配），则把校验结果那一列填充成"不匹配"，备注那一列填充成"名称不匹配"，整行背景设置为红色
        QString main_name = ui->tbw_dataverify->item(row, 1)->text();
        QString cime_name = ui->tbw_dataverify->item(row, 3)->text();
        QString rcd_name = ui->tbw_dataverify->item(row, 5)->text();

        auto results = PowerPointEnginePro::autoMatch(QStringList() << main_name, QStringList() << cime_name);
        if(results.size() == 0) {
            ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem("不匹配"));
            ui->tbw_dataverify->setItem(row, 8, new QTableWidgetItem("名称不匹配"));
            delegate->addAlarmRow(row);
            continue;
        }

        results = PowerPointEnginePro::autoMatch(QStringList() << main_name, QStringList() << rcd_name);
        if(results.size() == 0) {
            ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem("不匹配"));
            ui->tbw_dataverify->setItem(row, 8, new QTableWidgetItem("名称不匹配"));
            delegate->addAlarmRow(row);
            continue;
        }

        // 3. 判断rcd中的reference是否包含在scd内，不包含则把校验结果那一列填充成"不匹配"，备注那一列填充成"名称不匹配"，整行背景设置为红色
        QString rcd_ref = ui->tbw_dataverify->item(row, 3)->toolTip();
        if(!scd_refs.contains(rcd_ref)) {
            ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem("不匹配"));
            ui->tbw_dataverify->setItem(row, 8, new QTableWidgetItem("RCD reference未在SCD中找到"));
            delegate->addAlarmRow(row);
            continue;
        }

        // 4. 判断rcd中的reference是否包含合并计算量的reference，如果合并计算量的reference不在scd中，则把校验结果那一列填充成"不匹配"，备注那一列填充成"合并计算量未在SCD中找到"，整行背景设置为红色
        QStringList merged_refs = ui->tbw_dataverify->item(row, 2)->data(Qt::UserRole).toStringList();
        for(const QString &ref : merged_refs) {
            if(!scd_refs.contains(ref)) {
                ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem("不匹配"));
                ui->tbw_dataverify->setItem(row, 8, new QTableWidgetItem("合并计算量未在SCD中找到"));
                delegate->addAlarmRow(row);
                break;
            }
        }

        // 最后把校验结果那一列填充成匹配
        ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem("匹配"));
    }
}

void MainWindow::slot_test_104_connection()
{
    QString remoteIp = ui->le_104_remote_ip->text().trimmed();
    int remotePort = ui->le_104_remote_port->text().trimmed().toInt();

    if (remoteIp.isEmpty() || remotePort <= 0) {
        QMessageBox::warning(this, "测试连接", "请输入有效的远动IP地址和端口号！");
        return;
    }

    QTcpSocket *socket = new QTcpSocket(this);
    socket->connectToHost(remoteIp, remotePort);

    // 设置超时处理
    if (socket->waitForConnected(3000)) {
        QMessageBox::information(this, "测试连接", QString("104连接测试成功！\n目标地址: %1:%2").arg(remoteIp).arg(remotePort));
        socket->disconnectFromHost();
    } else {
        QMessageBox::critical(this, "测试连接", QString("104连接测试失败！\n原因: %1").arg(socket->errorString()));
    }
    socket->deleteLater();
}

void MainWindow::slot_test_61850_connection()
{
    QString remoteIp = ui->le_61850_remote_ip->text().trimmed();
    int remotePort = ui->le_61850_remote_port->text().trimmed().toInt();

    if (remoteIp.isEmpty() || remotePort <= 0) {
        QMessageBox::warning(this, "测试连接", "请输入有效的远动IP地址和端口号！");
        return;
    }

    QTcpSocket *socket = new QTcpSocket(this);
    socket->connectToHost(remoteIp, remotePort);

    // 设置超时处理
    if (socket->waitForConnected(3000)) {
        QMessageBox::information(this, "测试连接", QString("61850连接测试成功！\n目标地址: %1:%2").arg(remoteIp).arg(remotePort));
        socket->disconnectFromHost();
    } else {
        QMessageBox::critical(this, "测试连接", QString("61850连接测试失败！\n原因: %1").arg(socket->errorString()));
    }
    socket->deleteLater();
}

void MainWindow::slot_set_104_net()
{
    QString netcard = ui->cmb_104_netcard->currentText();
    QString ip = ui->le_104_ip->text().trimmed();
    QString mask = ui->le_104_mask->text().trimmed();
    QString gateway = ui->le_104_gateway->text().trimmed();

    if (netcard.isEmpty()) {
        QMessageBox::warning(this, "设置网络", "请选择要设置的网卡！");
        return;
    }
    if (ip.isEmpty() || !ui->le_104_ip->hasAcceptableInput()) {
        ui->le_104_ip->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "设置网络", "IP地址不合法！");
        return;
    }
    if (mask.isEmpty() || !ui->le_104_mask->hasAcceptableInput()) {
        ui->le_104_mask->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "设置网络", "子网掩码不合法！");
        return;
    }
    if (!gateway.isEmpty() && !ui->le_104_gateway->hasAcceptableInput()) {
        ui->le_104_gateway->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "设置网络", "网关地址不合法！");
        return;
    }

    QString msg = QString("确定要设置网卡 %1 的网络信息吗？\n\nIP地址: %2\n子网掩码: %3").arg(netcard).arg(ip).arg(mask);
    if (!gateway.isEmpty()) {
        msg += "\n网关: " + gateway;
    }

    if (QMessageBox::question(this, "设置网络", msg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();
    bool success = false;
    QString errorMsg;
    if (geteuid() != 0) {
        QMessageBox::warning(this, "权限不足", "当前用户没有管理员权限，无法设置网络！");
        return;
    }
    if (os.id == "kylin" || os.id == "kylin-v10") {
        success = WISCOM::NETWORK::setNetConfig_Kylin(netcard, {ip}, mask, gateway, &errorMsg);
    } else {
        success = WISCOM::NETWORK::setNetConfig_Linx(netcard, {ip}, mask, gateway);
    }

    if (success) {
        QMessageBox::information(this, "设置网络", "网络设置成功！");
        this->slot_104_netcard_changed(netcard);
    } else {
        QMessageBox::critical(this, "设置网络", "网络设置失败！" + (errorMsg.isEmpty() ? "" : ("\n原因: " + errorMsg)));
    }
}

void MainWindow::slot_set_61850_net()
{
    QString netcard = ui->cmb_61850_netcard->currentText();
    QString ip = ui->le_61850_ip->text().trimmed();
    QString mask = ui->le_61850_mask->text().trimmed();
    QString gateway = ui->le_61850_gateway->text().trimmed();

    if (netcard.isEmpty()) {
        QMessageBox::warning(this, "设置网络", "请选择要设置的网卡！");
        return;
    }
    if (ip.isEmpty() || !ui->le_61850_ip->hasAcceptableInput()) {
        ui->le_61850_ip->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "设置网络", "IP地址不合法！");
        return;
    }
    if (mask.isEmpty() || !ui->le_61850_mask->hasAcceptableInput()) {
        ui->le_61850_mask->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "设置网络", "子网掩码不合法！");
        return;
    }
    if (!gateway.isEmpty() && !ui->le_61850_gateway->hasAcceptableInput()) {
        ui->le_61850_gateway->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "设置网络", "网关地址不合法！");
        return;
    }

    QString msg = QString("确定要设置网卡 %1 的网络信息吗？\n\nIP地址: %2\n子网掩码: %3").arg(netcard).arg(ip).arg(mask);
    if (!gateway.isEmpty()) {
        msg += "\n网关: " + gateway;
    }

    if (QMessageBox::question(this, "设置网络", msg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();
    bool success = false;
    QString errorMsg;
    if (geteuid() != 0) {
        QMessageBox::warning(this, "权限不足", "当前用户没有管理员权限，无法设置网络！");
        return;
    }
    if (os.id == "kylin" || os.id == "kylin-v10") {
        success = WISCOM::NETWORK::setNetConfig_Kylin(netcard, {ip}, mask, gateway, &errorMsg);
    } else {
        success = WISCOM::NETWORK::setNetConfig_Linx(netcard, {ip}, mask, gateway);
    }

    if (success) {
        QMessageBox::information(this, "设置网络", "网络设置成功！");
        this->slot_61850_netcard_changed(netcard);
    } else {
        QMessageBox::critical(this, "设置网络", "网络设置失败！" + (errorMsg.isEmpty() ? "" : ("\n原因: " + errorMsg)));
    }
}

void MainWindow::slot_openUserManager()
{
    UserManagerDialog dlg(this);
    dlg.exec();
}

void MainWindow::slot_openProjectManager()
{
    ProjectManagerDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        int id = dlg.selectedProjectId();
        if (id > 0) {
            loadProjectContext(dlg.selectedProject());
            // 记录最近工程
            ProjectInfo proj = dlg.selectedProject();
            QString projDir = AppConfig::instance().defaultProjectsDir() + proj.name;
            AppConfig::instance().pushRecentProject(projDir);
            refreshRecentProjectsMenu();
        }
    }
}

void MainWindow::closeCurrentProject()
{
    if (m_currentProjectId == 0) {
        qDebug() << "No project to close.";
        return;
    }
    qDebug() << "Closing project:" << m_currentProjectId;
    m_currentProjectId = 0;
    m_selected_SCDFile.clear();
    m_selected_RCDFile.clear();
    m_selected_CIMEFile.clear();
    m_selected_ExcelFile.clear();

    // 清空 61850 页面
    if (m_page61850)
        m_page61850->clearIEDTree();

    // 重置窗口标题
    this->setWindowTitle("自动对点向导");

    // 重置导入状态标签
    ui->lbl_isimport_scd->setText("未导入SCD文件");
    ui->lbl_isimport_scd->setToolTip("");
    ui->lbl_isimport_rcd->setText("未导入RCD文件");
    ui->lbl_isimport_rcd->setToolTip("");
    ui->lbl_isimport_cime->setText("未导入CIME文件");
    ui->lbl_isimport_cime->setToolTip("");
    ui->lbl_isimport_excel->setText("未导入EXCEL文件");
    ui->lbl_isimport_excel->setToolTip("");
    ui->lbl_substation->setText("");

    qDebug() << "Project closed.";
}

void MainWindow::refreshRecentProjectsMenu()
{
    if (!m_recentMenu)
        return;

    m_recentMenu->clear();

    QStringList recent = AppConfig::instance().recentProjects();
    if (recent.isEmpty()) {
        m_recentMenu->addAction("（无）")->setEnabled(false);
        return;
    }

    for (const QString &dir : recent) {
        QAction *act = m_recentMenu->addAction(QDir(dir).dirName());
        connect(act, &QAction::triggered, this, [this, dir]() {
            // 尝试打开最近工程
            ProjectInfo proj;
            proj.name = QDir(dir).dirName();
            // 从 DB 按名称查找
            ProjectInfo loaded = DBManager::instance().loadProjectByStation(proj.name);
            if (loaded.id > 0) {
                loadProjectContext(loaded);
            } else {
                QMessageBox::information(this, "提示",
                    QString("工程 \"%1\" 不存在或已被删除").arg(proj.name));
            }
        });
        act->setToolTip(dir);
    }

    m_recentMenu->addSeparator();
    QAction *actClear = m_recentMenu->addAction("清除历史");
    connect(actClear, &QAction::triggered, this, [this]() {
        AppConfig::instance().clearRecentProjects();
        refreshRecentProjectsMenu();
    });
}

void MainWindow::loadProjectContext(const ProjectInfo &proj)
{
    m_currentProjectId = proj.id;

    // 更新窗口标题
    QString title = "自动对点向导";
    if (!proj.name.isEmpty())
        title += " — " + proj.name;
    this->setWindowTitle(title);

    // 从 project_file 表查询各类型文件的当前版本
    auto &db = DBManager::instance();
    auto loadFile = [&](int fileType, const QString &objName, QString &memberVar) {
        memberVar.clear();
        auto files = db.getProjectFiles(proj.id, fileType);
        // 找 is_current=1 的记录
        QString filePath;
        for (const auto &f : files) {
            if (f["is_current"].toInt() == 1) {
                filePath = f["file_path"].toString();
                break;
            }
        }
        if (filePath.isEmpty() && !files.isEmpty())
            filePath = files.first()["file_path"].toString(); // fallback 到最新

        auto *lbl = this->findChild<QLabel*>(objName);
        if (!filePath.isEmpty() && QFile::exists(filePath)) {
            memberVar = filePath;
            if (lbl) { lbl->setText("当前已导入"); lbl->setToolTip(filePath); }
        } else {
            if (lbl) {
                lbl->setText("未导入");
                lbl->setToolTip("");
                if (!filePath.isEmpty())
                    lbl->setStyleSheet("color: red;");
            }
        }
    };

    loadFile(1 /* SCD */,  "lbl_isimport_scd",  m_selected_SCDFile);
    loadFile(2 /* RCD */,  "lbl_isimport_rcd",  m_selected_RCDFile);
    loadFile(3 /* CIME */, "lbl_isimport_cime", m_selected_CIMEFile);
    loadFile(4 /* 主站点表 */, "lbl_isimport_excel", m_selected_ExcelFile);

    // 如果已有 SCD 路径，更新厂站名
    if (!proj.stationName.isEmpty()) {
        auto *lblStation = this->findChild<QLabel*>("lbl_substation");
        if (lblStation) lblStation->setText(proj.stationName);
    }

    // 若工程有 SCD 文件但尚未解析过 IED，自动触发导入
    bool hasIeds = DBManager::instance().hasProjectIEDs(proj.id);
    qDebug() << "loadProjectContext: projectId=" << proj.id
             << "scd=" << m_selected_SCDFile
             << "hasIeds=" << hasIeds;
    if (!m_selected_SCDFile.isEmpty() && !hasIeds) {
        qDebug() << "Auto-start SCD import for project:" << proj.id;
        startScdImport(m_selected_SCDFile);
    } else if (hasIeds) {
        // 从数据库加载 IED/Point 数据，重建 61850 树（秒开）
        qDebug() << "Loading IED tree from DB for project:" << proj.id;
        m_page61850->loadFromDB(proj.id);
    } else {
        qDebug() << "No SCD file found for this project";
    }

    qDebug() << "Project loaded:" << proj.id << proj.name;
}

// ============================================================================
// SCD 解析与导入（在工作线程中解析，完成后写库）
// ============================================================================
void MainWindow::startScdImport(const QString &filePath)
{
    qDebug() << "=== startScdImport called, filePath:" << filePath
             << "m_currentProjectId=" << m_currentProjectId;

    // 并发保护：已有导入进行中，跳过
    if (m_scdImportInProgress) {
        qDebug() << "=== SCD import already in progress, skip:" << filePath;
        return;
    }

    // 检查文件是否存在
    if (!QFile::exists(filePath)) {
        qWarning() << "SCD file does not exist:" << filePath;
        QMessageBox::warning(this, "SCD导入", "SCD文件不存在：" + filePath);
        return;
    }

    // 注册跨线程信号需要的元类型
    static bool registered = false;
    if (!registered) {
        qRegisterMetaType<QVector<IEDInfo>>("QVector<IEDInfo>");
        qRegisterMetaType<QVector<ScdValidationItem>>("QVector<ScdValidationItem>");
        registered = true;
    }

    // 清空上一次导入过程中暂存的数据
    m_importedIedItems.clear();
    m_importedSubstationDesc.clear();
    m_importedManufacturers.clear();
    m_parsedIedData.clear();
    m_importedValidationItems.clear();

    // 进度框
    QProgressDialog *progress = new QProgressDialog("正在加载SCD文件...", QString(), 0, 0, this);
    progress->setWindowModality(Qt::WindowModal);
    progress->setCancelButton(nullptr);
    progress->setMinimumDuration(0);
    progress->show();

    // 创建工作线程
    QThread *thread = new QThread(this);
    ScdWorker *worker = new ScdWorker(filePath);
    worker->moveToThread(thread);

    connect(thread, &QThread::started, worker, &ScdWorker::process);
    connect(worker, &ScdWorker::progressText, progress, &QProgressDialog::setLabelText);

    // 暂存 IED 树节点
    connect(worker, &ScdWorker::appendIED, this, [=](QStandardItem *item) {
        m_importedIedItems.append(item);
    });
    // 厂站名（仅新建工程时使用 SCD 中的站名，已有工程保持项目名不变）
    connect(worker, &ScdWorker::sendSubstationName, this, [=](const QString &name) {
        if (m_currentProjectId == 0) {
            ui->lbl_substation->setText(name);
        }
    });
    // 工程元数据
    connect(worker, &ScdWorker::substationReady, this, [=](const QString &name, const QString &desc) {
        Q_UNUSED(name);
        m_importedSubstationDesc = desc;
    });
    connect(worker, &ScdWorker::iedManufacturers, this, [=](const QStringList &manufacturers) {
        m_importedManufacturers = manufacturers;
    });
    // 完整 IED 数据（用于写 ied / point 表）
    connect(worker, &ScdWorker::iedDataParsed, this, [=](const QVector<IEDInfo> &iedList) {
        m_parsedIedData = iedList;
        qDebug() << "=== iedDataParsed received, count:" << iedList.size()
                 << "first IED:" << (iedList.isEmpty() ? "NONE" : iedList.first().name);
    });
    // 校验结果
    connect(worker, &ScdWorker::validationResult, this, [=](const QVector<ScdValidationItem> &items) {
        m_importedValidationItems = items;
    });

    // 解析完成
    connect(worker, &ScdWorker::finished, this, [=](bool ok, const QString &err) {
        onScdImportFinished(ok, err, filePath, progress, thread);
    });

    // 自动释放
    connect(worker, &ScdWorker::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);

    m_scdImportInProgress = true;
    thread->start();
    qDebug() << "=== startScdImport: thread started";
}

void MainWindow::onScdImportFinished(bool ok, const QString &err,
                                      const QString &filePath,
                                      QProgressDialog *progress, QThread *thread)
{
    m_scdImportInProgress = false;
    qDebug() << "=== onScdImportFinished called, ok:" << ok << "err:" << err;

    if (!ok) {
        progress->close();
        QMessageBox::warning(this, "SCD导入失败", err.isEmpty() ? "SCD解析失败，请检查文件格式" : err);
        cleanupScdImport();
        thread->quit();
        return;
    }

    // 更新进度：正在保存数据
    progress->setLabelText("正在保存工程元数据...");
    QApplication::processEvents();

    ui->lbl_isimport_scd->setText("当前已导入");
    ui->lbl_isimport_scd->setToolTip(filePath);

    // 显示校验结果（只弹错误/警告，不阻塞流程）
    if (!m_importedValidationItems.isEmpty()) {
        int errors = 0, warnings = 0;
        for (const auto &v : qAsConst(m_importedValidationItems)) {
            if (v.severity == ScdValidationItem::Error)   errors++;
            else if (v.severity == ScdValidationItem::Warning) warnings++;
        }
        if (errors > 0 || warnings > 0) {
            QString msg;
            if (errors > 0) msg += QString("❌ %1 个错误\n").arg(errors);
            if (warnings > 0) msg += QString("⚠️ %1 个警告\n").arg(warnings);
            QMessageBox::information(this, "SCD 校验结果", msg);
        }
    }

    QFileInfo info(filePath);
    QSettings().setValue("LastOpenDir", info.absolutePath());

    // 保存/更新工程元数据到 project 表
    // 优先使用 m_currentProjectId（已在 loadProjectContext 中设置），
    // 避免通过 station_name 查找时因名称不匹配而创建重复工程
    int projectId = m_currentProjectId;
    if (projectId > 0) {
        // 已有工程，更新电压等级和描述
        ProjectInfo proj = DBManager::instance().loadProject(projectId);
        proj.voltageLevel = detectVoltageLevelFromFileName(m_selected_SCDFile);
        proj.description  = m_importedSubstationDesc;
        projectId = DBManager::instance().saveProject(proj);
        qDebug() << "=== update project returned:" << projectId;
    } else {
        // 没有当前工程，按站名查找
        ProjectInfo proj = DBManager::instance().loadProjectByStation(ui->lbl_substation->text());
        proj.name         = ui->lbl_substation->text();
        proj.stationName  = ui->lbl_substation->text();
        proj.voltageLevel = detectVoltageLevelFromFileName(m_selected_SCDFile);
        proj.description  = m_importedSubstationDesc;
        proj.version      = "1.0";
        projectId = DBManager::instance().saveProject(proj);
        qDebug() << "=== create project returned:" << projectId;
    }
    if (projectId > 0) {
        m_currentProjectId = projectId;
    } else {
        qDebug() << "=== saveProject FAILED";
    }

    // 注：SCD 文件写入 project_file 表由各调用方负责
    // （onNewProject / 导入SCD按钮），onScdImportFinished 不做重复写入。
    // 旧 IED/Point 数据的清理也由按钮处理器中的 deleteProjectIEDs 完成。

    // 弹出 IED 选择界面
    QSet<QString> selectedIedNames;
    if (!m_importedIedItems.isEmpty()) {
        // 清空旧树，准备重建
        m_page61850->clearIEDTree();
        Page_ImportSCD dlg(m_importedIedItems, this);
        if (dlg.exec() == QDialog::Accepted) {
            QList<QStandardItem*> selected = dlg.selectedItems();
            QSet<QStandardItem*> selectedSet(selected.begin(), selected.end());

            for (QStandardItem *item : selected) {
                if (item) {
                    m_page61850->addIEDTreeItem(item);
                    selectedIedNames.insert(item->text());
                }
            }
            for (QStandardItem *item : qAsConst(m_importedIedItems)) {
                if (item && !selectedSet.contains(item))
                    delete item;
            }
        } else {
            for (QStandardItem *item : qAsConst(m_importedIedItems))
                delete item;
        }
        m_importedIedItems.clear();
    }

    // 将选中的 IED 及点位写入数据库
    if (projectId > 0 && !selectedIedNames.isEmpty()) {
        // 验证 project 记录是否存在
        {
            QSqlDatabase db = QSqlDatabase::database();
            QSqlQuery checkProj(db);
            checkProj.prepare("SELECT id, name FROM project WHERE id = ?");
            checkProj.addBindValue(projectId);
            bool projExists = checkProj.exec() && checkProj.next();
            qDebug() << "=== DB write: projectId=" << projectId
                     << "exists=" << projExists
                     << "name=" << (projExists ? checkProj.value(1).toString() : "N/A");
        }

        qDebug() << "=== DB write: selectedIedNames.size=" << selectedIedNames.size()
                 << "m_parsedIedData.size=" << m_parsedIedData.size();

        progress->setLabelText(QString("正在写入 IED 数据（共 %1 个 IED）...")
                               .arg(selectedIedNames.size()));
        progress->setMaximum(selectedIedNames.size());
        progress->setValue(0);
        QApplication::processEvents();

        int iedIndex = 0;
        int savedCount = 0;
        for (const IEDInfo &ied : qAsConst(m_parsedIedData)) {
            if (!selectedIedNames.contains(ied.name))
                continue;

            progress->setLabelText(QString("正在写入 %1 ...").arg(ied.name));
            progress->setValue(++iedIndex);
            QApplication::processEvents();

            QString apName, apIp;
            if (!ied.accessPoints.isEmpty()) {
                apName = ied.accessPoints.first().name;
                apIp   = ied.accessPoints.first().ip;
            }

            int iedId = DBManager::instance().saveIED(
                projectId, ied.name, ied.manufacturer,
                ied.desc, apName, apIp);
            if (iedId < 0) {
                qWarning() << "Failed to save IED:" << ied.name;
                continue;
            }

            for (const Point &pt : ied.points) {
                int pointType = 0;
                if (pt.fc == "ST")       pointType = 1;
                else if (pt.fc == "MX")  pointType = 2;
                else if (pt.fc == "CO")  pointType = 3;
                else if (pt.fc == "SP")  pointType = 4;

                DBManager::instance().savePoint(
                    projectId, iedId,
                    pt.doName, pt.desc, pointType, pt.fc,
                    pt.ldInst, pt.lnClass, pt.lnInst,
                    pt.doName, pt.daName, pt.reference);
            }
            qDebug() << "Saved IED:" << ied.name
                     << "points:" << ied.points.size();
            savedCount++;
        }
        qDebug() << "=== DB write finished: savedCount=" << savedCount;
        m_parsedIedData.clear();
    }

    progress->setLabelText("更新界面...");
    QApplication::processEvents();

    qDebug() << "=== onScdImportFinished: projectId=" << projectId
             << "selectedIeds=" << selectedIedNames.size()
             << "parsedIeds=" << m_parsedIedData.size()
             << "stationLabel=" << ui->lbl_substation->text();

    m_page61850->setSCDInfo(filePath);

    QJsonObject json;
    json["filePath"] = filePath;
    m_client->publish(TopicParseScd, json);

    progress->close();
    thread->quit();
    qDebug() << "=== SCD import finished, ok:" << ok;
}

void MainWindow::cleanupScdImport()
{
    if (!m_importedIedItems.isEmpty()) {
        for (QStandardItem *item : qAsConst(m_importedIedItems))
            delete item;
        m_importedIedItems.clear();
    }
    m_importedSubstationDesc.clear();
    m_importedManufacturers.clear();
    m_parsedIedData.clear();
    m_importedValidationItems.clear();
}

// 从 SCD 文件名中提取电压等级（如 35kV、110kV、220kV 等）
static QString detectVoltageLevelFromFileName(const QString &filePath)
{
    QFileInfo fi(filePath);
    QString fileName = fi.completeBaseName(); // 不含路径和后缀

    // 按优先级从高到低匹配已知电压等级
    static const QVector<QString> knownLevels = {
        "1000kV", "750kV", "500kV", "330kV", "220kV",
        "110kV", "66kV", "35kV", "20kV", "10kV", "6kV", "3kV"
    };

    for (const QString &level : knownLevels) {
        if (fileName.contains(level, Qt::CaseInsensitive)) {
            return level;
        }
    }

    // 更通用的匹配：任何数字后跟 kV（如 ±800kV 等特殊电压）
    QRegularExpression re(R"((\d+(?:\.\d+)?)\s*kv)", QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch match = re.match(fileName);
    if (match.hasMatch()) {
        return match.captured(0).toUpper(); // 统一转大写
    }

    return QString();
}
