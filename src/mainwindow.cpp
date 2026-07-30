#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "netbridge_const.h"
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
#include "simu104_send_dialog.h"
#include "models/simu104_filter_proxy.h"
#include "models/simu61850_filter_proxy.h"
#include "validate/validator_manager.h"
#include <QComboBox>
#include <QMessageBox>
#include <QSettings>
#include <QFileDialog>
#include <QThread>
#include <QDateTime>
#include <QRadioButton>
#include <QInputDialog>
#include <QSplitter>
#include <QTreeView>
#include <QStandardItemModel>
#include <QHeaderView>
#include <QListWidget>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QtMath>
#include <QClipboard>
#include <qlist.h>

void MainWindow::refreshNetworkStatusWidget(const QString &netcard, const QString &remoteIp)
{
    Q_UNUSED(remoteIp);
    QString trimmedNetcard = netcard.trimmed();
    if (trimmedNetcard.isEmpty()) {
        m_104Connected = false;
        updateConnStatus104("未连接");
        return;
    }

    bool isUp = WISCOM::NETWORK::isNetcardUp(trimmedNetcard);
    if (!isUp) {
        m_104Connected = false;
        updateConnStatus104("网卡未就绪");
    } else if (!m_104Connected) {
        // 网卡在线但尚未完成TCP测试，显示网卡状态而非"已连接"
        updateConnStatus104("网卡就绪");
    }
    // 若 m_104Connected 为 true，保持"已连接"不变，不覆盖测试结果
}
#include <QTimer>
#include <QStandardPaths>
#include <QFile>
#include <QTextStream>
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
#include <QProcess>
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
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::initUI()
{
    this->setWindowTitle("自动对点向导");
    this->setWindowIcon(QIcon(":/resources/appicon.svg"));
    ui->lbl_logo->setPixmap(QPixmap(":/resources/stategrid_h1_white.svg").scaled(150, 50, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    // temp hide (保留 btn_login 隐藏)
    ui->btn_login->hide();

    m_recentMenu = nullptr;

    ui->stepBar->setStepCount(5);
    ui->stepBar->setStepTitles(WISCOM::VAR::LS_STEPBAR_TITLE);

    this->initPage1();
    this->initPage2();
    this->initPage3();
    this->initPage4();

    // signal-slot
    connect(ui->btn_manager, &QPushButton::clicked, this, &MainWindow::slot_openProjectManager);

    connect(ui->stepBar, &StepBar::stepClicked, this, [=](int step){
        ui->stepBar->setCurrentStep(step);
        ui->stk_main->setCurrentIndex(step - 1);

        if(step == 2) {
            this->onFileTypeChanged();
            // 刷新一致性校验表格
            refreshDataVerifyTable();
            updateCoherenceStats();
            updateOverviewTop();
        } else if(step == 4) {
            // 进入数据模拟页时刷新 104 通道 IP 标签
            this->updateSimu104IpLabels();
        }
    });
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
        if (!m_selected_ExcelFile.isEmpty()) {
            auto ret = QMessageBox::question(this, "替换文件",
                "主站点表已导入，是否替换？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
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
        if (!m_currentProjectDir.isEmpty()) {
            ProjectManager &pm = ProjectManager::instance();
            // Project info from ini file
            pm.setProjectDir(m_currentProjectDir);
            pm.ensureSubDir("files/point");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_POINT,
                                    &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_selected_ExcelFile = copiedFile;
        ui->lbl_isimport_excel->setText("当前已导入");
        ui->lbl_isimport_excel->setToolTip(copiedFile);
        // 解析 Excel 写入 master_point 表，并建立与 RCD 的映射
        if (!m_currentProjectDir.isEmpty()) {
            if (m_currentProjectId <= 0) {
                QSettings info(m_currentProjectDir + "/project_info.ini", QSettings::IniFormat);
                m_currentProjectId = DBManager::instance().ensureProject(
                    info.value("Info/name").toString(),
                    info.value("Info/stationName").toString());
            }
            XlsxParser parser;
            auto yxList = parser.parseFlexible(copiedFile, true);
            auto ycList = parser.parseFlexible(copiedFile, false);

            // 先清空旧主站点数据（保留已有的 RCD→SCD 映射）
            DBManager::instance().deleteMasterPoints(m_currentProjectId);

            int saved = 0;
            for (const auto &p : yxList) {
                int id = DBManager::instance().saveMasterPoint(
                    m_currentProjectId, p.id, p.signalName, p.signalName, 1, p.id, 0);
                if (id > 0) saved++;
            }
            for (const auto &p : ycList) {
                int id = DBManager::instance().saveMasterPoint(
                    m_currentProjectId, p.id, p.signalName, p.signalName, 2, p.id, 0);
                if (id > 0) saved++;
            }
            qDebug() << "Master points saved:" << saved;

            // 对比前几个 IOA 和 RCD pointNo
            auto rcdAll = DBManager::instance().loadAllRcdPoints();
            auto masterAll = DBManager::instance().loadMasterPoints(m_currentProjectId);
            QStringList ioaSample, rcdSample;
            for (int i = 0; i < 5 && i < masterAll.size(); ++i)
                ioaSample << QString::number(masterAll[i].ioa);
            for (int i = 0; i < 5 && i < rcdAll.size(); ++i)
                rcdSample << QString::number(rcdAll[i].pointNo);
            qDebug() << "IOA sample:" << ioaSample
                     << "RCD pointNo sample:" << rcdSample;

            int mapped = DBManager::instance().buildMasterToRcdMapping(m_currentProjectId);
            qDebug() << "Master→RCD auto mapping:" << mapped;
        }
        QMessageBox::information(this, "提示", "EXCEL文件导入成功！");
        QFileInfo info(selectedFile);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });
    connect(ui->btn_importCIME, &QPushButton::clicked, this, [=](){
        if (m_selected_SCDFile.isEmpty()) {
            QMessageBox::warning(this, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_selected_CIMEFile.isEmpty()) {
            auto ret = QMessageBox::question(this, "替换文件",
                "CIME点表已导入，是否替换？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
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
        if (!m_currentProjectDir.isEmpty()) {
            ProjectManager &pm = ProjectManager::instance();
            // Project info from ini file
            pm.setProjectDir(m_currentProjectDir);
            pm.ensureSubDir("files/cime");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_CIME,
                                    &destPath);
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
        // 必须已打开工程才能导入SCD
        if (m_currentProjectDir.isEmpty()) {
            QMessageBox::information(this, "提示", "请先通过「项目管理」新建或打开一个工程。");
            return;
        }
        if (!m_selected_SCDFile.isEmpty()) {
            auto ret = QMessageBox::question(this, "替换SCD",
                "SCD文件已导入，重新导入将清除已有IED数据。\n是否继续？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
        }

        QString scdFileToParse;
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        scdFileToParse = QFileDialog::getOpenFileName(this, tr("选择SCD文件"), lastDir, "SCD文件(*.scd *.SCD)");
        if (!QFileInfo(scdFileToParse).isFile())
            return;

        // 复制 SCD 文件到工程目录
        QString destDir = m_currentProjectDir + "/files/scd/1";
        QDir().mkpath(destDir);
        QString destFile = destDir + "/" + QFileInfo(scdFileToParse).fileName();
        if (QFile::exists(destFile))
            QFile::remove(destFile);
        if (!QFile::copy(scdFileToParse, destFile)) {
            QMessageBox::warning(this, "错误", "无法复制SCD文件到工程目录");
            return;
        }

        // 清除旧 IED/Point 数据
        if (DBManager::instance().hasIEDs()) {
            auto ret = QMessageBox::question(this, "替换SCD",
                "将替换当前工程的SCD文件并重新导入，已有IED数据将被清除。\n是否继续？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
                return;
            DBManager::instance().clearAllProjectData();
        }

        // 记录到 project_file 表
        DBManager::instance().saveProjectFile(
            1 /* SCD */, "1.0",
            QFileInfo(destFile).fileName(), destFile);

        m_selected_SCDFile = destFile;
        QSettings().setValue("LastOpenDir", QFileInfo(scdFileToParse).absolutePath());

        // 触发解析
        startScdImport(destFile);
    });

    connect(ui->btn_importRCD, &QPushButton::clicked, this, [=](){
        if (m_selected_SCDFile.isEmpty()) {
            QMessageBox::warning(this, "提示", "请先导入SCD文件！");
            return;
        }
        if (!m_selected_RCDFile.isEmpty()) {
            auto ret = QMessageBox::question(this, "替换文件",
                "RCD文件已导入，是否替换？",
                QMessageBox::Yes | QMessageBox::No);
            if (ret != QMessageBox::Yes)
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
        if (!m_currentProjectDir.isEmpty()) {
            ProjectManager &pm = ProjectManager::instance();
            // Project info from ini file
            pm.setProjectDir(m_currentProjectDir);
            pm.ensureSubDir("files/rcd");

            QString destPath;
            int fid = pm.importFile(selectedFile, ProjectManager::FT_RCD,
                                    &destPath);
            if (fid > 0 && !destPath.isEmpty())
                copiedFile = destPath;
        }
        m_selected_RCDFile = copiedFile;

        // 解析 RCD 文件，写入 rcd_point 表
        if (!m_currentProjectDir.isEmpty()) {
            if (m_currentProjectId <= 0) {
                QSettings info(m_currentProjectDir + "/project_info.ini", QSettings::IniFormat);
                m_currentProjectId = DBManager::instance().ensureProject(
                    info.value("Info/name").toString(),
                    info.value("Info/stationName").toString());
            }
            qDebug() << "Saving RCD points to database... projectId=" << m_currentProjectId;
            RcdParser rcdParser;
            if (rcdParser.parse(copiedFile)) {
                // 先清空旧 RCD 数据和映射
                DBManager::instance().deletePointMappings(m_currentProjectId);
                DBManager::instance().deleteRcdPoints(m_currentProjectId);

                int saved = 0;
                // 遥信 (type=1)
                for (const YXInfo &yx : rcdParser.yxList()) {
                    int id = DBManager::instance().saveRcdPoint(
                        m_currentProjectId,
                        yx.yxNo, 1,
                        yx.des, yx.des, yx.alias,
                        yx.reference, yx.negative.toInt(),
                        yx.timeTag, yx.priv);
                    if (id > 0) saved++;
                }
                // 遥测 (type=2)
                for (const YCInfo &yc : rcdParser.ycList()) {
                    int id = DBManager::instance().saveRcdPoint(
                        m_currentProjectId,
                        yc.ycNo, 2,
                        yc.des, yc.des, yc.alias,
                        yc.reference, 0,
                        yc.timeTag, yc.priv);
                    if (id > 0) saved++;
                }
                qDebug() << "RCD points saved:" << saved;

                // 自动建立 RCD → SCD 映射
                int mapped = DBManager::instance().buildRcdToScdMapping(m_currentProjectId);
                qDebug() << "RCD→SCD auto mapping:" << mapped;
            }
        }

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
    // 总览页面 (tab_vertify)
    connect(ui->btn_dataverify, &QPushButton::clicked, this, &MainWindow::slot_dataverify);

    // 文件校验页 (tab_vertifyfile)
    connect(ui->btn_vertify_file, &QPushButton::clicked, this, &MainWindow::slot_vertifyfile);
    connect(ui->btn_export_file, &QPushButton::clicked, this, [=](){
        if (ui->tbw_fv_problems->rowCount() == 0) {
            QMessageBox::information(this, "提示", "暂无校验结果，请先点击「开始校验」。");
            return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString savePath = QFileDialog::getSaveFileName(this, "导出校验报告",
            lastDir + "/校验报告.xlsx", "Excel文件(*.xlsx)");
        if (savePath.isEmpty()) return;
        {
            // 收集统计：按分类+级别
            QMap<QString, QMap<QString, int>> catLevelCnt;
            int totalErr = 0, totalWarn = 0, totalInfo = 0;
            for (int r = 0; r < ui->tbw_fv_problems->rowCount(); ++r) {
                auto *catItem = ui->tbw_fv_problems->item(r, 0); // 分类
                auto *lvItem  = ui->tbw_fv_problems->item(r, 2); // 级别
                if (!catItem || !lvItem) continue;
                QString cat = catItem->text();
                QString lv  = lvItem->text();
                catLevelCnt[cat][lv]++;
                if (lv == "Error")   totalErr++;
                else if (lv == "Warning") totalWarn++;
                else totalInfo++;
            }
            QVariantMap fvStats;
            fvStats["totalError"]   = totalErr;
            fvStats["totalWarning"] = totalWarn;
            fvStats["totalInfo"]    = totalInfo;
            QVariantMap catsMap;
            QStringList allCats = {"SCD", "RCD", "CIME", "PointTable"};
            for (const auto &cat : allCats) {
                QVariantMap cm;
                cm["Error"]   = catLevelCnt.value(cat).value("Error", 0);
                cm["Warning"] = catLevelCnt.value(cat).value("Warning", 0);
                cm["Info"]    = catLevelCnt.value(cat).value("Info", 0);
                catsMap[cat] = cm;
            }
            fvStats["cats"] = catsMap;

            XlsxParser::exportValidationReport(savePath, ui->tbw_fv_problems, fvStats);
        }
        QMessageBox::information(this, "提示", "校验报告已导出");
        QFileInfo info(savePath);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });
    connect(ui->cmb_filter_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::applyFilter);
    connect(ui->le_filter_file, &QLineEdit::textChanged,
            this, &MainWindow::applyFilter);

    // 一致性校验页 (tab_verifycoherence)
    connect(ui->btn_verify_coherence, &QPushButton::clicked, this, &MainWindow::slot_verifyCoherence);
    connect(ui->btn_export_coherence, &QPushButton::clicked, this, [=](){
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString savePath = QFileDialog::getSaveFileName(this, tr("保存校验结果"), lastDir + "/校验结果.xlsx", "Excel文件(*.xlsx)");
        if(!savePath.isEmpty()) {
            // 收集统计数据
            int yxTotal = 0, ycTotal = 0, yxPass = 0, ycPass = 0, yxFail = 0, ycFail = 0;
            for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r) {
                if (ui->tbw_dataverify->isRowHidden(r)) continue;
                auto *typeItem = ui->tbw_dataverify->item(r, 2);
                auto *stItem   = ui->tbw_dataverify->item(r, 8);
                if (!typeItem) continue;
                bool isYx = (typeItem->text() == "遥信");
                bool isYc = (typeItem->text() == "遥测");
                if (isYx) yxTotal++;
                if (isYc) ycTotal++;
                if (stItem) {
                    bool pass = stItem->text().startsWith("√");
                    if (isYx) { if (pass) yxPass++; else yxFail++; }
                    if (isYc) { if (pass) ycPass++; else ycFail++; }
                }
            }
            QVariantMap stats;
            stats["yxTotal"]   = yxTotal;
            stats["ycTotal"]   = ycTotal;
            stats["yxPass"]    = yxPass;
            stats["ycPass"]    = ycPass;
            stats["yxFail"]    = yxFail;
            stats["ycFail"]    = ycFail;
            stats["projectName"] = windowTitle().remove("自动对点向导 — ");
            stats["scdFile"]   = m_selected_SCDFile;
            stats["rcdFile"]   = m_selected_RCDFile;
            stats["excelFile"] = m_selected_ExcelFile;

            XlsxParser::exportCoherenceReport(savePath, ui->tbw_dataverify, stats);
            QMessageBox::information(this, "提示", "校验结果导出成功！");
            QFileInfo info(savePath);
            QSettings().setValue("LastOpenDir", info.absolutePath());
        }
    });

    // 点位映射表
    ui->tbw_dataverify->setColumnCount(WISCOM::VAR::LBL_TABLEHEADERS_COHERENCE.size());
    ui->tbw_dataverify->setHorizontalHeaderLabels(WISCOM::VAR::LBL_TABLEHEADERS_COHERENCE);
    ui->tbw_dataverify->verticalHeader()->setVisible(true);
    ui->tbw_dataverify->setAlternatingRowColors(true);
    ui->tbw_dataverify->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_dataverify->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_dataverify->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::NoEditTriggers);
    FlowAlarmDelegate *delegate = new FlowAlarmDelegate(ui->tbw_dataverify);
    ui->tbw_dataverify->setItemDelegate(delegate);

    // 右键表头：选择显示/隐藏列
    auto *header = ui->tbw_dataverify->horizontalHeader();
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header, &QHeaderView::customContextMenuRequested, this, [this, header](const QPoint &pos) {
        QMenu menu;
        auto headers = WISCOM::VAR::LBL_TABLEHEADERS_COHERENCE;
        for (int c = 0; c < headers.size(); ++c) {
            QAction *act = menu.addAction(headers[c]);
            act->setCheckable(true);
            act->setChecked(!ui->tbw_dataverify->isColumnHidden(c));
            connect(act, &QAction::toggled, this, [this, c](bool visible) {
                ui->tbw_dataverify->setColumnHidden(c, !visible);
            });
        }
        menu.exec(header->mapToGlobal(pos));
    });

    // 文件校验表格也加同样的功能
    auto *fvHeader = ui->tbw_fv_problems->horizontalHeader();
    fvHeader->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(fvHeader, &QHeaderView::customContextMenuRequested, this, [this, fvHeader](const QPoint &pos) {
        QMenu menu;
        QStringList fvHeaders = {"分类", "数据类型", "等级", "错误码", "对象", "描述"};
        for (int c = 0; c < fvHeaders.size(); ++c) {
            QAction *act = menu.addAction(fvHeaders[c]);
            act->setCheckable(true);
            act->setChecked(!ui->tbw_fv_problems->isColumnHidden(c));
            connect(act, &QAction::toggled, this, [this, c](bool visible) {
                ui->tbw_fv_problems->setColumnHidden(c, !visible);
            });
        }
        menu.exec(fvHeader->mapToGlobal(pos));
    });

    // 过滤：Radio 切换 + 关键字搜索
    auto applyCoherenceFilter = [this]() {
        QString keyword = ui->le_filter_coherence->text().trimmed();
        for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
            bool show = true;

            QString type = ui->tbw_dataverify->item(row, 2)
                           ? ui->tbw_dataverify->item(row, 2)->text() : "";
            if (ui->rdo_yx_page2->isChecked() && type != "遥信") show = false;
            if (ui->rdo_yc_page2->isChecked() && type != "遥测") show = false;

            if (show && !keyword.isEmpty()) {
                bool kwMatch = false;
                for (int col = 0; col < ui->tbw_dataverify->columnCount(); ++col) {
                    auto *item = ui->tbw_dataverify->item(row, col);
                    if (item && item->text().contains(keyword, Qt::CaseInsensitive)) {
                        kwMatch = true;
                        break;
                    }
                }
                if (!kwMatch) show = false;
            }

            ui->tbw_dataverify->setRowHidden(row, !show);
        }

        // 切换筛选后刷新统计
        updateCoherenceStats();
    };

    connect(ui->rdo_all_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->rdo_yx_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->rdo_yc_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->le_filter_coherence, &QLineEdit::textChanged, this, [=](const QString &) {
        applyCoherenceFilter();
    });

    // 单击行显示 Reference 详情
    connect(ui->tbw_dataverify, &QTableWidget::cellClicked, this, [=](int row, int) {
        auto *refItem = ui->tbw_dataverify->item(row, 5);
        if (!refItem) return;
        QString ref = refItem->text().trimmed();
        if (ref.isEmpty()) return;

        QString iedName, ldInst, lnClass, fc, doName, daName;

        int slash1 = ref.indexOf('/');
        if (slash1 > 0) {
            iedName = ref.left(slash1);
            QString rest = ref.mid(slash1 + 1);

            int slash2 = rest.indexOf('/');
            int dollar  = rest.indexOf('$');

            if (slash2 > 0 && (dollar < 0 || slash2 < dollar)) {
                ldInst = rest.left(slash2);
                rest = rest.mid(slash2 + 1);
            } else if (dollar > 0) {
                ldInst = rest.left(dollar);
                rest = rest.mid(dollar);
            }

            QStringList parts = rest.split('$', Qt::SkipEmptyParts);
            if (parts.size() >= 1) {
                static const QStringList fcKeys = {"ST","MX","CO","SP","SG","SE","RP","BR","LG"};
                if (lnClass.isEmpty() && !fcKeys.contains(parts[0])) {
                    lnClass = parts[0];
                    parts.removeFirst();
                }
                if (parts.size() >= 1) fc = parts[0];
                if (parts.size() >= 2) doName = parts[1];
                if (parts.size() >= 3) daName = parts[2];
            }
        }

        QString detail;
        detail += QString("Reference:\n%1\n\n").arg(ref);
        if (!iedName.isEmpty())  detail += QString("IED:\n%1\n\n").arg(iedName);
        if (!ldInst.isEmpty())   detail += QString("LDevice:\n%1\n\n").arg(ldInst);
        if (!lnClass.isEmpty())  detail += QString("LN:\n%1\n\n").arg(lnClass);
        if (!fc.isEmpty())       detail += QString("FC:\n%1\n\n").arg(fc);
        if (!doName.isEmpty())   detail += QString("DO:\n%1\n\n").arg(doName);
        if (!daName.isEmpty())   detail += QString("DA:\n%1").arg(daName);

        QMessageBox::information(this, "点位详情", detail);
    });
}


void MainWindow::initPage3()
{
    // 异步连接测试 socket
    m_testSocket = new QTcpSocket(this);
    m_testTimeoutTimer = new QTimer(this);
    m_testTimeoutTimer->setSingleShot(true);
    connect(m_testSocket, &QTcpSocket::connected, this, &MainWindow::onTestConnectionConnected);
    connect(m_testSocket, &QTcpSocket::errorOccurred, this, &MainWindow::onTestConnectionError);
    connect(m_testTimeoutTimer, &QTimer::timeout, this, &MainWindow::onTestConnectionTimeout);

    // IP设置页面
    ui->le_104_remote_ip->setPlaceholderText("请输入IP地址");
    ui->le_104_remote_port->setPlaceholderText("请输入端口号");
    ui->le_104_ip->setPlaceholderText("请输入IP地址");
    ui->le_104_mask->setPlaceholderText("请输入子网掩码");
    ui->le_104_gateway->setPlaceholderText("请输入网关");
    ui->le_104_asdu->setPlaceholderText("请输入ASDU地址");
    ui->le_104_timeout->setPlaceholderText("请输入超时时间(ms)");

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
    
    QIntValidator *portValidator = new QIntValidator(1, 65535, this);
    ui->le_104_remote_port->setValidator(portValidator);

    QIntValidator *intValidator = new QIntValidator(1, 65535, this);
    ui->le_104_asdu->setValidator(intValidator);
    QIntValidator *timeoutValidator = new QIntValidator(100, 60000, this);
    ui->le_104_timeout->setValidator(timeoutValidator);

    // 监听输入框变化，重置样式
    auto resetStyle = [](QLineEdit* le) {
        QObject::connect(le, &QLineEdit::textChanged, [le]() {
            le->setStyleSheet("");
        });
    };
    QList<QLineEdit*> list_le = {
        ui->le_104_remote_ip, ui->le_104_remote_port, ui->le_104_ip, ui->le_104_mask, ui->le_104_gateway,
        ui->le_104_asdu, ui->le_104_timeout
    };
    for(auto le : list_le) resetStyle(le);

    // 通道按钮互斥
    auto getChannelRadio = [this](int idx) -> QAbstractButton* {
        return this->findChild<QAbstractButton*>(QString("rdo_104_channel%1").arg(idx));
    };

    auto *channelGroup = new QButtonGroup(this);
    channelGroup->setExclusive(true);
    QAbstractButton *firstChannelBtn = nullptr;
    for (int i = 1; i <= 4; ++i) {
        if (auto *b = getChannelRadio(i)) {
            channelGroup->addButton(b, i - 1);
            if (!firstChannelBtn) firstChannelBtn = b;
        }
    }

    if (firstChannelBtn) {
        firstChannelBtn->setChecked(true);
        m_currentChannelIndex = 0;
    }

    // 通道切换：保存当前通道，加载目标通道
    connect(channelGroup, &QButtonGroup::idClicked, this, [this](int id) {
        if (!DBManager::instance().isProjectOpen()) {
            m_currentChannelIndex = id;
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        // 保存当前通道
        this->saveCurrentChannel104Config(projectId, m_currentChannelIndex);
        // 切换前断开旧通道连接，重置状态
        if (m_testSocket->state() != QAbstractSocket::UnconnectedState) {
            m_testSocket->abort();
            m_104Connected = false;
            updateConnStatus104("未连接");
        }
        // 切换并加载新通道
        m_currentChannelIndex = id;
        this->loadChannel104ConfigToUI(projectId, id);
    });

    // signal-slot
    ui->cmb_104_netcard->addItems(WISCOM::NETWORK::getAllNetworkCards());
    connect(ui->cmb_104_netcard, &QComboBox::currentTextChanged, this, &MainWindow::slot_104_netcard_changed);

    if (!ui->cmb_104_netcard->currentText().isEmpty())
        this->slot_104_netcard_changed(ui->cmb_104_netcard->currentText());

    connect(ui->btn_conntest_104, &QPushButton::clicked, this, &MainWindow::slot_test_104_connection);
    connect(ui->btn_netconfig_104, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::warning(this, "104应用配置", "请先打开工程！");
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        QString err = this->saveSection104(projectId);
        if (!err.isEmpty()) {
            QMessageBox::warning(this, "104应用配置", "104配置保存失败:\n" + err);
            return;
        }
        this->slot_set_104_net();
    });
    connect(ui->btn_netconfig_61850, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::warning(this, "61850保存配置", "请先打开工程！");
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        QString err = this->saveSection61850(projectId);
        if (!err.isEmpty()) {
            QMessageBox::warning(this, "61850保存配置", "61850配置保存失败:\n" + err);
            return;
        }

        // 校验并准备本机 IP/掩码/网关
        QString localIp   = ui->le_61850_ip->text().trimmed();
        QString localMask = ui->le_61850_mask->text().trimmed();
        QString localGw   = ui->le_61850_gateway->text().trimmed();
        if (localIp.isEmpty() || !ui->le_61850_ip->hasAcceptableInput()) {
            ui->le_61850_ip->setStyleSheet("border: 1px solid red;");
            QMessageBox::warning(this, "61850设置网络", "本机IP地址不合法！");
            ui->le_61850_ip->setFocus();
            return;
        }
        if (localMask.isEmpty() || !ui->le_61850_mask->hasAcceptableInput()) {
            ui->le_61850_mask->setStyleSheet("border: 1px solid red;");
            QMessageBox::warning(this, "61850设置网络", "子网掩码不合法！");
            ui->le_61850_mask->setFocus();
            return;
        }
        if (!localGw.isEmpty() && !ui->le_61850_gateway->hasAcceptableInput()) {
            ui->le_61850_gateway->setStyleSheet("border: 1px solid red;");
            QMessageBox::warning(this, "61850设置网络", "网关地址不合法！");
            ui->le_61850_gateway->setFocus();
            return;
        }

        // 收集选中 IED 的 IP 地址
        QString netcard = ui->cmb_61850_netcard->currentText();
        if (netcard.isEmpty()) {
            QMessageBox::information(this, "61850保存配置", "61850配置已保存。（未选择网卡，跳过网络设置）");
            return;
        }

        // 检测当前网卡 IP 是否已匹配
        WISCOM::NETWORK::NetcardInfo curInfo = WISCOM::NETWORK::getNetcardInfoByName(netcard);
        if (curInfo.valid && curInfo.ip == localIp && curInfo.netmask == localMask
            && (localGw.isEmpty() || curInfo.gateway == localGw)) {
            // IP 已匹配，只添加 IED IP
            QStringList iedIPs;
            for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
                auto *chkItem = ui->tableWidget_ied->item(r, 0);
                auto *ipItem  = ui->tableWidget_ied->item(r, 2);
                if (chkItem && chkItem->checkState() == Qt::Checked && ipItem) {
                    QString ip = ipItem->text().trimmed();
                    if (!ip.isEmpty())
                        iedIPs << ip;
                }
            }
            if (iedIPs.isEmpty()) {
                QMessageBox::information(this, "61850设置网络",
                    "网卡 IP 已匹配，且无选中 IED IP，无需设置。");
                return;
            }
            // root 下直接添加，非 root 走 pkexec
            if (geteuid() == 0) {
                QString errorMsg;
                if (WISCOM::NETWORK::addIedIPs(netcard, iedIPs, &errorMsg))
                    QMessageBox::information(this, "61850设置网络",
                        QString("网卡 IP 已匹配，成功绑定 %1 个 IED IP。").arg(iedIPs.size()));
                else
                    QMessageBox::warning(this, "61850设置网络", "IED IP 绑定失败：\n" + errorMsg);
            } else {
                QJsonObject obj;
                obj["netcard"] = netcard;
                obj["osId"]    = WISCOM::NETWORK::getOSInfo().id;
                QJsonArray ipArr;
                for (const auto &ip : iedIPs) ipArr.append(ip);
                obj["iedIPs"] = ipArr;

                QString tmpFile = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                                  + "/pmg_net61850.json";
                QFile f(tmpFile);
                if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(obj).toJson()); f.close(); }

                QString appPath = QCoreApplication::applicationFilePath();
                if (!QProcess::startDetached("pkexec", {appPath, "--apply-net-61850", tmpFile}))
                    QMessageBox::warning(this, "权限不足", "无法通过 pkexec 提权。");
                else
                    QMessageBox::information(this, "61850设置网络",
                        QString("网卡 IP 已匹配，即将绑定 %1 个 IED IP，请在认证窗口输入密码。").arg(iedIPs.size()));
            }
            return;
        }

        // IP 不匹配，需要重新设置
        QString msg = QString("确定要设置网卡 %1 的网络信息吗？\n\nIP地址: %2\n子网掩码: %3")
                          .arg(netcard, localIp, localMask);
        if (!localGw.isEmpty()) msg += "\n网关: " + localGw;
        msg += "\n\n同时绑定选中的 IED IP。";
        if (QMessageBox::question(this, "61850设置网络", msg,
                                  QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
            return;

        QStringList iedIPs;
        for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
            auto *chkItem = ui->tableWidget_ied->item(r, 0);
            auto *ipItem  = ui->tableWidget_ied->item(r, 2);
            if (chkItem && chkItem->checkState() == Qt::Checked && ipItem) {
                QString ip = ipItem->text().trimmed();
                if (!ip.isEmpty())
                    iedIPs << ip;
            }
        }

        WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();
        if (os.id != "ubuntu" && os.id != "kylin" && os.id != "kylin-v10" && os.id != "linx") {
            QMessageBox::warning(this, "61850设置网络",
                QString("当前操作系统 (%1) 不支持自动设置网络。\n配置已保存，请手动配置。").arg(os.name));
            return;
        }

        if (geteuid() != 0) {
            // 非 root → pkexec 提权：设置静态 IP + 添加 IED IP
            QJsonObject obj;
            obj["netcard"]  = netcard;
            obj["osId"]     = os.id;
            obj["ip"]       = localIp;
            obj["mask"]     = localMask;
            obj["gateway"]  = localGw;
            QJsonArray ipArr;
            for (const auto &ip : iedIPs)
                ipArr.append(ip);
            obj["iedIPs"] = ipArr;

            QString tmpFile = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                              + "/pmg_net61850.json";
            QFile f(tmpFile);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(QJsonDocument(obj).toJson());
                f.close();
            }

            QString appPath = QCoreApplication::applicationFilePath();
            if (!QProcess::startDetached("pkexec", {appPath, "--apply-net-61850", tmpFile})) {
                QMessageBox::warning(this, "权限不足",
                    "无法通过 pkexec 提权，请使用 sudo 运行本程序后重试。\n配置已保存。");
                return;
            }
            QMessageBox::information(this, "61850设置网络",
                QString("即将设置网卡 %1 为 %2/%3 并绑定 %4 个 IED IP，请在认证窗口输入密码。")
                    .arg(netcard).arg(localIp).arg(localMask).arg(iedIPs.size()));

            // 轮询检查 IP 是否已绑定
            auto *pollTimer = new QTimer(this);
            pollTimer->setInterval(500);
            int elapsed = 0;
            connect(pollTimer, &QTimer::timeout, this, [this, pollTimer, netcard, localIp, iedIPs, elapsed]() mutable {
                elapsed += 500;
                if (WISCOM::NETWORK::ipExists(netcard, localIp)) {
                    pollTimer->stop();
                    pollTimer->deleteLater();
                    QString iedInfo = iedIPs.isEmpty()
                        ? "" : QString("，并绑定 %1 个 IED IP").arg(iedIPs.size());
                    QMessageBox::information(this, "61850设置网络",
                        QString("网卡 %1 已设为 %2%3。").arg(netcard, localIp, iedInfo));
                } else if (elapsed >= 20000) {
                    pollTimer->stop();
                    pollTimer->deleteLater();
                    QMessageBox::warning(this, "61850设置网络",
                        "等待超时，IP 设置可能未完成。\n请检查认证或手动设置。");
                }
            });
            pollTimer->start();
            return;
        }

        // root 直接执行：设置静态 IP → 添加 IED IP
        bool netOk = false;
        if (os.id == "kylin" || os.id == "kylin-v10") {
            QString errMsg;
            netOk = WISCOM::NETWORK::setNetConfig_Kylin(netcard, {localIp}, localMask, localGw, &errMsg);
            if (!netOk) qWarning() << "setNetConfig_Kylin failed:" << errMsg;
        } else if (os.id == "ubuntu") {
            netOk = WISCOM::NETWORK::setNetConfig_Ubuntu(netcard, localIp, localMask, localGw);
        } else if (os.id == "linx") {
            netOk = WISCOM::NETWORK::setNetConfig_Linx(netcard, {localIp}, localMask, localGw);
        }

        if (!netOk) {
            QMessageBox::warning(this, "61850设置网络", "静态 IP 设置失败，IED IP 未绑定。");
            return;
        }

        QString errorMsg;
        if (iedIPs.isEmpty() || WISCOM::NETWORK::addIedIPs(netcard, iedIPs, &errorMsg)) {
            QString iedInfo = iedIPs.isEmpty()
                ? "" : QString("，并成功绑定 %1 个 IED IP").arg(iedIPs.size());
            QMessageBox::information(this, "61850设置网络",
                QString("网卡 %1 已设为 %2/%3%4。").arg(netcard, localIp, localMask, iedInfo));
        } else {
            QMessageBox::warning(this, "61850设置网络",
                "静态 IP 设置成功，但 IED IP 绑定失败：\n" + errorMsg);
        }
    });
    connect(ui->btn_netconfig_backend, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::warning(this, "后台应用配置", "请先打开工程！");
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        QString err = this->saveSectionBackend(projectId);
        if (!err.isEmpty()) {
            QMessageBox::warning(this, "后台应用配置", "后台配置保存失败:\n" + err);
            return;
        }
        QMessageBox::information(this, "后台应用配置", "后台配置已保存。");
    });

    const QString channelBtnStyle = R"(
        QPushButton { padding: 6px 14px; border-radius: 6px; border: 1px solid #B7B7B7; }
        QPushButton:checked { background: #1976D2; color: white; border: 1px solid #1976D2; font-weight: 700; }
    )";
    for(int i = 1; i <= 4; ++i) {
        if(auto *b = this->findChild<QAbstractButton*>(QString("rdo_104_channel%1").arg(i))) b->setStyleSheet(channelBtnStyle);
        if(auto *b = this->findChild<QAbstractButton*>(QString("rdo_backend_channel%1").arg(i))) b->setStyleSheet(channelBtnStyle);
    }

    // 后台通道切换
    auto getBackendChannelRadio = [this](int idx) -> QAbstractButton* {
        return this->findChild<QAbstractButton*>(QString("rdo_backend_channel%1").arg(idx));
    };
    auto *backendGroup = new QButtonGroup(this);
    backendGroup->setExclusive(true);
    QAbstractButton *firstBackendBtn = nullptr;
    for (int i = 1; i <= 4; ++i) {
        if (auto *b = getBackendChannelRadio(i)) {
            backendGroup->addButton(b, i - 1);
            if (!firstBackendBtn) firstBackendBtn = b;
        }
    }
    if (firstBackendBtn) {
        firstBackendBtn->setChecked(true);
        m_currentBackendChannelIndex = 0;
    }
    connect(backendGroup, &QButtonGroup::idClicked, this, [this](int id) {
        if (!DBManager::instance().isProjectOpen()) {
            m_currentBackendChannelIndex = id;
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        this->saveCurrentChannelBackendConfig(projectId, m_currentBackendChannelIndex);
        // 切换前断开旧通道连接，重置状态
        if (m_backendTestSocket->state() != QAbstractSocket::UnconnectedState) {
            m_backendTestSocket->abort();
            m_backendConnected = false;
            updateConnStatusBackend("未连接");
        }
        m_currentBackendChannelIndex = id;
        this->loadChannelBackendConfigToUI(projectId, id);
    });

    // === 后台通道：placeholder / 校验 / resetStyle / 网卡联动 / 测试连接 ===
    ui->le_backend_ip->setPlaceholderText("请输入IP地址");
    ui->le_backend_mask->setPlaceholderText("请输入子网掩码");
    ui->le_backend_gateway->setPlaceholderText("请输入网关");
    ui->le_backend_remoteip->setPlaceholderText("请输入后台IP地址");
    ui->le_backend_remoteport->setPlaceholderText("端口");
    ui->le_backend_timeout->setPlaceholderText("超时(秒)");

    QRegularExpression ipRegexBackend(
            "^(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)\\."
            "(25[0-5]|2[0-4]\\d|1\\d\\d|[1-9]?\\d)$");
    QRegularExpressionValidator *ipValidatorBackend = new QRegularExpressionValidator(ipRegexBackend, this);
    ui->le_backend_ip->setValidator(ipValidatorBackend);
    ui->le_backend_mask->setValidator(ipValidatorBackend);
    ui->le_backend_gateway->setValidator(ipValidatorBackend);
    ui->le_backend_remoteip->setValidator(ipValidatorBackend);

    QIntValidator *portValidatorBackend = new QIntValidator(1, 65535, this);
    ui->le_backend_remoteport->setValidator(portValidatorBackend);
    QIntValidator *timeoutValidatorBackend = new QIntValidator(1, 600, this);
    ui->le_backend_timeout->setValidator(timeoutValidatorBackend);

    auto resetStyleBackend = [](QLineEdit *le) {
        QObject::connect(le, &QLineEdit::textChanged, [le]() { le->setStyleSheet(""); });
    };
    QList<QLineEdit*> backendInputs = {
        ui->le_backend_ip, ui->le_backend_mask, ui->le_backend_gateway,
        ui->le_backend_remoteip, ui->le_backend_remoteport, ui->le_backend_timeout
    };
    for (auto le : backendInputs) resetStyleBackend(le);

    // 后台网卡下拉 + 联动
    ui->cmb_backend_netcard->addItems(WISCOM::NETWORK::getAllNetworkCards());
    connect(ui->cmb_backend_netcard, &QComboBox::currentTextChanged, this, &MainWindow::slot_backend_netcard_changed);

    if (!ui->cmb_backend_netcard->currentText().isEmpty())
        this->slot_backend_netcard_changed(ui->cmb_backend_netcard->currentText());

    // 61850 绑定网卡下拉
    ui->cmb_61850_netcard->addItems(WISCOM::NETWORK::getAllNetworkCards());
    connect(ui->cmb_61850_netcard, &QComboBox::currentTextChanged, this, &MainWindow::slot_61850_netcard_changed);

    // 61850 本机网络配置
    ui->le_61850_ip->setPlaceholderText("本机IP地址");
    ui->le_61850_mask->setPlaceholderText("子网掩码");
    ui->le_61850_gateway->setPlaceholderText("默认网关");
    ui->le_61850_ip->setValidator(ipValidator);
    ui->le_61850_mask->setValidator(ipValidator);
    ui->le_61850_gateway->setValidator(ipValidator);
    for (auto le : {ui->le_61850_ip, ui->le_61850_mask, ui->le_61850_gateway}) resetStyle(le);
    // 61850 远动信息配置
    ui->le_61850_remote_ip->setPlaceholderText("远动IP地址");
    ui->le_61850_remote_port->setPlaceholderText("102");
    ui->le_61850_timeout->setPlaceholderText("超时(ms)");
    ui->le_61850_remote_ip->setValidator(ipValidator);
    { QIntValidator *v = new QIntValidator(1, 65535, this); ui->le_61850_remote_port->setValidator(v); }
    { QIntValidator *v = new QIntValidator(100, 60000, this); ui->le_61850_timeout->setValidator(v); }
    for (auto le : {ui->le_61850_remote_ip, ui->le_61850_remote_port, ui->le_61850_timeout}) resetStyle(le);
    // 61850 端口校验
    ui->le_61850_port->setPlaceholderText("请输入端口号");
    QIntValidator *portValidator61850 = new QIntValidator(1, 65535, this);
    ui->le_61850_port->setValidator(portValidator61850);
    // 61850 通道切换
    {
        auto *g = new QButtonGroup(this);
        g->setExclusive(true);
        QAbstractButton *first = nullptr;
        for (int i = 1; i <= 4; ++i) {
            if (auto *b = findChild<QAbstractButton*>(QString("rdo_61850_channel%1").arg(i))) {
                g->addButton(b, i - 1);
                if (!first) first = b;
            }
        }
        if (first) { first->setChecked(true); m_current61850ChannelIndex = 0; }
        connect(g, &QButtonGroup::idClicked, this, [this](int id) {
            if (!DBManager::instance().isProjectOpen()) { m_current61850ChannelIndex = id; return; }
            int pid = DBManager::instance().currentProjectId();
            saveCurrentChannel61850Config(pid, m_current61850ChannelIndex);
            // 切换前断开旧通道连接，重置状态
            if (m_61850TestSocket && m_61850TestSocket->state() != QAbstractSocket::UnconnectedState) {
                m_61850TestSocket->abort();
                m_61850Connected = false;
                updateConnStatus61850("未连接");
            }
            m_current61850ChannelIndex = id;
            loadChannel61850ConfigToUI(pid, id);
        });
    }
    // 61850 测试连接
    m_61850TestSocket = new QTcpSocket(this);
    m_61850TestTimer  = new QTimer(this);
    m_61850TestTimer->setSingleShot(true);
    connect(m_61850TestSocket, &QTcpSocket::connected, this, &MainWindow::onTest61850Connected);
    connect(m_61850TestSocket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::errorOccurred),
            this, &MainWindow::onTest61850Error);
    connect(m_61850TestSocket, &QTcpSocket::readyRead, this, &MainWindow::onTest61850ReadyRead);
    connect(m_61850TestTimer, &QTimer::timeout, this, &MainWindow::onTest61850Timeout);
    connect(ui->btn_conntest_61850, &QPushButton::clicked, this, &MainWindow::slot_test_61850_connection);

    // 后台测试连接
    m_backendTestSocket = new QTcpSocket(this);
    m_backendTestTimer  = new QTimer(this);
    m_backendTestTimer->setSingleShot(true);
    connect(m_backendTestSocket, &QTcpSocket::connected, this, &MainWindow::onBackendTestConnected);
    connect(m_backendTestSocket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::errorOccurred),
            this, &MainWindow::onBackendTestError);
    connect(m_backendTestTimer, &QTimer::timeout, this, &MainWindow::onBackendTestTimeout);
    connect(ui->btn_conntest_backend, &QPushButton::clicked, this, &MainWindow::slot_test_backend_connection);

    // 连接断开时自动更新状态标签
    connect(m_testSocket, &QTcpSocket::disconnected, this, [this]() {
        m_104Connected = false;
        updateConnStatus104("未连接");
    });
    connect(m_backendTestSocket, &QTcpSocket::disconnected, this, [this]() {
        m_backendConnected = false;
        updateConnStatusBackend("未连接");
    });
    connect(m_61850TestSocket, &QTcpSocket::disconnected, this, [this]() {
        m_61850Connected = false;
        updateConnStatus61850("未连接");
    });

    // 连接监控定时器：每3秒检查一次 socket 状态，防止信号丢失
    auto *connMonitor = new QTimer(this);
    connect(connMonitor, &QTimer::timeout, this, [this]() {
        // 104
        if (m_104Connected && m_testSocket->state() != QAbstractSocket::ConnectedState) {
            m_104Connected = false;
            updateConnStatus104("未连接");
        }
        // 后台
        if (m_backendConnected && m_backendTestSocket->state() != QAbstractSocket::ConnectedState) {
            m_backendConnected = false;
            updateConnStatusBackend("未连接");
        }
        // 61850
        if (m_61850Connected && m_61850TestSocket->state() != QAbstractSocket::ConnectedState) {
            m_61850Connected = false;
            updateConnStatus61850("未连接");
        }
    });
    connMonitor->start(3000);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    return QWidget::eventFilter(watched, event);
}

void MainWindow::initPage4()
{
    ui->spl_simu104_bottom->setSizes(QList<int>() << 6000 << 6000);

    // ===== IEC104 Client =====
    m_104Client = new Iec104Client(this);
    connect(m_104Client, &Iec104Client::stateChanged,
            this, &MainWindow::onSimu104ClientStateChanged);
    connect(m_104Client, &Iec104Client::eventOccurred,
            this, &MainWindow::onSimu104ClientEvent);
    connect(m_104Client, &Iec104Client::yxDataReceived,
            this, &MainWindow::onSimu104YXReceived);
    connect(m_104Client, &Iec104Client::ycDataReceived,
            this, &MainWindow::onSimu104YCReceived);

    // ===== 104 点表 Model + Proxy =====
    m_simu104Model = new Simu104Model(this);
    m_simu104Proxy = new Simu104FilterProxy(this);
    m_simu104Proxy->setSourceModel(m_simu104Model);

    connect(m_simu104Model, &Simu104Model::pointChanged,
            this, [this](int ioa, const QString &val) {
        loadSimu104Events(QString("IOA=%1 值=%2").arg(ioa).arg(val));
    });

    // 总召结束后强制刷新视图
    connect(m_104Client, &Iec104Client::generalInterrogationComplete,
            this, [this]() {
        if (m_simu104Proxy){
            m_simu104Proxy->refresh();
            ui->tbw_simu_104->resizeColumnsToContents();
        }
    });

    ui->tbw_simu_104->setModel(m_simu104Proxy);
    ui->tbw_simu_104->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    connect(ui->tbw_simu_104, &QTableView::doubleClicked,
            this, &MainWindow::onSimu104TableDoubleClicked);

    // ===== 筛选栏 =====
    ui->cmb_simu104_type->addItems({"全部", "遥信", "遥测"});
    ui->cmb_simu104_ied->addItem("全部");

    connect(ui->le_simu104_search, &QLineEdit::textChanged,
            this, &MainWindow::onSimu104FilterChanged);
    connect(ui->cmb_simu104_type, &QComboBox::currentTextChanged,
            this, &MainWindow::onSimu104FilterChanged);
    connect(ui->cmb_simu104_ied, &QComboBox::currentTextChanged,
            this, &MainWindow::onSimu104FilterChanged);
    connect(ui->btn_simu104_query, &QPushButton::clicked,
            this, &MainWindow::onSimu104FilterChanged);
    connect(ui->btn_simu104_refresh, &QPushButton::clicked, this, [this]() {
        // 刷新 IP 标签
        updateSimu104IpLabels();

        if (m_currentProjectId > 0) {
            m_simu104Model->loadFromDB(m_currentProjectId);
            ui->tbw_simu_104->resizeColumnsToContents();

            // 更新 IED 下拉列表
            ui->cmb_simu104_ied->blockSignals(true);
            QString prevIed = ui->cmb_simu104_ied->currentText();
            ui->cmb_simu104_ied->clear();
            ui->cmb_simu104_ied->addItem("全部");
            for (const auto &name : m_simu104Model->uniqueIEDNames())
                ui->cmb_simu104_ied->addItem(name);
            // 尝试恢复之前的选择
            int idx = ui->cmb_simu104_ied->findText(prevIed);
            ui->cmb_simu104_ied->setCurrentIndex(idx >= 0 ? idx : 0);
            ui->cmb_simu104_ied->blockSignals(false);

            onSimu104FilterChanged();
        }
    });

    // ===== 事件日志右键菜单 =====
    ui->lw_simu104_events->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->lw_simu104_events, &QListWidget::customContextMenuRequested,
            this, [this](const QPoint &pos) {
        QMenu menu;
        QAction *actCopy = menu.addAction("复制");
        QAction *actClear = menu.addAction("清空");

        QAction *selected = menu.exec(ui->lw_simu104_events->viewport()->mapToGlobal(pos));
        if (selected == actCopy) {
            QListWidgetItem *item = ui->lw_simu104_events->itemAt(pos);
            if (item) {
                QApplication::clipboard()->setText(item->text());
            }
        } else if (selected == actClear) {
            ui->lw_simu104_events->clear();
        }
    });

    // ===== 连接按钮 =====
    connect(ui->btn_simu104_connect, &QPushButton::clicked,
            this, &MainWindow::onSimu104Connect);
    connect(ui->btn_simu104_disconnect, &QPushButton::clicked,
            this, &MainWindow::onSimu104Disconnect);
    connect(ui->btn_simu104_reconnect, &QPushButton::clicked,
            this, &MainWindow::onSimu104Reconnect);

    // ===== 104 操作按钮 =====
    connect(ui->btn_simu104_gi, &QPushButton::clicked,
            this, &MainWindow::onSimu104GI);
    connect(ui->btn_simu104_timesync, &QPushButton::clicked,
            this, &MainWindow::onSimu104TimeSync);
    connect(ui->btn_simu104_testframe, &QPushButton::clicked,
            this, &MainWindow::onSimu104TestFrame);
    connect(ui->btn_simu104_reset, &QPushButton::clicked,
            this, &MainWindow::onSimu104LinkReset);

    // ===== 遥控按钮 =====
    connect(ui->btn_simu104_yk_preset, &QPushButton::clicked,
            this, &MainWindow::onSimu104RCPreset);
    connect(ui->btn_simu104_yk_exec, &QPushButton::clicked,
            this, &MainWindow::onSimu104RCExec);

    // ===== 遥调按钮 =====
    connect(ui->btn_simu104_yt_preset, &QPushButton::clicked,
            this, &MainWindow::onSimu104YTPreset);
    connect(ui->btn_simu104_yt_exec, &QPushButton::clicked,
            this, &MainWindow::onSimu104YTExec);

    // ===== IEC61850 Server =====
    m_61850Server = new Iec61850Server(this);

    connect(m_61850Server, &Iec61850Server::stateChanged,
            this, &MainWindow::onSimu61850ServerStateChanged);
    connect(m_61850Server, &Iec61850Server::clientConnected,
            this, &MainWindow::onSimu61850ClientConnected);
    connect(m_61850Server, &Iec61850Server::clientDisconnected,
            this, &MainWindow::onSimu61850ClientDisconnected);
    connect(m_61850Server, &Iec61850Server::reportSent,
            this, &MainWindow::onSimu61850ReportSent);
    connect(m_61850Server, &Iec61850Server::eventOccurred,
            this, &MainWindow::loadSimu61850Events);

    // ===== 61850 点表 Model + Proxy =====
    m_simu61850Model = new Simu61850Model(this);
    m_simu61850Proxy = new Simu61850FilterProxy(this);
    m_simu61850Proxy->setSourceModel(m_simu61850Model);

    // 数据变化 → 触发 Report
    connect(m_simu61850Model, &Simu61850Model::pointChanged,
            this, &MainWindow::onSimu61850PointChanged);

    // ===== 61850 信号连接 + 视图配置 =====
    connectSimu61850Signals();

    // ===== 自动模拟定时器 =====
    m_61850AutoTimer = new QTimer(this);
    m_61850AutoTimer->setInterval(1000);
    connect(m_61850AutoTimer, &QTimer::timeout,
            this, &MainWindow::onSimu61850AutoTick);
}

// ================= A网模拟 Slots =================

void MainWindow::onSimu104Connect()
{
    if (!m_104Client) return;
    // 进入连接前刷新 IP 标签
    updateSimu104IpLabels();

    // 从通道配置读取远动地址
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    Channel104Config cfg = DBManager::instance().loadChannel104Config(projectId, m_currentChannelIndex + 1);
    if (cfg.remoteIp.isEmpty() || cfg.remotePort <= 0) {
        QMessageBox::warning(this, "连接", "请先在通道建立页配置远动IP和端口！");
        return;
    }

    // 连接前预加载点表，避免总召数据找不到对应行而被丢弃
    if (m_currentProjectId > 0 && m_simu104Model)
        m_simu104Model->loadFromDB(m_currentProjectId);

    m_104Client->connectTo(cfg.remoteIp, cfg.remotePort);
}

void MainWindow::onSimu104Disconnect()
{
    if (m_104Client)
        m_104Client->disconnect();
}

void MainWindow::onSimu104Reconnect()
{
    if (m_104Client)
        m_104Client->reconnect();
}

void MainWindow::onSimu104GI()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::warning(this, "提示", "请先建立104连接");
        return;
    }
    m_104Client->sendGeneralInterrogation();
}

void MainWindow::onSimu104TimeSync()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::warning(this, "提示", "请先建立104连接");
        return;
    }
    m_104Client->sendClockSync();
}

void MainWindow::onSimu104TestFrame()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::warning(this, "提示", "请先建立104连接");
        return;
    }
    m_104Client->sendTestFrame();
}

void MainWindow::onSimu104LinkReset()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::warning(this, "提示", "请先建立104连接");
        return;
    }
    m_104Client->sendLinkReset();
}

void MainWindow::onSimu104RCPreset()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::information(this, "遥控", "请先建立104连接");
        return;
    }
    bool ok = false;
    int ioa = ui->le_simu104_yk_ioa->text().toInt(&ok);
    if (!ok || ioa <= 0 || ioa > 65535) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控IOA（1-65535）");
        return;
    }
    m_104Client->sendRemoteSelect(static_cast<quint16>(ioa));
    loadSimu104Events(QString("遥控预置 IOA=%1").arg(ioa));
}

void MainWindow::onSimu104RCExec()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::information(this, "遥控", "请先建立104连接");
        return;
    }
    bool ok = false;
    int ioa = ui->le_simu104_yk_ioa->text().toInt(&ok);
    if (!ok || ioa <= 0 || ioa > 65535) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控IOA（1-65535）");
        return;
    }
    m_104Client->sendRemoteExecute(static_cast<quint16>(ioa));
    loadSimu104Events(QString("遥控执行 IOA=%1").arg(ioa));
}

void MainWindow::onSimu104YTPreset()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::information(this, "遥调", "请先建立104连接");
        return;
    }
    bool ok = false;
    int ioa = ui->le_simu104_yt_ioa->text().toInt(&ok);
    if (!ok || ioa <= 0 || ioa > 65535) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调IOA（1-65535）");
        return;
    }
    float value = static_cast<float>(ui->sp_simu104_control_val->value());
    m_104Client->sendSetpointCommand(static_cast<quint16>(ioa), value);
    loadSimu104Events(QString("遥调预置 IOA=%1 值=%2").arg(ioa).arg(value));
}

void MainWindow::onSimu104YTExec()
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::information(this, "遥调", "请先建立104连接");
        return;
    }
    bool ok = false;
    int ioa = ui->le_simu104_yt_ioa->text().toInt(&ok);
    if (!ok || ioa <= 0 || ioa > 65535) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调IOA（1-65535）");
        return;
    }
    float value = static_cast<float>(ui->sp_simu104_control_val->value());
    m_104Client->sendSetpointCommand(static_cast<quint16>(ioa), value);
    loadSimu104Events(QString("遥调执行 IOA=%1 值=%2").arg(ioa).arg(value));
}


void MainWindow::onSimu104TableDoubleClicked(const QModelIndex &index)
{
    if (!m_104Client || !m_104Client->isConnected()) {
        QMessageBox::information(this, "104模拟",
            QString::fromUtf8("请先在状态栏点击「连接」，建立104通信后再双击发送数据。"));
        return;
    }

    int row = m_simu104Proxy->mapToSource(index).row();
    const auto &pt = m_simu104Model->pointAt(row);

    if (pt.pointType == 1) {
        // 遥信
        bool on = false;
        if (Simu104SendDialog::sendYX(this, pt.ioa, on)) {
            m_104Client->sendYX(pt.ioa, on);
            m_simu104Model->updateYXValue(pt.ioa, on);
        }
    } else if (pt.pointType == 2) {
        // 遥测
        float value = 0.0f;
        if (Simu104SendDialog::sendYC(this, pt.ioa, value)) {
            m_104Client->sendYC(pt.ioa, value);
            m_simu104Model->updateYCValue(pt.ioa, value);
        }
    }
}

void MainWindow::onSimu104ClientEvent(const QString &event)
{
    loadSimu104Events(event);
}

void MainWindow::onSimu104ClientStateChanged(Iec104Client::ConnState state)
{
    updateSimu104ConnStatus(state);
}

void MainWindow::onSimu104YXReceived(quint16 ioa, bool value, quint8 quality)
{
    m_simu104Model->updateYXValue(ioa, value, quality);
}

void MainWindow::onSimu104YCReceived(quint16 ioa, float value, quint8 quality)
{
    m_simu104Model->updateYCValue(ioa, value, quality);
}

void MainWindow::onSimu104FilterChanged()
{
    if (!m_simu104Proxy) return;

    // 搜索文本
    m_simu104Proxy->setSearchText(ui->le_simu104_search->text());

    // 类型筛选
    QString typeText = ui->cmb_simu104_type->currentText();
    int typeFilter = 0; // 全部
    if (typeText == "遥信") typeFilter = 1;
    else if (typeText == "遥测") typeFilter = 2;
    m_simu104Proxy->setTypeFilter(typeFilter);

    // IED 筛选
    m_simu104Proxy->setIEDFilter(ui->cmb_simu104_ied->currentText());
}

// ================= UI 更新 =================

/// 从 DB 加载当前 104 通道配置并更新 IP 标签
void MainWindow::updateSimu104IpLabels()
{
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    Channel104Config cfg = DBManager::instance().loadChannel104Config(projectId, m_currentChannelIndex + 1);

    if (ui->lbl_simu104_ip)
        ui->lbl_simu104_ip->setText(cfg.ip.isEmpty() ? "---" : cfg.ip);
    if (ui->lbl_simu104_remoteip)
        ui->lbl_simu104_remoteip->setText(cfg.remoteIp.isEmpty() ? "---" : cfg.remoteIp);
}

void MainWindow::updateSimu104ConnStatus(Iec104Client::ConnState state)
{
    if (!ui->lbl_simu104_connstatus) return;

    switch (state) {
    case Iec104Client::Connected:
        ui->lbl_simu104_connstatus->setText("● 已连接");
        ui->lbl_simu104_connstatus->setStyleSheet("color: green; font-weight: bold;");
        break;
    case Iec104Client::Connecting:
        ui->lbl_simu104_connstatus->setText("● 连接中...");
        ui->lbl_simu104_connstatus->setStyleSheet("color: orange; font-weight: bold;");
        break;
    case Iec104Client::Disconnected:
        ui->lbl_simu104_connstatus->setText("● 已断开");
        ui->lbl_simu104_connstatus->setStyleSheet("color: red; font-weight: bold;");
        break;
    }
}

void MainWindow::loadSimu104Events(const QString &event)
{
    if (!ui->lw_simu104_events) return;
    QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss");
    ui->lw_simu104_events->addItem(QString("[%1] %2").arg(timestamp, event));
    // 事件列表上限1000条，自动清理旧记录
    if (ui->lw_simu104_events->count() > 1000) {
        ui->lw_simu104_events->blockSignals(true);
        while (ui->lw_simu104_events->count() > 900)
            delete ui->lw_simu104_events->takeItem(0);
        ui->lw_simu104_events->blockSignals(false);
    }
    ui->lw_simu104_events->scrollToBottom();
}

// ====================================================================
// B网模拟（IEC61850）实现
// ====================================================================

void MainWindow::connectSimu61850Signals()
{
    // IED 模型创建并绑定到 UI 中的 QTreeView
    m_61850IedModel = new QStandardItemModel(ui->tv_61850_ied);
    m_61850IedModel->setHorizontalHeaderLabels({"IED名称", "状态"});
    ui->tv_61850_ied->setModel(m_61850IedModel);
    ui->tv_61850_ied->setHeaderHidden(true);

    // 点表模型绑定
    ui->tbv_61850->setModel(m_simu61850Proxy);
    ui->tbv_61850->verticalHeader()->setVisible(false);
    ui->tbv_61850->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbv_61850->horizontalHeader()->setStretchLastSection(true);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColName, 120);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColIED, 80);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColLN, 70);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColFC, 40);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColRef, 180);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColType, 50);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColValue, 70);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColSimValue, 70);
    ui->tbv_61850->setColumnWidth(Simu61850Model::ColQuality, 50);

    // 过滤下拉初始项
    ui->cmb_61850_ied->addItem("全部");
    ui->cmb_61850_type->addItems({"全部", "遥信", "遥测"});
    ui->cmb_61850_fc->addItem("全部");

    // Splitter 拉伸比
    ui->spl_61850_main->setStretchFactor(0, 1);
    ui->spl_61850_main->setStretchFactor(1, 3);
    ui->spl_61850_bottom->setStretchFactor(0, 1);
    ui->spl_61850_bottom->setStretchFactor(1, 2);

    // ===== 信号连接 =====
    connect(ui->btn_61850_start, &QPushButton::clicked, this, &MainWindow::onSimu61850Start);
    connect(ui->btn_61850_stop, &QPushButton::clicked, this, &MainWindow::onSimu61850Stop);
    connect(ui->btn_61850_reload, &QPushButton::clicked, this, &MainWindow::onSimu61850ReloadSCD);
    connect(ui->tbv_61850, &QTableView::doubleClicked, this, &MainWindow::onSimu61850TableDoubleClicked);
    connect(ui->btn_61850_query, &QPushButton::clicked, this, &MainWindow::onSimu61850FilterChanged);
    connect(ui->btn_61850_refresh, &QPushButton::clicked, this, [this]() {
        if (m_currentProjectId > 0 && m_simu61850Model) {
            m_simu61850Model->loadFromDB(m_currentProjectId);
            populateIedTree();
            onSimu61850FilterChanged();
        }
    });

    // 服务错误信号
    if (m_61850Server) {
        connect(m_61850Server, &Iec61850Server::errorOccurred,
                this, [this](const QString &err) {
            loadSimu61850Events("错误: " + err);
        });
    }
    connect(ui->btn_61850_clear_events, &QPushButton::clicked, this, &MainWindow::onSimu61850ClearEvents);
    connect(ui->tv_61850_ied, &QTreeView::clicked, this, &MainWindow::onSimu61850IedClicked);

    // 过滤栏信号
    connect(ui->cmb_61850_ied, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &MainWindow::onSimu61850FilterChanged);
    connect(ui->cmb_61850_type, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &MainWindow::onSimu61850FilterChanged);
    connect(ui->cmb_61850_fc, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &MainWindow::onSimu61850FilterChanged);
    connect(ui->le_61850_search, &QLineEdit::textChanged, this, &MainWindow::onSimu61850FilterChanged);
    connect(ui->le_61850_ied_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (!m_61850IedModel) return;
        for (int i = 0; i < m_61850IedModel->rowCount(); ++i) {
            auto *item = m_61850IedModel->item(i);
            ui->tv_61850_ied->setRowHidden(i, QModelIndex(), !text.isEmpty() &&
                !item->text().toLower().contains(text.toLower()));
        }
    });

    // 表格右键菜单
    ui->tbv_61850->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->tbv_61850, &QTreeView::customContextMenuRequested,
            this, &MainWindow::onSimu61850TableContextMenu);

    // 批量操作
    connect(ui->btn_61850_reset_yx, &QPushButton::clicked, this, &MainWindow::onSimu61850ResetAllYX);
    connect(ui->btn_61850_reset_all, &QPushButton::clicked, this, &MainWindow::onSimu61850ResetAllValues);
    connect(ui->btn_61850_send_all, &QPushButton::clicked, this, [this]() {
        if (!m_simu61850Model || !m_61850Server || !m_61850Server->isRunning()) return;
        for (int i = 0; i < m_simu61850Model->pointCount(); ++i) {
            const auto &pt = m_simu61850Model->pointAt(i);
            m_61850Server->onDataChanged(pt.iedName, pt.reference, pt.currentValue, pt.quality);
        }
        loadSimu61850Events("全部发送");
    });

    // 自动模拟
    connect(ui->btn_61850_auto_start, &QPushButton::clicked, this, &MainWindow::onSimu61850AutoStart);
    connect(ui->btn_61850_auto_stop, &QPushButton::clicked, this, &MainWindow::onSimu61850AutoStop);
}

// ================= IED 树填充 =================
void MainWindow::populateIedTree()
{
    if (!m_61850IedModel || !m_simu61850Model) return;

    m_61850IedModel->clear();
    m_61850IedModel->setHorizontalHeaderLabels({"IED名称", "状态"});

    auto ieds = m_simu61850Model->uniqueIEDNames();
    for (const auto &ied : ieds) {
        auto *item = new QStandardItem(ied);
        item->setEditable(false);
        auto *statusItem = new QStandardItem("运行");
        statusItem->setEditable(false);
        statusItem->setForeground(QBrush(Qt::darkGreen));
        m_61850IedModel->appendRow({item, statusItem});
    }

    // 更新 IED 过滤下拉
    auto *cmbIed = ui->cmb_61850_ied;
    if (cmbIed) {
        cmbIed->blockSignals(true);
        QString prev = cmbIed->currentText();
        cmbIed->clear();
        cmbIed->addItem("全部");
        for (const auto &ied : ieds)
            cmbIed->addItem(ied);
        int idx = cmbIed->findText(prev);
        cmbIed->setCurrentIndex(idx >= 0 ? idx : 0);
        cmbIed->blockSignals(false);
    }

    // 更新 FC 过滤下拉
    auto *cmbFc = ui->cmb_61850_fc;
    if (cmbFc) {
        cmbFc->blockSignals(true);
        QString prev = cmbFc->currentText();
        cmbFc->clear();
        cmbFc->addItem("全部");
        for (const auto &fc : m_simu61850Model->uniqueFCs())
            cmbFc->addItem(fc);
        int idx = cmbFc->findText(prev);
        cmbFc->setCurrentIndex(idx >= 0 ? idx : 0);
        cmbFc->blockSignals(false);
    }
}

// ================= 61850 UI 更新 =================
void MainWindow::updateSimu61850StatusBar()
{
    auto *lbl = ui->lbl_61850_status;
    if (!lbl || !m_61850Server) return;

    switch (m_61850Server->state()) {
    case Iec61850Server::Running:
        lbl->setText("● 运行中");
        lbl->setStyleSheet("color: green; font-weight: bold;");
        break;
    case Iec61850Server::Starting:
        lbl->setText("● 启动中...");
        lbl->setStyleSheet("color: orange; font-weight: bold;");
        break;
    case Iec61850Server::Stopped:
        lbl->setText("● 已停止");
        lbl->setStyleSheet("color: red; font-weight: bold;");
        break;
    }
}

void MainWindow::updateSimu61850StatsBar()
{
    auto *lbl = ui->lbl_61850_stats;
    if (!lbl || !m_61850Server) return;

    QString scdFile = "---";
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    if (projectId > 0) {
        QSqlQuery q;
        q.prepare("SELECT scd_file FROM project WHERE id = ?");
        q.addBindValue(projectId);
        if (q.exec() && q.next())
            scdFile = QFileInfo(q.value(0).toString()).fileName();
    }

    int iedCount = m_simu61850Model ? m_simu61850Model->uniqueIEDNames().size() : 0;

    QString stats = QString("SCD：%1   IED：%2   Client：%3   Report：%4   GOOSE：%5")
        .arg(scdFile)
        .arg(iedCount)
        .arg(m_61850Server->clientCount())
        .arg(m_61850Server->reportCount())
        .arg(m_61850Server->gooseCount());
    lbl->setText(stats);
}

void MainWindow::loadSimu61850Events(const QString &event)
{
    auto *lw = ui->lw_61850_events;
    if (!lw) return;
    QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss");
    lw->addItem(QString("[%1] %2").arg(timestamp, event));
    // 事件列表上限1000条，批量清理
    if (lw->count() > 1000) {
        lw->blockSignals(true);
        while (lw->count() > 900)
            delete lw->takeItem(0);
        lw->blockSignals(false);
    }
    lw->scrollToBottom();
}

// ================= 61850 Slots =================
void MainWindow::onSimu61850Start()
{
    if (!m_61850Server) return;

    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    QString netcard;
    int mmsPort = 102;
    {
        QSqlQuery q;
        q.prepare("SELECT netcard, mms_port FROM protocol_61850_config WHERE project_id = ?");
        q.addBindValue(projectId);
        if (q.exec() && q.next()) {
            netcard = q.value(0).toString();
            mmsPort = q.value(1).toInt();
        }
    }
    QString ip;
    if (!netcard.isEmpty()) {
        WISCOM::NETWORK::NetcardInfo nci = WISCOM::NETWORK::getNetcardInfoByName(netcard);
        if (nci.valid) {
            ip = nci.ip;
        } else {
            loadSimu61850Events(QString("警告: 网卡 %1 未找到或无有效IP，将绑定 0.0.0.0").arg(netcard));
        }
    }
    if (ip.isEmpty()) ip = "0.0.0.0";
    int port = mmsPort > 0 ? mmsPort : 102;

    // 加载点表
    if (m_currentProjectId > 0 && m_simu61850Model) {
        m_simu61850Model->loadFromDB(m_currentProjectId);
        populateIedTree();
        onSimu61850FilterChanged();
    }

    if (m_simu61850Model)
        m_61850Server->setPointModel(m_simu61850Model);
    if (!m_61850Server->startServer(ip, port)) {
        QMessageBox::warning(this, "61850服务",
            QString("61850服务启动失败！\n绑定IP: %1  端口: %2\n请检查网卡IP和端口配置。").arg(ip).arg(port));
    }
    updateSimu61850StatusBar();
    updateSimu61850StatsBar();
}

void MainWindow::onSimu61850Stop()
{
    if (m_61850AutoTimer) m_61850AutoTimer->stop();
    m_61850AutoRow = -1;
    if (m_61850Server)
        m_61850Server->stopServer();
    updateSimu61850StatusBar();
    updateSimu61850StatsBar();
}

void MainWindow::onSimu61850ReloadSCD()
{
    if (m_currentProjectId > 0 && m_simu61850Model) {
        if (m_61850AutoTimer) m_61850AutoTimer->stop();
        m_61850AutoRow = -1;
        m_simu61850Model->loadFromDB(m_currentProjectId);
        populateIedTree();
        onSimu61850FilterChanged();
        loadSimu61850Events("SCD 数据已重新加载");
    }
}

void MainWindow::onSimu61850TableDoubleClicked(const QModelIndex &index)
{
    if (!m_simu61850Model || !m_61850Server || !m_61850Server->isRunning()) {
        QMessageBox::information(this, "61850模拟",
            "请先启动61850服务！");
        return;
    }

    int row = m_simu61850Proxy->mapToSource(index).row();
    const auto &pt = m_simu61850Model->pointAt(row);

    if (pt.pointType == 1) {
        // 遥信变位
        m_simu61850Model->toggleYX(row);
    } else if (pt.pointType == 2) {
        // 遥测：弹出输入框
        bool ok;
        double val = QInputDialog::getDouble(this, "发送遥测",
            QString("Reference: %1\n当前值: %2").arg(pt.reference)
            .arg(pt.currentValue.toDouble()),
            pt.currentValue.toDouble(), -100000, 100000, 2, &ok);
        if (ok) {
            m_simu61850Model->setYCSimValue(row, val);
        }
    }
}

void MainWindow::onSimu61850TableContextMenu(const QPoint &pos)
{
    if (!m_simu61850Model) return;

    QModelIndex index = ui->tbv_61850->indexAt(pos);
    if (!index.isValid()) return;

    int row = m_simu61850Proxy->mapToSource(index).row();
    const auto &pt = m_simu61850Model->pointAt(row);

    QMenu menu(this);
    QAction *actChange = nullptr;

    if (pt.pointType == 1) {
        // 遥信点 → 变位
        actChange = menu.addAction(QString("变位  %1").arg(pt.reference));
    } else if (pt.pointType == 2) {
        // 遥测点 → 赋值
        actChange = menu.addAction(QString("赋值  %1").arg(pt.reference));
    }

    if (!actChange) return;

    QAction *selected = menu.exec(ui->tbv_61850->viewport()->mapToGlobal(pos));
    if (!selected) return;

    if (pt.pointType == 1) {
        m_simu61850Model->toggleYX(row);
        loadSimu61850Events(QString("变位 %1").arg(pt.reference));
    } else if (pt.pointType == 2) {
        bool ok;
        double val = QInputDialog::getDouble(this, "遥测赋值",
            QString("Reference: %1\n当前值: %2").arg(pt.reference)
            .arg(pt.currentValue.toDouble()),
            pt.currentValue.toDouble(), -100000, 100000, 2, &ok);
        if (ok) {
            m_simu61850Model->setYCSimValue(row, val);
            loadSimu61850Events(QString("遥测 %1 = %2").arg(pt.reference).arg(val));
        }
    }
}

void MainWindow::onSimu61850FilterChanged()
{
    if (!m_simu61850Proxy) return;

    auto *leSearch = ui->le_61850_search;
    auto *cmbType = ui->cmb_61850_type;
    auto *cmbIed = ui->cmb_61850_ied;
    auto *cmbFc = ui->cmb_61850_fc;

    if (leSearch) m_simu61850Proxy->setSearchText(leSearch->text());

    if (cmbType) {
        int typeFilter = 0;
        if (cmbType->currentText() == "遥信") typeFilter = 1;
        else if (cmbType->currentText() == "遥测") typeFilter = 2;
        m_simu61850Proxy->setTypeFilter(typeFilter);
    }

    if (cmbIed) m_simu61850Proxy->setIEDFilter(cmbIed->currentText());
    if (cmbFc) m_simu61850Proxy->setFCFilter(cmbFc->currentText());

    updateSimu61850StatsBar();
}

void MainWindow::onSimu61850ClearEvents()
{
    auto *lw = ui->lw_61850_events;
    if (lw) lw->clear();
}

void MainWindow::onSimu61850IedClicked(const QModelIndex &index)
{
    if (!m_61850IedModel || !m_simu61850Proxy) return;

    // 始终取第0列（IED名称），避免点击"状态"列时误取
    QModelIndex nameIndex = m_61850IedModel->index(index.row(), 0);
    QString iedName = m_61850IedModel->data(nameIndex, Qt::DisplayRole).toString();
    if (iedName.isEmpty()) return;

    // 过滤该 IED 的点
    m_simu61850Proxy->setIEDFilter(iedName);

    // 更新 IED 下拉
    auto *cmbIed = ui->cmb_61850_ied;
    if (cmbIed) {
        int idx = cmbIed->findText(iedName);
        if (idx >= 0) cmbIed->setCurrentIndex(idx);
    }

    loadSimu61850Events(QString("选中 IED: %1").arg(iedName));
}

void MainWindow::onSimu61850ServerStateChanged(Iec61850Server::ServerState state)
{
    updateSimu61850StatusBar();
    updateSimu61850StatsBar();
}

void MainWindow::onSimu61850ClientConnected(const QString &ip)
{
    updateSimu61850StatsBar();
    loadSimu61850Events(QString("Client 连接: %1").arg(ip));
}

void MainWindow::onSimu61850ClientDisconnected(const QString &ip)
{
    updateSimu61850StatsBar();
    loadSimu61850Events(QString("Client 断开: %1").arg(ip));
}

void MainWindow::onSimu61850ReportSent(const QString &ied, const QString &ref)
{
    updateSimu61850StatsBar();
}

void MainWindow::onSimu61850PointChanged(const QString &ied, const QString &ref,
                                         const QVariant &value, quint8 quality)
{
    if (m_61850Server && m_61850Server->isRunning()) {
        m_61850Server->onDataChanged(ied, ref, value, quality);
    }

    QString valStr;
    if (value.userType() == QMetaType::Bool)
        valStr = value.toBool() ? "合" : "分";
    else
        valStr = QString::number(value.toDouble(), 'f', 2);

    loadSimu61850Events(QString("%1 [%2] = %3").arg(ied, ref, valStr));
}

// ================= 自动模拟 =================
void MainWindow::onSimu61850AutoStart()
{
    auto *rbPeriodic = ui->rb_61850_periodic;
    auto *rbRandom = ui->rb_61850_random;
    auto *rbSine = ui->rb_61850_sine;
    auto *lePeriod = ui->le_61850_period;
    auto *leStep = ui->le_61850_step;
    auto *leMin = ui->le_61850_min;
    auto *leMax = ui->le_61850_max;

    if (!m_simu61850Model || !m_simu61850Proxy) return;

    // 检查服务是否运行
    if (!m_61850Server || !m_61850Server->isRunning()) {
        QMessageBox::information(this, "自动模拟", "请先启动61850服务！");
        return;
    }

    bool autoMode = (rbPeriodic && rbPeriodic->isChecked()) ||
                    (rbRandom && rbRandom->isChecked()) ||
                    (rbSine && rbSine->isChecked());
    if (!autoMode) return;

    // 获取当前选中的行
    auto *tableView = ui->tbv_61850;
    if (!tableView || !tableView->selectionModel()) return;
    QModelIndexList sel = tableView->selectionModel()->selectedRows();
    if (sel.isEmpty()) {
        QMessageBox::information(this, "自动模拟", "请先在表格中选择一个遥测点！");
        return;
    }

    int sourceRow = m_simu61850Proxy->mapToSource(sel.first()).row();
    const auto &pt = m_simu61850Model->pointAt(sourceRow);
    if (pt.pointType != 2) {
        QMessageBox::information(this, "自动模拟", "请选择遥测点！");
        return;
    }

    m_61850AutoRow = sourceRow;
    m_61850AutoTick = 0;

    // 校验参数，防止空字符串或非法值
    m_61850AutoStep = (leStep && !leStep->text().isEmpty()) ? leStep->text().toDouble() : 1.0;
    m_61850AutoMin  = (leMin  && !leMin->text().isEmpty())  ? leMin->text().toDouble()  : 0.0;
    m_61850AutoMax  = (leMax  && !leMax->text().isEmpty())  ? leMax->text().toDouble()  : 300.0;
    if (m_61850AutoMin >= m_61850AutoMax) m_61850AutoMax = m_61850AutoMin + 1.0;
    if (qFuzzyIsNull(m_61850AutoStep)) m_61850AutoStep = 1.0;

    int period = 1000;
    if (lePeriod && !lePeriod->text().isEmpty()) period = lePeriod->text().toInt();
    if (period <= 0) period = 1000;
    m_61850AutoTimer->setInterval(period);
    m_61850AutoTimer->start();

    loadSimu61850Events(QString("开始自动模拟: %1").arg(pt.reference));
}

void MainWindow::onSimu61850AutoStop()
{
    if (m_61850AutoTimer && m_61850AutoTimer->isActive())
        m_61850AutoTimer->stop();
    m_61850AutoRow = -1;
    m_61850AutoTick = 0;
    loadSimu61850Events("停止自动模拟");
}

void MainWindow::onSimu61850AutoTick()
{
    if (m_61850AutoRow < 0 || !m_simu61850Model) return;

    // 校验行号有效性
    if (m_61850AutoRow >= m_simu61850Model->pointCount()) {
        m_61850AutoTimer->stop();
        m_61850AutoRow = -1;
        return;
    }

    auto *rbRandom = ui->rb_61850_random;
    auto *rbSine = ui->rb_61850_sine;

    double cur = m_simu61850Model->pointAt(m_61850AutoRow).currentValue.toDouble();
    double next = cur;

    if (rbRandom && rbRandom->isChecked()) {
        // 随机变化
        double range = m_61850AutoMax - m_61850AutoMin;
        next = m_61850AutoMin + QRandomGenerator::global()->generateDouble() * range;
    } else if (rbSine && rbSine->isChecked()) {
        // 正弦变化
        double mid = (m_61850AutoMax + m_61850AutoMin) / 2.0;
        double amp = (m_61850AutoMax - m_61850AutoMin) / 2.0;
        next = mid + amp * qSin(m_61850AutoTick * 0.1);
        m_61850AutoTick++;
    } else {
        // 周期递增
        next = cur + m_61850AutoStep;
        if (next > m_61850AutoMax) next = m_61850AutoMin;
    }

    m_simu61850Model->setYCSimValue(m_61850AutoRow, next);
}

// ================= 批量操作 =================
void MainWindow::onSimu61850ResetAllYX()
{
    if (m_simu61850Model) {
        m_simu61850Model->resetAllYX();
        loadSimu61850Events("全部遥信复位");
    }
}

void MainWindow::onSimu61850ResetAllValues()
{
    if (m_simu61850Model) {
        m_simu61850Model->resetAllValues();
        loadSimu61850Events("全部恢复默认值");
    }
}

void MainWindow::refreshDataVerifyTable(){
    ui->tbw_dataverify->setRowCount(0);

    if (!DBManager::instance().isProjectOpen() || m_currentProjectId <= 0) {
        qDebug() << "No project open.";
        return;
    }

    auto masterPts = DBManager::instance().loadAllMasterPoints();
    auto rcdPts    = DBManager::instance().loadAllRcdPoints();
    auto scdPts    = DBManager::instance().loadAllScdPoints();

    refreshDataVerifyTable(masterPts, rcdPts, scdPts);
}

void MainWindow::refreshDataVerifyTable(const QVector<MasterPointRecord> &masterPts,
                                        const QVector<RcdPointRecord> &rcdPts,
                                        const QVector<ScdPointRecord> &scdPts){
    ui->tbw_dataverify->setRowCount(0);

    if (masterPts.isEmpty() && rcdPts.isEmpty()) {
        qDebug() << "No master or RCD data.";
        return;
    }

    // 2. 建立索引：RCD pointNo → RcdPointRecord（按类型分开）
    QMap<int, RcdPointRecord> rcdByNo_yx, rcdByNo_yc;
    for (const auto &r : rcdPts) {
        if (r.pointType == 1) rcdByNo_yx[r.pointNo] = r;
        else rcdByNo_yc[r.pointNo] = r;
    }

    // 3. 建立索引：SCD reference → ScdPointRecord
    QMap<QString, ScdPointRecord> scdByRef;
    for (const auto &s : scdPts)
        scdByRef[s.reference] = s;

    auto typeToString = [](int type) -> QString {
        switch (type) {
            case 1: return "遥信";
            case 2: return "遥测";
            case 3: return "遥控";
            case 4: return "遥调";
            default: return QString("未知(%1)").arg(type);
        }
    };

    // ---- RCD ↔ SCD 引用匹配策略 ----
    // 参考: src/docs/匹配策略.md
    auto findScdByRcdRef = [&](const QString &rcdRef) -> ScdPointRecord {
        ScdPointRecord empty;
        if (rcdRef.isEmpty()) return empty;

        // 策略 1: 精确匹配
        {
            auto it = scdByRef.find(rcdRef);
            if (it != scdByRef.end()) return it.value();
        }

        // 策略 2: 归一化匹配 — 将第 3 个 $ 后的 $ 替换为 .
        if (rcdRef.contains('$') && rcdRef.count('$') > 3) {
            int pos = -1;
            for (int i = 0; i < 3; ++i)
                pos = rcdRef.indexOf('$', pos + 1);
            QString norm = rcdRef.left(pos) + '$'
                         + rcdRef.mid(pos + 1).replace('$', '.');
            if (norm != rcdRef) {
                auto it = scdByRef.find(norm);
                if (it != scdByRef.end()) return it.value();
            }
        }

        // 策略 3: 前缀匹配 — 遍历 SCD 用 startsWith
        if (rcdRef.contains('$')) {
            QStringList parts = rcdRef.split('$');
            if (parts.size() >= 3) {
                // 3a: IED/LD$FC$DO.首子属性（精确）
                if (parts.size() >= 4 && !parts[3].isEmpty()) {
                    QString prefix = parts[0] + '$' + parts[1] + '$' + parts[2]
                                     + '.' + parts[3];
                    for (auto i = scdByRef.constBegin(); i != scdByRef.constEnd(); ++i)
                        if (i.key().startsWith(prefix))
                            return i.value();
                }
                // 3b: IED/LD$FC$DO（宽泛 — 可能误匹配同 DO 下其他子属性）
                QString base = parts[0] + '$' + parts[1] + '$' + parts[2];
                for (auto i = scdByRef.constBegin(); i != scdByRef.constEnd(); ++i)
                    if (i.key().startsWith(base))
                        return i.value();
            }
        }
        return empty;
    };

    // 填充一行
    auto addRow = [&](int pointNo, const QString &pointName, int pointType,
                       const RcdPointRecord &rcd, const ScdPointRecord &scd) {
        int row = ui->tbw_dataverify->rowCount();
        ui->tbw_dataverify->insertRow(row);
        ui->tbw_dataverify->setItem(row, 0, new QTableWidgetItem(QString::number(pointNo)));
        ui->tbw_dataverify->setItem(row, 1, new QTableWidgetItem(pointName));
        int ptType = scd.pointType > 0 ? scd.pointType : pointType;
        ui->tbw_dataverify->setItem(row, 2, new QTableWidgetItem(typeToString(ptType)));
        ui->tbw_dataverify->setItem(row, 3, new QTableWidgetItem(QString::number(rcd.pointNo)));
        ui->tbw_dataverify->setItem(row, 4, new QTableWidgetItem(rcd.description));
        // Col 5: RCD Reference
        auto *rcdRefItem = new QTableWidgetItem(rcd.reference);
        rcdRefItem->setToolTip(rcd.reference);
        ui->tbw_dataverify->setItem(row, 5, rcdRefItem);
        // Col 6: SCD Reference
        auto *scdRefItem = new QTableWidgetItem(scd.reference);
        scdRefItem->setToolTip(scd.reference);
        ui->tbw_dataverify->setItem(row, 6, scdRefItem);
        // Col 7: IED名称
        ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem(scd.iedName));
    };

    // 以主站点表为基准（按类型分开匹配）
    for (const auto &mp : masterPts) {
        // 根据主站点类型选对应的 RCD 索引
        auto &rcdMap = (mp.pointType == 1) ? rcdByNo_yx : rcdByNo_yc;
        auto rcdIt = rcdMap.find(mp.masterPointNo);
        if (rcdIt == rcdMap.end()) continue;
        auto scd = findScdByRcdRef(rcdIt->reference);
        addRow(mp.masterPointNo, mp.name, mp.pointType, rcdIt.value(), scd);
    }

    // 若无主站点数据，以 RCD 为基准
    if (masterPts.isEmpty()) {
        for (const auto &rp : rcdPts) {
            auto scd = findScdByRcdRef(rp.reference);
            addRow(rp.pointNo, rp.description, rp.pointType, rp, scd);
        }
    }

    ui->tbw_dataverify->resizeColumnsToContents();
}

void MainWindow::slot_dataverify(){
    m_validatedCategories.clear();
    m_lastValidateResult.clear();
    // 触发文件校验页的校验（点 btn_vertify_file 的 click）
    ui->btn_vertify_file->click();
    // 触发一致性校验页的校验（点 btn_verify_coherence 的 click）
    ui->btn_verify_coherence->click();
    // 刷新校验总览页 UI（数据已由上述两个按钮的 slot 更新完毕）
    updateOverviewUI();

    // 统计弹窗
    int fileErr = 0, fileWarn = 0;
    for (const auto &item : m_lastValidateResult.items) {
        if (item.level == "Error")   fileErr++;
        else if (item.level == "Warning") fileWarn++;
    }
    int cohPass = 0, cohFail = 0;
    if (ui->tbw_dataverify->columnCount() > 8) {
        for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r) {
            if (ui->tbw_dataverify->isRowHidden(r)) continue;
            auto *si = ui->tbw_dataverify->item(r, 8);
            if (!si) continue;
            QString s = si->text();
            if (s.startsWith("√")) cohPass++;
            else if (s.startsWith("×")) cohFail++;
        }
    }
    QString msg;
    msg += QString("📄 文件校验：%1 条错误，%2 条警告\n").arg(fileErr).arg(fileWarn);
    msg += QString("🔗 一致性校验：%1 匹配，%2 不匹配")
               .arg(cohPass).arg(cohFail);
    QMessageBox::information(this, "校验完成", msg);
}

void MainWindow::updateCoherenceStats()
{
    int yxCount = 0, ycCount = 0, passCount = 0, failCount = 0;
    int suspectCount = 0, diffCount = 0;
    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        if (ui->tbw_dataverify->isRowHidden(row)) continue;
        auto *typeItem = ui->tbw_dataverify->item(row, 2);
        auto *statusItem = ui->tbw_dataverify->item(row, 8);
        if (typeItem) {
            if (typeItem->text() == "遥信") yxCount++;
            else if (typeItem->text() == "遥测") ycCount++;
        }
        if (statusItem) {
            QString s = statusItem->text();
            if (s.startsWith("√")) {
                passCount++;
            } else if (s.startsWith("×")) {
                failCount++;
                if (s.contains("名称不匹配")) diffCount++;
                else suspectCount++;
            }
        }
    }
    int total = yxCount + ycCount;
    double rate = passCount + failCount > 0
        ? (double)passCount / (passCount + failCount) * 100.0 : 0.0;

    m_coherencePassCount = passCount;
    m_coherenceFailCount = failCount;
    m_coherenceSuspectCount = suspectCount;
    m_coherenceDiffCount = diffCount;

    ui->lbl_ci_total->setText(QString("总数：%1").arg(total));
    ui->lbl_ci_yx->setText(QString("遥信：%1").arg(yxCount));
    ui->lbl_ci_yc->setText(QString("遥测：%1").arg(ycCount));
    ui->lbl_ci_pass->setText(QString("通过：%1").arg(passCount));
    ui->lbl_ci_fail->setText(QString("失败：%1").arg(failCount));
    ui->lbl_ci_rate->setText(rate > 0 ? QString("通过率：%1%").arg(rate, 0, 'f', 1) : "通过率：—");
}

void MainWindow::slot_verifyCoherence()
{
    // 清除上一次的告警动画
    auto *delegate = dynamic_cast<FlowAlarmDelegate*>(ui->tbw_dataverify->itemDelegate());
    if (delegate)
        delegate->clearAlarm();

    // 清空状态列 (Col 8)
    int statusCol = 8;
    for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        ui->tbw_dataverify->setItem(row, statusCol, new QTableWidgetItem(""));
        for(int col = 0; col < ui->tbw_dataverify->columnCount(); ++col) {
            QTableWidgetItem *it = ui->tbw_dataverify->item(row, col);
            if (it)
                it->setBackground(Qt::white);
        }
    }

    // 若表格为空，尝试刷新
    if (ui->tbw_dataverify->rowCount() == 0) {
        refreshDataVerifyTable();
    }
    if (ui->tbw_dataverify->rowCount() == 0) {
        updateCoherenceStats();
        QMessageBox::warning(this, "提示", "表格为空，请先在「数据导入」页导入文件。");
        return;
    }

    if (!delegate) {
        qWarning() << "FlowAlarmDelegate not found";
    }

    PowerDictManager::instance().load("./dict");
    PowerPointEnginePro::init();

    int passCount = 0, failCount = 0;

    if (m_currentProjectId <= 0) {
        updateCoherenceStats();
        QMessageBox::warning(this, "错误", "工程未打开");
        return;
    }

    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        // 列布局: 0=主站点号  1=主站点名称  2=类型  3=IOA  4=RCD点名
        //          5=RCD Reference  6=SCD Reference  7=IED名称  8=校验结果
        auto cellText = [&](int col) -> QString {
            auto *it = ui->tbw_dataverify->item(row, col);
            return it ? it->text().trimmed() : QString();
        };

        QString masterName = cellText(1);  // 主站点名称
        QString ioa        = cellText(3);  // IOA
        QString rcdName    = cellText(4);  // RCD点名
        QString scdRef     = cellText(6);  // SCD Reference

        QStringList errors;

        // 1. 检查是否有 SCD 关联
        if (scdRef.isEmpty()) {
            errors << "无SCD对应点";
        }

        // 2. 检查是否有 RCD 关联
        if (rcdName.isEmpty()) {
            errors << "无RCD对应点";
        }

        // 3. 是否有关联 IOA
        if (ioa.isEmpty()) {
            errors << "无对应IOA";
        }

        // 4. 主站名称与 RCD 名称相似度
        if (!masterName.isEmpty() && !rcdName.isEmpty()) {
            double score = PowerPointEnginePro::match(masterName, rcdName);
            if (score < 0.2) {
                errors << QString("名称不匹配(%1%)").arg(score * 100, 0, 'f', 0);
            }
        }

        if (errors.isEmpty()) {
            ui->tbw_dataverify->setItem(row, statusCol, new QTableWidgetItem("√ 匹配"));
            passCount++;
        } else {
            ui->tbw_dataverify->setItem(row, statusCol,
                new QTableWidgetItem("× " + errors.join("; ")));
            if (delegate) delegate->addAlarmRow(row);
            failCount++;
        }
    }

    ui->tbw_dataverify->resizeColumnsToContents();
    updateCoherenceStats();
}

QVector<IEDInfo> MainWindow::loadIedList()
{
    QVector<IEDInfo> iedList;
    auto ieds = DBManager::instance().loadIeds();
    if (ieds.isEmpty()) return iedList;

    for (const auto &row : qAsConst(ieds)) {
        IEDInfo ied;
        ied.name         = row["name"].toString();
        ied.manufacturer = row["manufacturer"].toString();
        ied.desc         = row["description"].toString();

        AccessPointInfo ap;
        ap.name = row["access_point"].toString();
        ap.ip   = row["ip"].toString();
        if (!ap.name.isEmpty())
            ied.accessPoints.append(ap);

        auto pts = DBManager::instance().loadPointsByIed(row["id"].toInt());
        for (const auto &pt : pts) {
            Point p;
            p.ldInst    = pt["ld_inst"].toString();
            p.lnClass   = pt["ln_class"].toString();
            p.lnInst    = pt["ln_inst"].toString();
            p.doName    = pt["do_name"].toString();
            p.daName    = pt["da_name"].toString();
            p.fc        = pt["fc"].toString();
            p.reference = pt["reference"].toString();
            p.desc      = pt["description"].toString();
            ied.points.append(p);
        }
        iedList.append(ied);
    }
    return iedList;
}

void MainWindow::updateOverviewTop()
{
    // 左上：工程信息
    QSettings projInfo(m_currentProjectDir + "/project_info.ini", QSettings::IniFormat);
    if (ui->ov_project_name)  ui->ov_project_name->setText(projInfo.value("Info/name").toString());
    if (ui->ov_station_name)  ui->ov_station_name->setText(projInfo.value("Info/stationName").toString());
    if (ui->ov_voltage)       ui->ov_voltage->setText(detectVoltageLevelFromFileName(m_selected_SCDFile));
    if (ui->ov_manufacturer) {
        QString mfgr = projInfo.value("Info/manufacturer").toString();
        ui->ov_manufacturer->setText(mfgr.isEmpty() ? "—" : mfgr);
    }
    if (ui->ov_create_time) {
        QString ct = projInfo.value("Info/createTime").toString();
        ui->ov_create_time->setText(ct.isEmpty() ? "—" : ct);
    }

    // 右上：文件状态
    auto setFileStatus = [](QLabel *lbl, const QString &path) {
        if (!lbl) return;
        if (!path.isEmpty() && QFile::exists(path))
            lbl->setText("✅ 已导入");
        else
            lbl->setText("❌ 未导入");
    };
    setFileStatus(ui->ov_scd_status, m_selected_SCDFile);
    setFileStatus(ui->ov_rcd_status, m_selected_RCDFile);
    setFileStatus(ui->ov_point_status, m_selected_ExcelFile);

    auto &db = DBManager::instance();
    auto getVer = [&](int fileType) {
        auto files = db.getProjectFiles(fileType);
        for (const auto &f : files)
            if (f["is_current"].toInt() == 1) return f["version"].toString();
        return files.isEmpty() ? QString("—") : files.first()["version"].toString();
    };
    if (ui->ov_scd_ver)  ui->ov_scd_ver->setText(getVer(1));
    if (ui->ov_rcd_ver)  ui->ov_rcd_ver->setText(getVer(2));
    if (ui->ov_import_time) ui->ov_import_time->setText(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm"));
}

void MainWindow::updateOverviewUI()
{
    // 上半部分：工程信息 + 文件状态
    updateOverviewTop();

    // 下半部分：文件校验结果 + 一致性校验结果
    int scdErr = 0, scdWarn = 0, scdPass = 0;
    int rcdErr = 0, rcdWarn = 0, rcdPass = 0;
    int ptErr = 0, ptWarn = 0, ptPass = 0;
    for (const auto &item : m_lastValidateResult.items) {
        if (item.category == "SCD") {
            if (item.level == "Error") scdErr++;
            else if (item.level == "Warning") scdWarn++;
            else scdPass++;
        } else if (item.category == "RCD") {
            if (item.level == "Error") rcdErr++;
            else if (item.level == "Warning") rcdWarn++;
            else rcdPass++;
        } else if (item.category == "PointTable") {
            if (item.level == "Error") ptErr++;
            else if (item.level == "Warning") ptWarn++;
            else ptPass++;
        }
    }
    auto fmtResult = [this](const QString &cat, int pass, int warn, int err) -> QString {
        if (!m_validatedCategories.contains(cat)) return "— 未校验";
        if (err > 0) return QString("❌ %1 条错误").arg(err);
        if (warn > 0) return QString("⚠ %1 条警告").arg(warn);
        return "✅ 通过";
    };

    // 左下：文件校验结果
    if (ui->ov_scd_result)   ui->ov_scd_result->setText(fmtResult("SCD", scdPass, scdWarn, scdErr));
    if (ui->ov_rcd_result)   ui->ov_rcd_result->setText(fmtResult("RCD", rcdPass, rcdWarn, rcdErr));
    if (ui->ov_point_result) ui->ov_point_result->setText(fmtResult("PointTable", ptPass, ptWarn, ptErr));
    if (ui->ov_file_err)     ui->ov_file_err->setText(QString::number(scdErr + rcdErr + ptErr));
    if (ui->ov_file_warn)    ui->ov_file_warn->setText(QString::number(scdWarn + rcdWarn + ptWarn));

    // 右下：一致性校验结果（由 updateCoherenceStats() 缓存，与一致性校验页同步）
    int realPass = m_coherencePassCount;
    int realFail = m_coherenceFailCount;
    int suspectCnt = m_coherenceSuspectCount;
    int diffCnt = m_coherenceDiffCount;
    int totalPoints = 0;
    for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r) {
        if (!ui->tbw_dataverify->isRowHidden(r)) totalPoints++;
    }

    if (ui->ov_total_points) ui->ov_total_points->setText(QString::number(totalPoints));
    if (ui->ov_matched)     ui->ov_matched->setText(QString::number(realPass));
    if (ui->ov_unmatched)   ui->ov_unmatched->setText(QString::number(realFail));
    // 名称相似 = 已通过名称匹配校验的点位数（pass 要求名称相似度 ≥ 0.2）
    if (ui->ov_name_similar)  ui->ov_name_similar->setText(QString::number(realPass));
    if (ui->ov_name_suspect)  ui->ov_name_suspect->setText(QString::number(suspectCnt));
    if (ui->ov_name_diff)     ui->ov_name_diff->setText(QString::number(diffCnt));
}

void MainWindow::onFileTypeChanged()
{
    // 更新所有文件路径显示
    auto setPath = [](QLabel *lbl, const QString &path) {
        if (lbl) lbl->setText(path.isEmpty() ? "—" : path);
    };
    setPath(ui->lbl_fv_scd_path, m_selected_SCDFile);
    setPath(ui->lbl_fv_rcd_path, m_selected_RCDFile);
    setPath(ui->lbl_fv_cime_path, m_selected_CIMEFile);
    setPath(ui->lbl_fv_point_path, m_selected_ExcelFile);

    // 未导入的文件取消勾选并禁用
    auto setCheckState = [](QCheckBox *chk, const QString &path) {
        bool ok = !path.isEmpty() && QFile::exists(path);
        chk->setChecked(ok);
        chk->setEnabled(ok);
        if (!ok) chk->setToolTip("文件未导入");
        else     chk->setToolTip(path);
    };
    setCheckState(ui->chk_fv_scd, m_selected_SCDFile);
    setCheckState(ui->chk_fv_rcd, m_selected_RCDFile);
    setCheckState(ui->chk_fv_cime, m_selected_CIMEFile);
    setCheckState(ui->chk_fv_pointtable, m_selected_ExcelFile);
}

void MainWindow::slot_vertifyfile()
{
    // 获取选中的文件类型（先于 onFileTypeChanged 保存用户勾选状态）
    bool checkedSCD   = ui->chk_fv_scd->isChecked();
    bool checkedRCD   = ui->chk_fv_rcd->isChecked();
    bool checkedCIME  = ui->chk_fv_cime->isChecked();
    bool checkedPoint = ui->chk_fv_pointtable->isChecked();

    // 更新文件路径显示（不会改变复选框状态）
    auto setPath = [](QLabel *lbl, const QString &path) {
        if (lbl) lbl->setText(path.isEmpty() ? "—" : path);
    };
    setPath(ui->lbl_fv_scd_path, m_selected_SCDFile);
    setPath(ui->lbl_fv_rcd_path, m_selected_RCDFile);
    setPath(ui->lbl_fv_cime_path, m_selected_CIMEFile);
    setPath(ui->lbl_fv_point_path, m_selected_ExcelFile);

    // 收集所有选中的分类（使用用户实际勾选状态）
    struct FileTypeInfo {
        QString category;
        bool checked;
        QString filePath;
    };
    QVector<FileTypeInfo> types = {
        {"SCD",        checkedSCD,   m_selected_SCDFile},
        {"RCD",        checkedRCD,   m_selected_RCDFile},
        {"CIME",       checkedCIME,  m_selected_CIMEFile},
        {"PointTable", checkedPoint, m_selected_ExcelFile},
    };

    // 收集所有选中的分类
    QStringList selectedCategories;
    for (const auto &t : types) {
        if (t.checked) {
            if (t.filePath.isEmpty() || !QFile::exists(t.filePath)) {
                QMessageBox::warning(this, "提示",
                    QString("文件 \"%1\" 未导入或不存在").arg(t.category));
                return;
            }
            selectedCategories.append(t.category);
        }
    }
    if (selectedCategories.isEmpty()) {
        QMessageBox::information(this, "提示", "请至少选择一个文件类型");
        return;
    }

    // 移除缓存中选中分类的旧结果，重新校验
    for (int i = m_lastValidateResult.items.size() - 1; i >= 0; --i) {
        if (selectedCategories.contains(m_lastValidateResult.items[i].category))
            m_lastValidateResult.items.removeAt(i);
    }

    ValidatorManager vm;

    // SCD 校验
    if (selectedCategories.contains("SCD") && DBManager::instance().isProjectOpen()) {
        QVector<IEDInfo> iedList = loadIedList();
        if (!iedList.isEmpty())
            vm.validateScd(iedList, m_lastValidateResult);
    }

    // RCD 校验
    if (selectedCategories.contains("RCD")) {
        RcdParser rcdParser;
        if (rcdParser.parse(m_selected_RCDFile)) {
            vm.validateRcd(rcdParser, m_lastValidateResult);

            // 如果同时选了 SCD，还做一致性校核
            if (selectedCategories.contains("SCD") && DBManager::instance().isProjectOpen()) {
                QVector<IEDInfo> iedList = loadIedList();
                if (!iedList.isEmpty())
                    vm.validateMapping(iedList, rcdParser, m_lastValidateResult);
            }
        }
    }

    // 主站点表校验
    if (selectedCategories.contains("PointTable")) {
        vm.validatePointTable(m_selected_ExcelFile, m_lastValidateResult);
    }

    // 记录已校验的分类
    for (const auto &cat : selectedCategories)
        m_validatedCategories.insert(cat);

    // 从缓存结果中筛选所有选中类型的条目
    QVector<ValidateItem> items;
    for (const auto &item : m_lastValidateResult.items) {
        if (selectedCategories.contains(item.category))
            items.append(item);
    }

    // 更新统计
    int err = 0, warn = 0, info = 0;
    for (const auto &item : items) {
        if (item.level == "Error") err++;
        else if (item.level == "Warning") warn++;
        else info++;
    }
    ui->lbl_fv_err->setText(QString::number(err));
    ui->lbl_fv_warn->setText(QString::number(warn));
    ui->lbl_fv_info->setText(QString::number(info));

    // 缓存条目供筛选使用
    m_categorizedResults.clear();
    m_categorizedResults["_all"] = items;

    // 应用当前筛选条件
    applyFilter();
}

void MainWindow::applyFilter()
{
    QVector<ValidateItem> allItems = m_categorizedResults.value("_all");
    if (allItems.isEmpty()) return;

    // 文件类型筛选
    QString categoryFilter;
    switch (ui->cmb_filter_type->currentIndex()) {
    case 1: categoryFilter = "SCD"; break;
    case 2: categoryFilter = "RCD"; break;
    case 3: categoryFilter = "CIME"; break;
    case 4: categoryFilter = "PointTable"; break;
    default: break; // "全部"
    }

    // 关键字筛选
    QString keyword = ui->le_filter_file->text().trimmed();

    // 组合筛选
    QVector<ValidateItem> filtered;
    for (const auto &item : allItems) {
        if (item.level == "Info") continue;

        if (!categoryFilter.isEmpty() && item.category != categoryFilter)
            continue;

        if (!keyword.isEmpty()) {
            bool matched = item.category.contains(keyword, Qt::CaseInsensitive) ||
                           item.pointType.contains(keyword, Qt::CaseInsensitive) ||
                           item.level.contains(keyword, Qt::CaseInsensitive) ||
                           item.code.contains(keyword, Qt::CaseInsensitive) ||
                           item.objectName.contains(keyword, Qt::CaseInsensitive) ||
                           item.description.contains(keyword, Qt::CaseInsensitive);
            if (!matched) continue;
        }

        filtered.append(item);
    }

    // 更新统计（根据当前筛选结果）
    int fvErr = 0, fvWarn = 0;
    for (const auto &item : filtered) {
        if (item.level == "Error")      fvErr++;
        else if (item.level == "Warning") fvWarn++;
    }
    // Info 条目不参与表格筛选，统计从全量数据中获取
    int fvInfo = 0;
    for (const auto &item : allItems) {
        if (item.level == "Info") fvInfo++;
    }
    ui->lbl_fv_err->setText(QString::number(fvErr));
    ui->lbl_fv_warn->setText(QString::number(fvWarn));
    ui->lbl_fv_info->setText(QString::number(fvInfo));

    // 重建表格
    ui->tbw_fv_problems->setRowCount(0);
    for (const auto &item : filtered) {
        int row = ui->tbw_fv_problems->rowCount();
        ui->tbw_fv_problems->insertRow(row);

        ui->tbw_fv_problems->setItem(row, 0, new QTableWidgetItem(item.category));
        // 数据类型列
        QString pt = item.pointType.isEmpty() ? "—" : item.pointType;
        ui->tbw_fv_problems->setItem(row, 1, new QTableWidgetItem(pt));
        auto *levelItem = new QTableWidgetItem(item.level);
        levelItem->setForeground(item.level == "Error" ? Qt::red : QColor(255, 165, 0));
        ui->tbw_fv_problems->setItem(row, 2, levelItem);
        ui->tbw_fv_problems->setItem(row, 3, new QTableWidgetItem(item.code));
        ui->tbw_fv_problems->setItem(row, 4, new QTableWidgetItem(item.objectName));

        // 描述列：点位[点号] + 描述
        QString desc;
        if (item.lineNumber > 0)
            desc = QString("点位[%1] ").arg(item.lineNumber);
        desc += item.description;
        ui->tbw_fv_problems->setItem(row, 5, new QTableWidgetItem(desc));
    }
    ui->tbw_fv_problems->resizeColumnsToContents();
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

    // 同步刷新状态窗口
    refreshNetworkStatusWidget(netcard, ui->le_104_remote_ip->text().trimmed());
}

void MainWindow::slot_test_104_connection()
{
    QString remoteIp = ui->le_104_remote_ip->text().trimmed();
    int remotePort = ui->le_104_remote_port->text().trimmed().toInt();
    int timeoutMs = ui->le_104_timeout->text().trimmed().toInt();
    if (timeoutMs <= 0)
        timeoutMs = 3000;

    if (remoteIp.isEmpty() || remotePort <= 0) {
        QMessageBox::warning(this, "测试连接", "请输入有效的远动IP地址和端口号！");
        return;
    }

    // 防止重复点击：测试期间禁用按钮
    ui->btn_conntest_104->setEnabled(false);

    // 重置测试标志
    m_104TestPassed = false;

    // 关闭上次未完成的连接
    if (m_testSocket->state() != QAbstractSocket::UnconnectedState) {
        m_testSocket->abort();
    }
    m_testTimeoutTimer->stop();

    updateConnStatus104("测试中...");
    m_testSocket->connectToHost(remoteIp, remotePort);
    m_testTimeoutTimer->start(timeoutMs);
}

void MainWindow::slot_test_61850_connection()
{
    QString remoteIp = ui->le_61850_remote_ip->text().trimmed();
    int remotePort = ui->le_61850_remote_port->text().trimmed().toInt();
    int timeoutMs = ui->le_61850_timeout->text().trimmed().toInt();
    if (timeoutMs <= 0)
        timeoutMs = 3000;

    if (remoteIp.isEmpty() || remotePort <= 0) {
        QMessageBox::warning(this, "测试连接", "请输入有效的61850远动IP和端口号！");
        return;
    }

    // 防止重复点击：测试期间禁用按钮
    ui->btn_conntest_61850->setEnabled(false);

    // 重置测试标志
    m_61850TestPassed = false;
    m_61850TestMmsSent = false;

    // 关闭上次未完成的连接
    if (m_61850TestSocket->state() != QAbstractSocket::UnconnectedState) {
        m_61850TestSocket->abort();
    }
    m_61850TestTimer->stop();

    updateConnStatus61850("测试中...");
    m_61850TestSocket->connectToHost(remoteIp, remotePort);
    m_61850TestTimer->start(timeoutMs);
}

void MainWindow::onTest61850Connected()
{
    // TCP 已连接，发送 MMS Associate Request 验证 61850 协议
    // MMS Confirmed Request (0xA0) + invokeId(1) + service(MMS_ASSOCIATE=0x01)
    QByteArray mmsReq;
    mmsReq.append(char(0xA0));                          // MMS_CONFIRMED_REQUEST
    mmsReq.append(char(0x04));                          // BER length
    mmsReq.append(char(0x02)); mmsReq.append(char(0x01)); mmsReq.append(char(0x01)); // invokeId=1
    mmsReq.append(char(0x01));                          // service = MMS_ASSOCIATE

    m_61850TestSocket->write(mmsReq);
    m_61850TestSocket->flush();
    m_61850TestMmsSent = true;

    updateConnStatus61850("MMS 验证中...");
}

void MainWindow::onTest61850ReadyRead()
{
    if (!m_61850TestMmsSent) return;
    m_61850TestMmsSent = false;
    m_61850TestTimer->stop();

    QByteArray resp = m_61850TestSocket->readAll();

    // 期望 MMS Confirmed Response (0xA1) + 至少2字节内容(结果+上下文ID)
    if (resp.size() >= 3 && static_cast<quint8>(resp.at(0)) == 0xA1) {
        // 标记测试已通过，防止后续 errorOccurred 误弹失败弹窗
        m_61850TestPassed = true;
        ui->btn_conntest_61850->setEnabled(true);

        QString remoteIp = ui->le_61850_remote_ip->text().trimmed();
        int remotePort = ui->le_61850_remote_port->text().trimmed().toInt();
        QMessageBox::information(this, "测试连接",
            QString("61850 协议连接测试成功！\n目标地址: %1:%2\nMMS 关联已建立。")
                .arg(remoteIp).arg(remotePort));

        // 测试完成，断开 socket
        m_61850Connected = false;
        m_61850TestSocket->disconnectFromHost();
        updateConnStatus61850("未连接");
    } else {
        // TCP 能连但 MMS 协议不匹配
        m_61850TestSocket->abort();
        m_61850Connected = false;
        updateConnStatus61850("未连接");
        ui->btn_conntest_61850->setEnabled(true);

        QMessageBox::warning(this, "测试连接",
            "TCP 连接成功，但未收到有效的 MMS 响应。\n请确认目标设备支持 IEC 61850 协议。");
    }
}

void MainWindow::onTest61850Error(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error);
    m_61850TestTimer->stop();

    // 如果测试已通过，忽略连接建立后的后续错误（如连接被重置）
    if (m_61850TestPassed)
        return;

    m_61850Connected = false;
    updateConnStatus61850("未连接");

    // 恢复按钮状态
    ui->btn_conntest_61850->setEnabled(true);

    QMessageBox::critical(this, "测试连接",
        QString("61850连接测试失败！\n原因: %1").arg(m_61850TestSocket->errorString()));
}

void MainWindow::onTest61850Timeout()
{
    m_61850TestSocket->abort();
    m_61850Connected = false;

    // 如果测试已通过（极少情况），忽略超时
    if (m_61850TestPassed)
        return;

    updateConnStatus61850("未连接");

    // 恢复按钮状态
    ui->btn_conntest_61850->setEnabled(true);

    QMessageBox::critical(this, "测试连接", "61850连接测试超时！");
}

void MainWindow::onTestConnectionConnected()
{
    m_testTimeoutTimer->stop();

    // 标记测试已通过，防止后续 errorOccurred 误弹失败弹窗
    m_104TestPassed = true;

    // 恢复按钮状态
    ui->btn_conntest_104->setEnabled(true);

    QString remoteIp = ui->le_104_remote_ip->text().trimmed();
    int remotePort = ui->le_104_remote_port->text().trimmed().toInt();
    QMessageBox::information(this, "测试连接",
        QString("104连接测试成功！\n目标地址: %1:%2").arg(remoteIp).arg(remotePort));

    // 测试完成，断开 socket（测试探针不保持长连接），避免后续 disconnected 信号误将状态翻为"未连接"
    m_104Connected = false;
    m_testSocket->disconnectFromHost();
    updateConnStatus104("未连接");
}

void MainWindow::onTestConnectionError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error);
    m_testTimeoutTimer->stop();

    // 如果测试已通过，忽略连接建立后的后续错误（如连接被重置）
    if (m_104TestPassed)
        return;

    m_104Connected = false;
    updateConnStatus104("未连接");

    // 恢复按钮状态
    ui->btn_conntest_104->setEnabled(true);

    QMessageBox::critical(this, "测试连接",
        QString("104连接测试失败！\n原因: %1").arg(m_testSocket->errorString()));
}

void MainWindow::onTestConnectionTimeout()
{
    m_testSocket->abort();
    m_104Connected = false;

    // 如果测试已通过（极少情况），忽略超时
    if (m_104TestPassed)
        return;

    updateConnStatus104("未连接");

    // 恢复按钮状态
    ui->btn_conntest_104->setEnabled(true);

    QMessageBox::critical(this, "测试连接", "104连接测试超时！");
}

void MainWindow::updateConnStatus104(const QString &status)
{
    if (!ui || !ui->lbl_connstatus_104) return;
    ui->lbl_connstatus_104->setText(status);
    if (status == "已连接")
        ui->lbl_connstatus_104->setStyleSheet("color: green; font-weight: bold;");
    else if (status == "未连接")
        ui->lbl_connstatus_104->setStyleSheet("color: red;");
    else
        ui->lbl_connstatus_104->setStyleSheet("color: orange;");
}

void MainWindow::slot_backend_netcard_changed(const QString &netcard)
{
    WISCOM::NETWORK::NetcardInfo info = WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (info.valid) {
        ui->le_backend_ip->setText(info.ip);
        ui->le_backend_mask->setText(info.netmask);
        ui->le_backend_gateway->setText(info.gateway);
    } else {
        ui->le_backend_ip->clear();
        ui->le_backend_mask->clear();
        ui->le_backend_gateway->clear();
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

void MainWindow::slot_test_backend_connection()
{
    QString remoteIp = ui->le_backend_remoteip->text().trimmed();
    int remotePort = ui->le_backend_remoteport->text().trimmed().toInt();
    int timeoutSec = ui->le_backend_timeout->text().trimmed().toInt();
    if (timeoutSec <= 0) timeoutSec = 10;

    if (remoteIp.isEmpty() || remotePort <= 0) {
        QMessageBox::warning(this, "测试连接", "请输入有效的后台IP地址和端口号！");
        return;
    }

    // 防止重复点击：测试期间禁用按钮
    ui->btn_conntest_backend->setEnabled(false);

    // 重置测试标志
    m_backendTestPassed = false;

    if (m_backendTestSocket->state() != QAbstractSocket::UnconnectedState)
        m_backendTestSocket->abort();
    m_backendTestTimer->stop();

    updateConnStatusBackend("测试中...");
    m_backendTestSocket->connectToHost(remoteIp, remotePort);
    m_backendTestTimer->start(timeoutSec * 1000);
}

void MainWindow::onBackendTestConnected()
{
    m_backendTestTimer->stop();

    // 标记测试已通过，防止后续 errorOccurred 误弹失败弹窗
    m_backendTestPassed = true;

    // 恢复按钮状态
    ui->btn_conntest_backend->setEnabled(true);

    QString remoteIp   = ui->le_backend_remoteip->text().trimmed();
    int    remotePort  = ui->le_backend_remoteport->text().trimmed().toInt();
    QMessageBox::information(this, "测试连接",
        QString("后台连接测试成功！\n目标地址: %1:%2").arg(remoteIp).arg(remotePort));

    // 测试完成，断开 socket（测试探针不保持长连接）
    m_backendConnected = false;
    m_backendTestSocket->disconnectFromHost();
    updateConnStatusBackend("未连接");
}

void MainWindow::onBackendTestError(QAbstractSocket::SocketError)
{
    m_backendTestTimer->stop();

    // 如果测试已通过，忽略连接建立后的后续错误
    if (m_backendTestPassed)
        return;

    m_backendConnected = false;
    updateConnStatusBackend("未连接");

    // 恢复按钮状态
    ui->btn_conntest_backend->setEnabled(true);

    QMessageBox::critical(this, "测试连接",
        QString("后台连接测试失败！\n原因: %1").arg(m_backendTestSocket->errorString()));
}

void MainWindow::onBackendTestTimeout()
{
    m_backendTestSocket->abort();
    m_backendConnected = false;

    // 如果测试已通过，忽略超时
    if (m_backendTestPassed)
        return;

    updateConnStatusBackend("未连接");

    // 恢复按钮状态
    ui->btn_conntest_backend->setEnabled(true);

    QMessageBox::critical(this, "测试连接", "后台连接测试超时！");
}

void MainWindow::updateConnStatusBackend(const QString &status)
{
    if (!ui || !ui->lbl_connstatus_backend) return;
    ui->lbl_connstatus_backend->setText(status);
    if (status == "已连接")
        ui->lbl_connstatus_backend->setStyleSheet("color: green; font-weight: bold;");
    else if (status == "未连接")
        ui->lbl_connstatus_backend->setStyleSheet("color: red;");
    else
        ui->lbl_connstatus_backend->setStyleSheet("color: orange;");
}

void MainWindow::updateConnStatus61850(const QString &status)
{
    if (!ui || !ui->lbl_connstatus_61850) return;
    ui->lbl_connstatus_61850->setText(status);
    if (status == "已连接")
        ui->lbl_connstatus_61850->setStyleSheet("color: green; font-weight: bold;");
    else if (status == "未连接")
        ui->lbl_connstatus_61850->setStyleSheet("color: red;");
    else
        ui->lbl_connstatus_61850->setStyleSheet("color: orange;");
}

// ================= 网络配置 — 抽离公共逻辑 =================

void MainWindow::applyNetConfig(const NetConfigArgs &args)
{
    QString netcard = args.netcardCmb->currentText();
    QString ip   = args.ipLe->text().trimmed();
    QString mask = args.maskLe->text().trimmed();
    QString gw   = args.gatewayLe->text().trimmed();

    if (netcard.isEmpty()) {
        QMessageBox::warning(this, args.tag, "请选择要设置的网卡！");
        return;
    }
    auto markRed = [](QLineEdit *le) { le->setStyleSheet("border: 1px solid red;"); };
    QString ipLabel = args.label.isEmpty() ? "IP地址" : args.label + "IP地址";

    if (ip.isEmpty() || !args.ipLe->hasAcceptableInput())   { markRed(args.ipLe);   QMessageBox::warning(this, args.tag, ipLabel + "不合法！"); return; }
    if (mask.isEmpty() || !args.maskLe->hasAcceptableInput()) { markRed(args.maskLe); QMessageBox::warning(this, args.tag, "子网掩码不合法！"); return; }
    if (!gw.isEmpty() && !args.gatewayLe->hasAcceptableInput()) { markRed(args.gatewayLe); QMessageBox::warning(this, args.tag, "网关地址不合法！"); return; }

    // 检测当前 IP 是否已匹配
    WISCOM::NETWORK::NetcardInfo curInfo = WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (curInfo.valid && curInfo.ip == ip && curInfo.netmask == mask && curInfo.gateway == gw) {
        if (args.connectedFlag) *args.connectedFlag = false;
        args.onStatusUpdate("网卡就绪");
        QMessageBox::information(this, args.tag, "网卡 IP 已匹配，无需重复设置。");
        return;
    }

    QString msg = QString("确定要设置网卡 %1 的网络信息吗？\n\nIP地址: %2\n子网掩码: %3").arg(netcard, ip, mask);
    if (!gw.isEmpty()) msg += "\n网关: " + gw;
    if (QMessageBox::question(this, args.tag, msg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();

    if (geteuid() != 0) {
        if (os.id != "kylin" && os.id != "kylin-v10" && os.id != "ubuntu" && os.id != "linx") {
            QMessageBox::warning(this, args.tag,
                QString("当前操作系统 (%1) 不支持自动设置网络。\n请手动配置网卡后重试。").arg(os.name));
            return;
        }

        QJsonObject obj;
        obj["netcard"] = netcard;
        obj["ip"]      = ip;
        obj["mask"]    = mask;
        obj["gateway"] = gw;
        obj["osId"]    = os.id;

        QString tmpFile = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                          + "/" + args.tmpFilePrefix + ".json";
        QFile f(tmpFile);
        if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(obj).toJson()); f.close(); }

        QString appPath = QCoreApplication::applicationFilePath();
        if (!QProcess::startDetached("pkexec", {appPath, args.pkexecArg, tmpFile})) {
            QMessageBox::warning(this, args.tag,
                "无法通过 pkexec 提权，请使用 sudo 运行本程序后重试。");
            return;
        }
        QMessageBox::information(this, args.tag,
            "正在请求管理员权限……\n请在弹出的认证窗口中输入密码完成网络设置。");

        auto *pollTimer = new QTimer(this);
        pollTimer->setInterval(500);
        int elapsed = 0;
        connect(pollTimer, &QTimer::timeout, this, [this, pollTimer, netcard, ip, args, elapsed]() mutable {
            elapsed += 500;
            if (WISCOM::NETWORK::ipExists(netcard, ip)) {
                pollTimer->stop();
                pollTimer->deleteLater();
                QMessageBox::information(this, args.tag, "网络设置成功！");
                args.onSuccess(netcard);
                if (args.connectedFlag) *args.connectedFlag = false;
                args.onStatusUpdate("网卡就绪");
            } else if (elapsed >= 15000) {
                pollTimer->stop();
                pollTimer->deleteLater();
                QMessageBox::warning(this, args.tag,
                    "等待超时，网络设置可能未完成。\n请检查认证是否成功，或手动设置网卡。");
            }
        });
        pollTimer->start();
        return;
    }

    // root 直接执行
    auto doSet = [&]() -> bool {
        if (os.id == "kylin" || os.id == "kylin-v10") {
            QString err;
            return WISCOM::NETWORK::setNetConfig_Kylin(netcard, {ip}, mask, gw, &err);
        }
        if (os.id == "ubuntu") return WISCOM::NETWORK::setNetConfig_Ubuntu(netcard, ip, mask, gw);
        if (os.id == "linx")   return WISCOM::NETWORK::setNetConfig_Linx(netcard, {ip}, mask, gw);
        return false;
    };

    if (doSet()) {
        QMessageBox::information(this, args.tag, "网络设置成功！");
        args.onSuccess(netcard);
        if (args.connectedFlag) *args.connectedFlag = false;
        args.onStatusUpdate("网卡就绪");
    } else {
        QMessageBox::critical(this, args.tag, "网络设置失败！");
    }
}

void MainWindow::slot_set_104_net()
{
    applyNetConfig({
        ui->cmb_104_netcard, ui->le_104_ip, ui->le_104_mask, ui->le_104_gateway,
        QString(), "pmg_net104", "--apply-net-104", "设置网络",
        [this](const QString &netcard) { slot_104_netcard_changed(netcard); },
        [this](const QString &s) { updateConnStatus104(s); },
        &m_104Connected
    });
}

void MainWindow::slot_set_backend_net()
{
    applyNetConfig({
        ui->cmb_backend_netcard, ui->le_backend_ip, ui->le_backend_mask, ui->le_backend_gateway,
        "后台本机", "pmg_netbackend", "--apply-net-backend", "设置网络",
        [this](const QString &netcard) { slot_backend_netcard_changed(netcard); },
        [this](const QString &s) { updateConnStatusBackend(s); },
        &m_backendConnected
    });
}

void MainWindow::slot_openUserManager()
{
    UserManagerDialog dlg(this);
    dlg.exec();
}

void MainWindow::slot_openProjectManager()
{
    // 关闭当前工程
    if (!m_currentProjectDir.isEmpty())
        closeCurrentProject();

    ProjectManagerDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        QString path = dlg.selectedProjectPath();
        if (!path.isEmpty()) {
            if (DBManager::instance().openProject(path)) {
                loadProjectContext(path);
                DBManager::instance().addRecentProject(
                    dlg.selectedProjectName(), path);
                refreshRecentProjectsMenu();
            }
        }
    }
}

void MainWindow::closeCurrentProject()
{
    if (m_currentProjectDir.isEmpty()) {
        qDebug() << "No project to close.";
        return;
    }
    qDebug() << "Closing project:" << m_currentProjectDir;
    DBManager::instance().closeProject();
    m_currentProjectDir.clear();
    m_currentProjectId = 0;
    m_selected_SCDFile.clear();
    m_selected_RCDFile.clear();
    m_selected_CIMEFile.clear();
    m_selected_ExcelFile.clear();
    m_validatedCategories.clear();
    m_lastValidateResult.clear();
    m_categorizedResults.clear();
    m_coherencePassCount = 0;
    m_coherenceFailCount = 0;
    m_coherenceSuspectCount = 0;
    m_coherenceDiffCount = 0;

    // 清空 A网模拟点表，断开104连接
    if (m_104Client) m_104Client->disconnect();
    if (m_simu104Model)
        m_simu104Model->loadFromDB(0);

    // 停止 B网61850 服务与自动模拟
    if (m_61850AutoTimer) m_61850AutoTimer->stop();
    m_61850AutoRow = -1;
    if (m_61850Server) m_61850Server->stopServer();
    if (m_simu61850Model) m_simu61850Model->loadFromDB(0);
    if (m_61850IedModel) m_61850IedModel->clear();
    // 清空 IED/FC 过滤下拉
    if (ui->cmb_61850_ied) { ui->cmb_61850_ied->blockSignals(true); ui->cmb_61850_ied->clear(); ui->cmb_61850_ied->addItem("全部"); ui->cmb_61850_ied->blockSignals(false); }
    if (ui->cmb_61850_fc) { ui->cmb_61850_fc->blockSignals(true); ui->cmb_61850_fc->clear(); ui->cmb_61850_fc->addItem("全部"); ui->cmb_61850_fc->blockSignals(false); }
    if (ui->cmb_61850_type) { ui->cmb_61850_type->blockSignals(true); ui->cmb_61850_type->clear(); ui->cmb_61850_type->addItems({"全部", "遥信", "遥测"}); ui->cmb_61850_type->blockSignals(false); }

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

    QVector<RecentProject> recent = DBManager::instance().getRecentProjects();
    if (recent.isEmpty()) {
        m_recentMenu->addAction("（无）")->setEnabled(false);
        return;
    }

    for (const auto &r : recent) {
        if (!QDir(r.path).exists())
            continue;
        QAction *act = m_recentMenu->addAction(r.name);
        connect(act, &QAction::triggered, this, [this, path = r.path]() {
            if (QFile::exists(path + "/project.db")) {
                DBManager::instance().openProject(path);
                loadProjectContext(path);
            } else {
                QMessageBox::information(this, "提示",
                    "工程目录不存在或已损坏:\n" + path);
            }
        });
        act->setToolTip(r.path);
    }

    m_recentMenu->addSeparator();
    QAction *actClear = m_recentMenu->addAction("清除历史");
    connect(actClear, &QAction::triggered, this, [this]() {
        // 清除所有最近工程记录
        auto all = DBManager::instance().getRecentProjects();
        for (const auto &r : all)
            DBManager::instance().removeRecentProject(r.path);
        refreshRecentProjectsMenu();
    });
}

void MainWindow::loadProjectContext(const QString &projectDir)
{
    m_validatedCategories.clear();
    m_lastValidateResult.clear();
    m_categorizedResults.clear();
    m_coherencePassCount = 0;
    m_coherenceFailCount = 0;
    m_coherenceSuspectCount = 0;
    m_coherenceDiffCount = 0;
    m_currentProjectDir = projectDir;

    // 从 project_info.ini 读取工程名称
    QSettings info(projectDir + "/project_info.ini", QSettings::IniFormat);
    QString projName = info.value("Info/name").toString();
    QString stationName = info.value("Info/stationName").toString();

    // 初始化 project ID
    m_currentProjectId = DBManager::instance().ensureProject(projName, stationName);

    // 更新窗口标题
    QString title = "自动对点向导";
    if (!projName.isEmpty())
        title += " — " + projName;
    this->setWindowTitle(title);

    // 更新厂站名
    if (!stationName.isEmpty()) {
        auto *lblStation = this->findChild<QLabel*>("lbl_substation");
        if (lblStation) lblStation->setText(stationName);
    }

    // 从 project_file 表查询各类型文件的当前版本
    auto &db = DBManager::instance();
    QStringList missingFiles;  // 记录丢失的文件名
    auto loadFile = [&](int fileType, const QString &objName, QString &memberVar) {
        memberVar.clear();
        auto files = db.getProjectFiles(fileType);
        QString filePath;
        int currentId = 0;
        for (const auto &f : files) {
            if (f["is_current"].toInt() == 1) {
                filePath = f["file_path"].toString();
                currentId = f["id"].toInt();
                break;
            }
        }

        // 若 is_current 标记的文件已物理删除，自动清理
        if (!filePath.isEmpty() && !QFile::exists(filePath)) {
            qWarning() << "File marked as current but not found:" << filePath;
            missingFiles << QFileInfo(filePath).fileName();

            // 清除该记录的 is_current
            db.setProjectFileCurrent(fileType, 0);

            // 尝试找其他版本设为 current
            for (const auto &f : files) {
                int id = f["id"].toInt();
                if (id != currentId && QFile::exists(f["file_path"].toString())) {
                    db.setProjectFileCurrent(fileType, id);
                    filePath = f["file_path"].toString();
                    currentId = id;
                    qDebug() << "Fallback to version:" << f["version"].toString();
                    break;
                }
            }

            // 没有可用版本，彻底清空
            if (!QFile::exists(filePath)) {
                filePath.clear();
                currentId = 0;
            }
        }

        if (filePath.isEmpty() && !files.isEmpty())
            filePath = files.first()["file_path"].toString();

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

    // 重建所有映射（若对应文件存在）—— 统一加载一次，避免重复查询
    if (m_currentProjectId > 0) {
        auto scdPoints    = DBManager::instance().loadAllScdPoints();
        auto rcdPoints    = DBManager::instance().loadAllRcdPoints();
        auto masterPoints = DBManager::instance().loadAllMasterPoints();

        if (!m_selected_RCDFile.isEmpty())
            DBManager::instance().buildRcdToScdMapping(m_currentProjectId, scdPoints, rcdPoints);
        if (!m_selected_ExcelFile.isEmpty()) {
            // buildMasterToRcdMapping 需要按项目过滤的主站点，从全量数据中筛选
            QVector<MasterPointRecord> projectMaster;
            for (const auto &mp : masterPoints)
                if (mp.projectId == m_currentProjectId)
                    projectMaster.append(mp);
            DBManager::instance().buildMasterToRcdMapping(m_currentProjectId, projectMaster, rcdPoints);
        }

        // 预刷新一致性校验表格（复用已加载数据）
        refreshDataVerifyTable(masterPoints, rcdPoints, scdPoints);
    }
    // 清空校验结果列
    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row)
        ui->tbw_dataverify->setItem(row, 8, new QTableWidgetItem(""));
    updateCoherenceStats();

    // 加载 A网模拟点表
    if (m_simu104Model && m_currentProjectId > 0){
        m_simu104Model->loadFromDB(m_currentProjectId);
        ui->tbw_simu_104->resizeColumnsToContents();
    }

    // 加载 B网61850模拟点表 + IED树
    if (m_simu61850Model && m_currentProjectId > 0) {
        m_simu61850Model->loadFromDB(m_currentProjectId);
        populateIedTree();
        onSimu61850FilterChanged();
    }

    // 若有文件丢失，弹窗提示
    if (!missingFiles.isEmpty()) {
        QMessageBox::warning(this, "文件丢失",
            QString("以下文件已被删除，已自动清除记录：\n  %1\n\n请重新导入。")
                .arg(missingFiles.join("\n  ")));
    }

    // 若工程有 SCD 文件但尚未解析过 IED，自动触发导入
    bool hasIeds = db.hasIEDs();
    qDebug() << "loadProjectContext: dir=" << projectDir
             << "scd=" << m_selected_SCDFile
             << "hasIeds=" << hasIeds;
    if (!m_selected_SCDFile.isEmpty() && !hasIeds) {
        qDebug() << "Auto-start SCD import";
        startScdImport(m_selected_SCDFile);
    } else if (hasIeds) {
        qDebug() << "Loading IED tree from DB";
    } else {
        qDebug() << "No SCD file found for this project";
    }

    // 加载网络配置
    if (m_currentProjectId > 0) {
        loadChannel104ConfigToUI(m_currentProjectId, m_currentChannelIndex);
        loadChannelBackendConfigToUI(m_currentProjectId, m_currentBackendChannelIndex);
        loadChannel61850ConfigToUI(m_currentProjectId, m_current61850ChannelIndex);
        loadProtocol61850ConfigToUI(m_currentProjectId);
    }

    qDebug() << "Project loaded:" << projectDir;
}

// ============================================================================
// SCD 解析与导入（在工作线程中解析，完成后写库）
// ============================================================================
void MainWindow::startScdImport(const QString &filePath)
{
    qDebug() << "=== startScdImport called, filePath:" << filePath
             << "projectDir=" << m_currentProjectDir;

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
        if (m_currentProjectDir.isEmpty()) {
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

    // 弹出 IED 选择界面
    QSet<QString> selectedIedNames;
    if (!m_importedIedItems.isEmpty()) {
        Page_ImportSCD dlg(m_importedIedItems, this);
        if (dlg.exec() == QDialog::Accepted) {
            QList<QStandardItem*> selected = dlg.selectedItems();
            QSet<QStandardItem*> selectedSet(selected.begin(), selected.end());

            for (QStandardItem *item : selected) {
                if (item) {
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

    // 将选中的 IED 及点位写入数据库（无 projectId，因为每个 DB 属于单一工程）
    if (!selectedIedNames.isEmpty()) {
        qDebug() << "=== DB write: selectedIedNames.size=" << selectedIedNames.size()
                 << "m_parsedIedData.size=" << m_parsedIedData.size();

        // 确保 project ID 已初始化
        if (m_currentProjectId <= 0 && !m_currentProjectDir.isEmpty()) {
            QSettings info(m_currentProjectDir + "/project_info.ini", QSettings::IniFormat);
            m_currentProjectId = DBManager::instance().ensureProject(
                info.value("Info/name").toString(),
                info.value("Info/stationName").toString());
        }
        if (m_currentProjectId <= 0) {
            qWarning() << "Cannot save SCD points: no valid project ID";
            progress->close();
            thread->quit();
            return;
        }

        progress->setLabelText(QString("正在写入 IED 数据（共 %1 个 IED）...")
                               .arg(selectedIedNames.size()));
        progress->setMaximum(selectedIedNames.size());
        progress->setValue(0);
        QApplication::processEvents();

        int iedIndex = 0;
        int savedCount = 0;

        // 批量写入，用显式事务加速
        QSqlDatabase::database("project_conn").transaction();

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
                ied.name, ied.manufacturer,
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

                DBManager::instance().saveScdPoint(
                    m_currentProjectId, iedId,
                    pt.doName, pt.desc, pointType, pt.fc,
                    pt.ldInst, pt.lnClass, pt.lnInst,
                    pt.doName, pt.daName, pt.reference,
                    ied.name);
            }
            qDebug() << "Saved IED:" << ied.name
                     << "points:" << ied.points.size();
            savedCount++;
        }

        QSqlDatabase::database("project_conn").commit();

        qDebug() << "=== DB write finished: savedCount=" << savedCount;
        m_parsedIedData.clear();
    }

    progress->setLabelText("更新界面...");
    QApplication::processEvents();

    qDebug() << "=== onScdImportFinished: selectedIeds=" << selectedIedNames.size()
             << "parsedIeds=" << m_parsedIedData.size();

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

// ====================================================================
// 通道配置 存储/加载 辅助函数
// ====================================================================

void MainWindow::saveCurrentChannel104Config(int projectId, int channelIndex)
{
    Channel104Config cfg;
    cfg.netcard    = ui->cmb_104_netcard->currentText();
    cfg.ip         = ui->le_104_ip->text().trimmed();
    cfg.mask       = ui->le_104_mask->text().trimmed();
    cfg.gateway    = ui->le_104_gateway->text().trimmed();
    cfg.remoteIp   = ui->le_104_remote_ip->text().trimmed();
    cfg.remotePort = ui->le_104_remote_port->text().trimmed().toInt();
    cfg.asdu       = ui->le_104_asdu->text().trimmed().toInt();
    int timeout    = ui->le_104_timeout->text().trimmed().toInt();
    cfg.timeout    = (timeout > 0) ? timeout : 3000;
    DBManager::instance().saveChannel104Config(projectId, channelIndex + 1, cfg);
}

void MainWindow::loadChannel104ConfigToUI(int projectId, int channelIndex)
{
    Channel104Config cfg = DBManager::instance().loadChannel104Config(projectId, channelIndex + 1);

    // 设置网卡（先断开信号避免触发刷新）
    QSignalBlocker blocker(ui->cmb_104_netcard);
    int netcardIdx = ui->cmb_104_netcard->findText(cfg.netcard);
    if (netcardIdx >= 0)
        ui->cmb_104_netcard->setCurrentIndex(netcardIdx);
    blocker.unblock();

    ui->le_104_ip->setText(cfg.ip);
    ui->le_104_mask->setText(cfg.mask);
    ui->le_104_gateway->setText(cfg.gateway);
    ui->le_104_remote_ip->setText(cfg.remoteIp);
    ui->le_104_remote_port->setText(QString::number(cfg.remotePort));
    ui->le_104_asdu->setText(QString::number(cfg.asdu));
    ui->le_104_timeout->setText(QString::number(cfg.timeout));

    // 刷新网卡状态（不触发 slot_104_netcard_changed，避免覆盖已从DB加载的ip/mask/gateway）
    if (!cfg.netcard.isEmpty())
        refreshNetworkStatusWidget(cfg.netcard, cfg.remoteIp);
}

void MainWindow::saveCurrentChannelBackendConfig(int projectId, int channelIndex)
{
    ChannelBackendConfig cfg;
    cfg.netcard    = ui->cmb_backend_netcard->currentText();
    cfg.ip         = ui->le_backend_ip->text().trimmed();
    cfg.mask       = ui->le_backend_mask->text().trimmed();
    cfg.gateway    = ui->le_backend_gateway->text().trimmed();
    cfg.remoteIp   = ui->le_backend_remoteip->text().trimmed();
    cfg.remotePort = ui->le_backend_remoteport->text().trimmed().toInt();
    int timeout    = ui->le_backend_timeout->text().trimmed().toInt();
    cfg.timeout    = (timeout > 0) ? timeout : 10;
    DBManager::instance().saveChannelBackendConfig(projectId, channelIndex + 1, cfg);
}

void MainWindow::loadChannelBackendConfigToUI(int projectId, int channelIndex)
{
    ChannelBackendConfig cfg = DBManager::instance().loadChannelBackendConfig(projectId, channelIndex + 1);

    QSignalBlocker blocker(ui->cmb_backend_netcard);
    int netcardIdx = ui->cmb_backend_netcard->findText(cfg.netcard);
    if (netcardIdx >= 0)
        ui->cmb_backend_netcard->setCurrentIndex(netcardIdx);
    blocker.unblock();

    ui->le_backend_ip->setText(cfg.ip);
    ui->le_backend_mask->setText(cfg.mask);
    ui->le_backend_gateway->setText(cfg.gateway);
    ui->le_backend_remoteip->setText(cfg.remoteIp);
    ui->le_backend_remoteport->setText(QString::number(cfg.remotePort));
    ui->le_backend_timeout->setText(QString::number(cfg.timeout));

    // 刷新连接状态标签（切换通道后需重置为未连接）
    if (!m_backendConnected)
        updateConnStatusBackend("未连接");

    // 刷新网卡状态
    if (!cfg.netcard.isEmpty()) {
        bool isUp = WISCOM::NETWORK::isNetcardUp(cfg.netcard);
        if (!isUp)
            updateConnStatusBackend("网卡未就绪");
        else if (!m_backendConnected)
            updateConnStatusBackend("网卡就绪");
    }
}

void MainWindow::saveCurrentChannel61850Config(int projectId, int channelIndex)
{
    Channel61850Config cfg;
    cfg.channelNo     = channelIndex + 1;
    cfg.localIp       = ui->le_61850_ip->text().trimmed();
    cfg.localMask     = ui->le_61850_mask->text().trimmed();
    cfg.localGateway  = ui->le_61850_gateway->text().trimmed();
    cfg.remoteIp      = ui->le_61850_remote_ip->text().trimmed();
    cfg.remotePort    = ui->le_61850_remote_port->text().trimmed().toInt();
    cfg.timeoutMs     = ui->le_61850_timeout->text().trimmed().toInt();
    DBManager::instance().saveChannel61850Config(projectId, cfg.channelNo, cfg);
}

void MainWindow::loadChannel61850ConfigToUI(int projectId, int channelIndex)
{
    Channel61850Config ch = DBManager::instance().loadChannel61850Config(projectId, channelIndex + 1);
    ui->le_61850_ip->setText(ch.localIp);
    ui->le_61850_mask->setText(ch.localMask);
    ui->le_61850_gateway->setText(ch.localGateway);
    ui->le_61850_remote_ip->setText(ch.remoteIp);
    ui->le_61850_remote_port->setText(QString::number(ch.remotePort));
    ui->le_61850_timeout->setText(QString::number(ch.timeoutMs));

    // 初始化为未连接状态
    if (!m_61850Connected)
        updateConnStatus61850("未连接");
}

void MainWindow::loadProtocol61850ConfigToUI(int projectId)
{
    Protocol61850Config cfg = DBManager::instance().loadProtocol61850Config(projectId);

    // 网卡选择
    {
        QSignalBlocker blocker(ui->cmb_61850_netcard);
        int netcardIdx = ui->cmb_61850_netcard->findText(cfg.netcard);
        if (netcardIdx >= 0)
            ui->cmb_61850_netcard->setCurrentIndex(netcardIdx);
    }

    // SCD 文件路径
    if (!cfg.scdFile.isEmpty() && QFile::exists(cfg.scdFile))
        ui->le_netconfig_scdfile->setText(cfg.scdFile);
    else if (!m_selected_SCDFile.isEmpty())
        ui->le_netconfig_scdfile->setText(m_selected_SCDFile);
    else
        ui->le_netconfig_scdfile->clear();

    // IED 表格与提示
    QVector<IEDInfo> iedList = loadIedList();
    int iedCount = iedList.size();
    ui->lbl_iednum_hint->setText(QString("● 从SCD中加载%1个IED设备").arg(iedCount));

    ui->tableWidget_ied->blockSignals(true);
    ui->tableWidget_ied->setRowCount(iedCount);
    ui->tableWidget_ied->setColumnCount(3);
    ui->tableWidget_ied->setHorizontalHeaderLabels({"选择", "IED名称", "IP地址"});
    ui->tableWidget_ied->verticalHeader()->hide();
    for (int i = 0; i < iedCount; ++i) {
        const IEDInfo &ied = iedList[i];
        // 勾选列
        auto *chkItem = new QTableWidgetItem();
        chkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        bool checked = cfg.selectedIeds.isEmpty() || cfg.selectedIeds.contains(ied.name);
        chkItem->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        ui->tableWidget_ied->setItem(i, 0, chkItem);
        // IED 名称
        ui->tableWidget_ied->setItem(i, 1, new QTableWidgetItem(ied.name));
        // IP 地址
        QString ip;
        if (!ied.accessPoints.isEmpty())
            ip = ied.accessPoints.first().ip;
        ui->tableWidget_ied->setItem(i, 2, new QTableWidgetItem(ip));
    }
    ui->tableWidget_ied->blockSignals(false);
    ui->tableWidget_ied->horizontalHeader()->setStretchLastSection(true);
    ui->tableWidget_ied->resizeColumnsToContents();
}

// ====================================================================
// 独立保存函数（成员函数版本，替换构造函数的局部 lambda）
// ====================================================================

bool MainWindow::validateNotEmpty(QLineEdit *le, const QString &label)
{
    if (le->text().trimmed().isEmpty()) {
        le->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "保存配置", QString("%1 不能为空！").arg(label));
        le->setFocus();
        return false;
    }
    return true;
}

QString MainWindow::saveSection104(int projectId)
{
    if (!validateNotEmpty(ui->le_104_ip, "本机IP地址")) return "本机IP地址未填写";
    if (!validateNotEmpty(ui->le_104_mask, "子网掩码")) return "子网掩码未填写";
    if (!validateNotEmpty(ui->le_104_remote_ip, "远动IP地址")) return "远动IP地址未填写";
    if (!validateNotEmpty(ui->le_104_remote_port, "远动端口号")) return "远动端口号未填写";
    if (!validateNotEmpty(ui->le_104_asdu, "ASDU地址")) return "ASDU地址未填写";
    if (!validateNotEmpty(ui->le_104_timeout, "超时时间")) return "超时时间未填写";
    // gateway非空时校验合法性
    if (!ui->le_104_gateway->text().trimmed().isEmpty() && !ui->le_104_gateway->hasAcceptableInput()) {
        ui->le_104_gateway->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "保存配置", "网关地址格式不合法！");
        ui->le_104_gateway->setFocus();
        return "网关地址格式不合法";
    }

    Channel104Config cfg104;
    cfg104.netcard    = ui->cmb_104_netcard->currentText();
    cfg104.ip         = ui->le_104_ip->text().trimmed();
    cfg104.mask       = ui->le_104_mask->text().trimmed();
    cfg104.gateway    = ui->le_104_gateway->text().trimmed();
    cfg104.remoteIp   = ui->le_104_remote_ip->text().trimmed();
    cfg104.remotePort = ui->le_104_remote_port->text().trimmed().toInt();
    cfg104.asdu       = ui->le_104_asdu->text().trimmed().toInt();
    cfg104.timeout    = ui->le_104_timeout->text().trimmed().toInt();
    if (!DBManager::instance().saveChannel104Config(projectId, m_currentChannelIndex + 1, cfg104))
        return "数据库写入失败";
    return {};
}

QString MainWindow::saveSection61850(int projectId)
{
    if (!validateNotEmpty(ui->le_61850_ip, "本机IP地址")) return "本机IP地址未填写";
    if (!validateNotEmpty(ui->le_61850_mask, "子网掩码")) return "子网掩码未填写";
    if (!validateNotEmpty(ui->le_61850_remote_ip, "远动IP地址")) return "远动IP地址未填写";
    if (!validateNotEmpty(ui->le_61850_remote_port, "远动端口号")) return "远动端口号未填写";
    if (!validateNotEmpty(ui->le_61850_timeout, "超时时间")) return "超时时间未填写";

    Channel61850Config cfg;
    cfg.channelNo     = m_current61850ChannelIndex + 1;
    cfg.localIp       = ui->le_61850_ip->text().trimmed();
    cfg.localMask     = ui->le_61850_mask->text().trimmed();
    cfg.localGateway  = ui->le_61850_gateway->text().trimmed();
    cfg.remoteIp      = ui->le_61850_remote_ip->text().trimmed();
    cfg.remotePort    = ui->le_61850_remote_port->text().trimmed().toInt();
    cfg.timeoutMs     = ui->le_61850_timeout->text().trimmed().toInt();
    if (!DBManager::instance().saveChannel61850Config(projectId, cfg.channelNo, cfg))
        return "数据库写入失败";

    // 保存协议级配置（网卡、SCD文件、IED选择）
    Protocol61850Config protoCfg;
    protoCfg.netcard    = ui->cmb_61850_netcard->currentText();
    protoCfg.scdFile    = ui->le_netconfig_scdfile->text().trimmed();
    protoCfg.version    = ui->cmb_61850_version->currentText();
    protoCfg.mmsPort    = ui->le_61850_port->text().trimmed().toInt();
    protoCfg.gooseEnabled = ui->chk_b_goose->isChecked();
    protoCfg.svEnabled    = ui->chk_b_sv->isChecked();
    {
        QStringList selected;
        for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
            auto *chkItem = ui->tableWidget_ied->item(r, 0);
            auto *nameItem = ui->tableWidget_ied->item(r, 1);
            if (chkItem && chkItem->checkState() == Qt::Checked && nameItem)
                selected << nameItem->text();
        }
        protoCfg.selectedIeds = selected;
    }
    if (!DBManager::instance().saveProtocol61850Config(projectId, protoCfg))
        return "协议配置写入失败";

    return {};
}

QString MainWindow::saveSectionBackend(int projectId)
{
    if (!validateNotEmpty(ui->le_backend_ip, "本机IP地址")) return "本机IP地址未填写";
    if (!validateNotEmpty(ui->le_backend_mask, "子网掩码")) return "子网掩码未填写";
    if (!validateNotEmpty(ui->le_backend_remoteip, "后台IP地址")) return "后台IP地址未填写";
    if (!validateNotEmpty(ui->le_backend_remoteport, "后台端口号")) return "后台端口号未填写";
    if (!validateNotEmpty(ui->le_backend_timeout, "超时时间")) return "超时时间未填写";
    // 非空字段校验合法性
    if (!ui->le_backend_ip->text().trimmed().isEmpty() && !ui->le_backend_ip->hasAcceptableInput()) {
        ui->le_backend_ip->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "保存配置", "本机IP地址格式不合法！");
        ui->le_backend_ip->setFocus();
        return "本机IP地址格式不合法";
    }
    if (!ui->le_backend_gateway->text().trimmed().isEmpty() && !ui->le_backend_gateway->hasAcceptableInput()) {
        ui->le_backend_gateway->setStyleSheet("border: 1px solid red;");
        QMessageBox::warning(this, "保存配置", "网关地址格式不合法！");
        ui->le_backend_gateway->setFocus();
        return "网关地址格式不合法";
    }

    ChannelBackendConfig cfg;
    cfg.netcard    = ui->cmb_backend_netcard->currentText();
    cfg.ip         = ui->le_backend_ip->text().trimmed();
    cfg.mask       = ui->le_backend_mask->text().trimmed();
    cfg.gateway    = ui->le_backend_gateway->text().trimmed();
    cfg.remoteIp   = ui->le_backend_remoteip->text().trimmed();
    cfg.remotePort = ui->le_backend_remoteport->text().trimmed().toInt();
    cfg.timeout    = ui->le_backend_timeout->text().trimmed().toInt();
    if (!DBManager::instance().saveChannelBackendConfig(projectId, m_currentBackendChannelIndex + 1, cfg))
        return "数据库写入失败";
    return {};
}
