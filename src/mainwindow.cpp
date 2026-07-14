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
#include "validate/validator_manager.h"

#include <QTextBrowser>
#include <QTableWidget>
#include <QComboBox>
#include <QPushButton>
#include <QGroupBox>
#include <QProgressBar>
#include <QTreeWidget>
#include <QSplitter>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>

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

    // ---- 最近工程菜单 ----
    m_recentMenu = nullptr;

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

        if(step == 2) {
            this->onFileTypeChanged();
            this->runValidateCheck();
        }
        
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
        // 若已导入 RCD（IOA 已填充），回写主站点表数据
        syncMasterInfoFromExcel();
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
            DBManager::instance().deleteAllIEDs();
            m_page61850->clearIEDTree();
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

        // 解析 RCD 文件，将点号（IOA）回写到 Point 表
        if (!m_currentProjectDir.isEmpty()) {
            qDebug() << "Writing RCD IOA to Point table...";
            RcdParser rcdParser;
            if (rcdParser.parse(copiedFile)) {
                // 将 RCD 引用格式转为 SCD 引用格式：
                // RCD: ...$DO$SUB1$SUB2$SUB3  →  SCD: ...$DO$SUB1.SUB2.SUB3
                auto normalizeRef = [](const QString &ref) -> QString {
                    if (!ref.contains('$'))
                        return ref;
                    int dollarCount = ref.count('$');
                    if (dollarCount <= 3)
                        return ref;
                    // 找到第 3 个 $（FC$DO 之后），其后的 $ 替换为 .
                    int pos = -1;
                    for (int i = 0; i < 3; ++i)
                        pos = ref.indexOf('$', pos + 1);
                    QString prefix = ref.left(pos);   // IED+LD/LN$FC$DO
                    QString suffix = ref.mid(pos + 1); // SUB1$SUB2$SUB3...
                    suffix.replace('$', '.');
                    return prefix + '$' + suffix;
                };
                // 从 RCD 引用中提取 LIKE 前缀用于模糊匹配
                // RCD: CT3501AMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f
                // SCD: CT3501AMEAS/CBMMXU1$MX$A.phsA$mag
                // LIKE: CT3501AMEAS/CBMMXU1$MX$A.phsA%
                auto extractLikePrefix = [](const QString &ref) -> QString {
                    if (!ref.contains('$')) return {};
                    QStringList parts = ref.split('$');
                    if (parts.size() < 4) return {};
                    // parts[0]=IED+LD/LN  parts[1]=FC  parts[2]=DO  parts[3]=首个子属性
                    QString base = parts[0] + '$' + parts[1] + '$' + parts[2];
                    if (!parts[3].isEmpty())
                        base += '.' + parts[3];
                    return base;
                };
                // 对单个引用尝试多种匹配策略
                auto updateIoa = [&](const QString &ref, int ioa,
                                     const QStringList &fallbackRefs,
                                     const QString &rcdName) -> bool {
                    if (ref.isEmpty()) return false;
                    // 策略 1: 直接匹配
                    if (DBManager::instance().updatePointIoa(ref, ioa, rcdName))
                        return true;
                    // 策略 2: 归一化格式后匹配
                    QString normalized = normalizeRef(ref);
                    if (normalized != ref &&
                        DBManager::instance().updatePointIoa(normalized, ioa, rcdName))
                        return true;
                    // 策略 3: LIKE 前缀匹配（处理 SCD 与 RCD 的 DO/DA 拆分差异）
                    QString prefix = extractLikePrefix(ref);
                    if (!prefix.isEmpty() &&
                        DBManager::instance().updatePointIoaByPrefix(prefix, ioa))
                        return true;
                    // 策略 4: 使用展开后的合并计算引用
                    for (const QString &fr : fallbackRefs) {
                        if (DBManager::instance().updatePointIoa(fr, ioa, rcdName))
                            return true;
                        QString fn = normalizeRef(fr);
                        if (fn != fr &&
                            DBManager::instance().updatePointIoa(fn, ioa, rcdName))
                            return true;
                        QString fp = extractLikePrefix(fr);
                        if (!fp.isEmpty() &&
                            DBManager::instance().updatePointIoaByPrefix(fp, ioa))
                            return true;
                    }
                    return false;
                };
                int matched = 0;
                // 遥信
                for (const YXInfo &yx : rcdParser.yxList()) {
                    if (updateIoa(yx.reference, yx.yxNo, yx.mergedReferences, yx.des))
                        matched++;
                }
                // 遥测
                for (const YCInfo &yc : rcdParser.ycList()) {
                    if (updateIoa(yc.reference, yc.ycNo, yc.mergedReferences, yc.des))
                        matched++;
                }
                qDebug() << "RCD IOA matched:" << matched;
            }
            // IOA 已填充，回写主站点表数据
            syncMasterInfoFromExcel();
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
    // UI 控件已在 .ui 中定义，直接使用 ui-> 访问

    // 信号连接
    connect(ui->btn_dataverify, &QPushButton::clicked, this, &MainWindow::slot_dataverify);
    connect(ui->btn_verify_coherence, &QPushButton::clicked, this, &MainWindow::slot_verifyCoherence);
    connect(ui->btn_fv_start, &QPushButton::clicked, this, &MainWindow::onValidateFile);
    connect(ui->btn_fv_export, &QPushButton::clicked, this, &MainWindow::onExportValidateReport);

    // 文件校验页筛选控件
    connect(ui->cmb_filter_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::applyFilter);
    connect(ui->le_filter_file, &QLineEdit::textChanged,
            this, &MainWindow::applyFilter);

    // ---- 一致性校验页（tab_verifypoint）：已有 tbw_dataverify 保持不变 ----
    QStringList headers = {"主站点号", "主站点名称", "类型", "IOA", "RCD点名", "SCD Reference", "IED名称", "校验结果"};
    ui->tbw_dataverify->setColumnCount(headers.size());
    ui->tbw_dataverify->setHorizontalHeaderLabels(headers);
    ui->tbw_dataverify->verticalHeader()->setVisible(true);
    ui->tbw_dataverify->setAlternatingRowColors(true);
    ui->tbw_dataverify->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_dataverify->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_dataverify->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::NoEditTriggers);
    FlowAlarmDelegate *delegate = new FlowAlarmDelegate(ui->tbw_dataverify);
    ui->tbw_dataverify->setItemDelegate(delegate);

    // 导出按钮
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
    // 过滤按钮（radio 切换时联动关键字搜索）
    auto applyFilters = [this]() {
        QString keyword = ui->le_filter_coherence->text().trimmed();
        for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
            bool show = true;

            // 类型过滤
            QString type = ui->tbw_dataverify->item(row, 2)
                           ? ui->tbw_dataverify->item(row, 2)->text() : "";
            if (ui->rdo_yx_page2->isChecked() && type != "遥信") show = false;
            if (ui->rdo_yc_page2->isChecked() && type != "遥测") show = false;

            // 关键字过滤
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
    };

    connect(ui->rdo_all_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyFilters();
    });
    connect(ui->rdo_yx_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyFilters();
    });
    connect(ui->rdo_yc_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyFilters();
    });

    // 关键字搜索过滤
    connect(ui->le_filter_coherence, &QLineEdit::textChanged, this, [=](const QString &) {
        applyFilters();
    });

    // 单击行显示详情
    connect(ui->tbw_dataverify, &QTableWidget::cellClicked, this, [=](int row, int) {
        auto *refItem = ui->tbw_dataverify->item(row, 5);
        if (!refItem) return;
        QString ref = refItem->text().trimmed();
        if (ref.isEmpty()) return;

        // 解析 Reference 格式: IEDNAME/LDINST$FC$DO$DA
        // 或 IEDNAME/LDINST/LN$FC$DO$DA
        QString iedName, ldInst, lnClass, fc, doName, daName;

        // 尝试分解: 第一部分 IED, 第二部分 LD
        int slash1 = ref.indexOf('/');
        if (slash1 > 0) {
            iedName = ref.left(slash1);
            QString rest = ref.mid(slash1 + 1);

            // 找第二个 / 或第一个 $
            int slash2 = rest.indexOf('/');
            int dollar  = rest.indexOf('$');

            if (slash2 > 0 && (dollar < 0 || slash2 < dollar)) {
                // 有 LN: IED/LD/LN$FC$DO$DA
                ldInst = rest.left(slash2);
                rest = rest.mid(slash2 + 1);
            } else if (dollar > 0) {
                // 无 LN: IED/LD$FC$DO$DA
                ldInst = rest.left(dollar);
                rest = rest.mid(dollar);
            }

            // 解析 $FC$DO$DA
            QStringList parts = rest.split('$', Qt::SkipEmptyParts);
            if (parts.size() >= 1) {
                // 第一个可能是 LN 或 FC
                // 如果前面没提取到 LN 且这部分不是 FC 关键字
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

        // 构建详情文本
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

    // 以主站点表（Excel）为基准
    if (!QFileInfo(m_selected_ExcelFile).isFile()) {
        qDebug() << "No Excel file selected.";
        QMessageBox::warning(this, "警告", "请先导入主站点表！");
        return;
    }

    XlsxParser parser;
    auto yxList = parser.parseFlexible(m_selected_ExcelFile, true);
    auto ycList = parser.parseFlexible(m_selected_ExcelFile, false);

    int totalExcel = yxList.size() + ycList.size();
    if (totalExcel == 0) {
        qDebug() << "No points found in Excel file.";
        return;
    }

    // 加载 DB 点，按 ioa 建立索引以便快速查找
    QMap<int, QVariantMap> dbByIoa;
    if (DBManager::instance().isProjectOpen()) {
        auto allPoints = DBManager::instance().loadAllPoints();
        for (const auto &pt : allPoints) {
            int ioa = pt["ioa"].toInt();
            if (ioa > 0)
                dbByIoa[ioa] = pt;
        }
    }

    // point_type → 中文
    auto typeToString = [](int type) -> QString {
        switch (type) {
            case 1: return "遥信";
            case 2: return "遥测";
            case 3: return "遥控";
            case 4: return "遥调";
            default: return QString("未知(%1)").arg(type);
        }
    };

    auto addRows = [&](const QList<XlsxPointEx> &list, const QString &typeName) {
        for (const auto &excelPt : list) {
            int row = ui->tbw_dataverify->rowCount();
            ui->tbw_dataverify->insertRow(row);

            // Col 0: 主站点号（始终来自 Excel）
            ui->tbw_dataverify->setItem(row, 0, new QTableWidgetItem(
                QString::number(excelPt.id)));

            // Col 1: 主站点名称（始终来自 Excel）
            ui->tbw_dataverify->setItem(row, 1, new QTableWidgetItem(
                excelPt.signalName));

            auto it = dbByIoa.find(excelPt.id);
            if (it == dbByIoa.end())
                continue; // DB 无映射，后几列为空

            const QVariantMap &dbPt = it.value();

            // Col 2: 类型
            ui->tbw_dataverify->setItem(row, 2, new QTableWidgetItem(typeName));

            // Col 3: IOA
            int ioa = dbPt["ioa"].toInt();
            ui->tbw_dataverify->setItem(row, 3, new QTableWidgetItem(
                QString::number(ioa)));

            // Col 4: RCD点名
            ui->tbw_dataverify->setItem(row, 4, new QTableWidgetItem(
                dbPt["rcd_point_name"].toString()));

            // Col 5: SCD Reference
            QString ref = dbPt["reference"].toString();
            auto *refItem = new QTableWidgetItem(ref);
            refItem->setToolTip(ref);
            ui->tbw_dataverify->setItem(row, 5, refItem);

            // Col 6: IED名称
            ui->tbw_dataverify->setItem(row, 6, new QTableWidgetItem(
                dbPt["ied_name"].toString()));
        }
    };

    addRows(yxList, "遥信");
    addRows(ycList, "遥测");

    int yxCount = 0, ycCount = 0;
    for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r) {
        auto *typeItem = ui->tbw_dataverify->item(r, 2);
        if (!typeItem) continue;
        QString t = typeItem->text();
        if (t == "遥信") yxCount++;
        else if (t == "遥测") ycCount++;
    }

    ui->tbw_dataverify->resizeColumnsToContents();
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
    // 先执行本页点位一致性校验
    slot_verifyCoherence();

    // ---- SCD / RCD 专项校核 ----
    runValidateCheck();
}

void MainWindow::updateCoherenceStats()
{
    int yxCount = 0, ycCount = 0, passCount = 0, failCount = 0;
    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        auto *typeItem = ui->tbw_dataverify->item(row, 2);
        auto *statusItem = ui->tbw_dataverify->item(row, 7);
        if (typeItem) {
            if (typeItem->text() == "遥信") yxCount++;
            else if (typeItem->text() == "遥测") ycCount++;
        }
        if (statusItem) {
            if (statusItem->text().startsWith("√")) passCount++;
            else if (statusItem->text().startsWith("×")) failCount++;
        }
    }
    int total = yxCount + ycCount;
    double rate = passCount + failCount > 0
        ? (double)passCount / (passCount + failCount) * 100.0 : 0.0;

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

    // 清空状态列 (Col 6)
    int statusCol = 7;
    for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        ui->tbw_dataverify->setItem(row, statusCol, new QTableWidgetItem(""));
        for(int col = 0; col < ui->tbw_dataverify->columnCount(); ++col) {
            QTableWidgetItem *it = ui->tbw_dataverify->item(row, col);
            if (it)
                it->setBackground(Qt::white);
        }
    }

    // 若表格为空，尝试从已导入的文件刷新数据
    if (ui->tbw_dataverify->rowCount() == 0) {
        refreshDataVerifyTable();
    }
    if (ui->tbw_dataverify->rowCount() == 0) {
        QMessageBox::warning(this, "提示", "表格为空，请先在「数据导入」页导入文件。");
        return;
    }

    if(!QFileInfo(m_selected_ExcelFile).isFile() ||
       !QFileInfo(m_selected_SCDFile).isFile() ||
       !QFileInfo(m_selected_RCDFile).isFile()) {
        QMessageBox::warning(this, "警告", "请先导入EXCEL、SCD和RCD文件！");
        return;
    }

    if (!m_page61850) {
        QMessageBox::warning(this, "错误", "页面未初始化");
        return;
    }
    if (!delegate) {
        qWarning() << "FlowAlarmDelegate not found";
        return;
    }

    // 辅助：安全获取单元格内容
    auto cellText = [&](int row, int col) -> QString {
        auto *it = ui->tbw_dataverify->item(row, col);
        return it ? it->text() : QString();
    };

    PowerDictManager::instance().load("./dict");
    PowerPointEnginePro::init();

    int passCount = 0, failCount = 0;
    for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        // 列布局: 0=主站点号  1=主站点名称  2=类型  3=IOA  4=RCD点名  5=SCD Reference  6=IED名称  7=校验结果
        QString masterName = cellText(row, 1);  // 主站点名称
        QString ioa        = cellText(row, 3);  // IOA
        QString rcdName    = cellText(row, 4);  // RCD点名

        // 1. 有无 IOA
        if (ioa.isEmpty()) {
            ui->tbw_dataverify->setItem(row, statusCol, new QTableWidgetItem("× 无对应点"));
            delegate->addAlarmRow(row);
            failCount++;
            continue;
        }

        // 2. 有 IOA，比对主站名称与 RCD 名称的相似度
        double score = PowerPointEnginePro::match(masterName, rcdName);
        if (score >= 0.5) {
            ui->tbw_dataverify->setItem(row, statusCol, new QTableWidgetItem("√ 匹配"));
            passCount++;
        } else {
            ui->tbw_dataverify->setItem(row, statusCol,
                new QTableWidgetItem(QString("× 名称不匹配(%1%)").arg(score * 100, 0, 'f', 0)));
            delegate->addAlarmRow(row);
            failCount++;
        }
    }

    ui->tbw_dataverify->resizeColumnsToContents();

    // 刷新统计
    updateCoherenceStats();
}

void MainWindow::runValidateCheck()
{
    // 基于 DB 中已存储的 IED/Point 数据执行 SCD+RCD 校核
    if (!DBManager::instance().isProjectOpen())
        return;

    auto ieds = DBManager::instance().loadIeds();
    if (ieds.isEmpty()) {
        qDebug() << "No IED data in DB, skip validation";
        return;
    }

    // 构造 IEDInfo 列表（从 QVariantMap 转为 IEDInfo）
    QVector<IEDInfo> iedList;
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

        // 加载该 IED 的点
        auto pts = DBManager::instance().loadPointsByIed(row["id"].toInt());
        for (const auto &pt : pts) {
            Point p;
            p.ldInst     = pt["ld_inst"].toString();
            p.lnClass    = pt["ln_class"].toString();
            p.lnInst     = pt["ln_inst"].toString();
            p.doName     = pt["do_name"].toString();
            p.daName     = pt["da_name"].toString();
            p.fc         = pt["fc"].toString();
            p.reference  = pt["reference"].toString();
            p.desc       = pt["description"].toString();
            ied.points.append(p);
        }
        iedList.append(ied);
    }

    // 解析当前 RCD 文件
    RcdParser rcdParser;
    bool rcdLoaded = false;
    if (!m_selected_RCDFile.isEmpty() && QFile::exists(m_selected_RCDFile)) {
        rcdLoaded = rcdParser.parse(m_selected_RCDFile);
    }

    // 执行校核
    ValidatorManager vm;
    ValidateResult result;
    vm.validateScd(iedList, result);
    if (rcdLoaded) {
        vm.validateRcd(rcdParser, result);
        vm.validateMapping(iedList, rcdParser, result);
    }

    // 缓存结果
    m_lastValidateResult = result;

    // ---- 更新校验总览页 ----
    {
        // 工程信息
        if (ui->lbl_overview_project) {
            QSettings info(m_currentProjectDir + "/project_info.ini", QSettings::IniFormat);
            ui->lbl_overview_project->setText(info.value("Info/name").toString());
        }

        // 文件版本（从 project_file 表查询）
        auto &db = DBManager::instance();
        auto getVer = [&](int fileType) {
            auto files = db.getProjectFiles(fileType);
            for (const auto &f : files)
                if (f["is_current"].toInt() == 1) return f["version"].toString();
            return files.isEmpty() ? QString("—") : files.first()["version"].toString();
        };
        if (ui->lbl_overview_scdver)   ui->lbl_overview_scdver->setText(getVer(1));
        if (ui->lbl_overview_rcdver)   ui->lbl_overview_rcdver->setText(getVer(2));
        if (ui->lbl_overview_pointver) ui->lbl_overview_pointver->setText(getVer(4));

        // 健康状态（从 items 直接统计，排除 Info 级别的影响）
        int realErr = 0, realWarn = 0, realPass = 0;
        for (const auto &item : result.items) {
            if (item.level == "Error")         realErr++;
            else if (item.level == "Warning")  realWarn++;
            else                               realPass++;
        }
        int realTotal = realErr + realWarn + realPass;
        double rate = realTotal > 0 ? (double)realPass / realTotal * 100.0 : 100.0;

        if (ui->lbl_overview_rate)
            ui->lbl_overview_rate->setText(QString("一致率：%1%").arg(rate, 0, 'f', 2));
        if (ui->progress_overview) {
            ui->progress_overview->setValue(qBound(0, (int)rate, 100));
            ui->progress_overview->setFormat(QString("%1%").arg(rate, 0, 'f', 1));
        }
        if (ui->lbl_overview_err)   ui->lbl_overview_err->setText(QString("Error: %1").arg(realErr));
        if (ui->lbl_overview_warn)  ui->lbl_overview_warn->setText(QString("Warning: %1").arg(realWarn));
        if (ui->lbl_overview_pass)  ui->lbl_overview_pass->setText(QString("Pass: %1").arg(realPass));

        // 模块状态
        auto updateModule = [&](QLabel *lbl, const QString &name, const QString &category) {
            int e = 0, w = 0;
            for (const auto &item : result.items) {
                if (item.category == category) {
                    if (item.level == "Error") e++;
                    else if (item.level == "Warning") w++;
                }
            }
            QString status;
            if (e > 0)      status = QString("🔴 FAIL（%1）").arg(e);
            else if (w > 0) status = QString("🟡 WARNING（%1）").arg(w);
            else            status = "🟢 PASS";
            lbl->setText(QString("%1  %2").arg(name, -16).arg(status));
        };
        if (ui->lbl_module_file)    updateModule(ui->lbl_module_file,    "SCD校验",     "SCD");
        if (ui->lbl_module_mapping) updateModule(ui->lbl_module_mapping, "SCD↔RCD一致性", "Mapping");
        if (ui->lbl_module_comm)    updateModule(ui->lbl_module_comm,    "通信配置",     "Comm");
        if (ui->lbl_module_test)    updateModule(ui->lbl_module_test,    "自动对点",     "Test");

        // 统计信息
        int scdPts = 0, rcdPts = 0, pointPts = 0;
        for (const auto &ied : DBManager::instance().loadIeds()) {
            scdPts += DBManager::instance().loadPointsByIed(ied["id"].toInt()).size();
        }
        // RCD 点数来自已解析的 RCD 文件
        if (rcdLoaded) {
            rcdPts = rcdParser.yxList().size() + rcdParser.ycList().size();
        }
        // 主站点表点数从数据库读取
        pointPts = DBManager::instance().loadAllPoints().size();

        if (ui->lbl_stat_scdpoints)   ui->lbl_stat_scdpoints->setText(QString::number(scdPts));
        if (ui->lbl_stat_rcdpoints)   ui->lbl_stat_rcdpoints->setText(QString::number(rcdPts));
        if (ui->lbl_stat_pointpoints) ui->lbl_stat_pointpoints->setText(QString::number(pointPts));
        if (ui->lbl_stat_mappedval)      ui->lbl_stat_mappedval->setText(QString::number(realPass));
        if (ui->lbl_stat_unmappedval)    ui->lbl_stat_unmappedval->setText(QString::number(realErr));
        if (ui->lbl_stat_duplicateval)   ui->lbl_stat_duplicateval->setText("0");

        // 最近问题（取前 5 条 Error/Warning）
        ui->tbw_recent_issues->setRowCount(0);
        int issueCount = 0;
        for (const auto &item : result.items) {
            if (item.level == "Info") continue;
            if (++issueCount > 5) break;

            int row = ui->tbw_recent_issues->rowCount();
            ui->tbw_recent_issues->insertRow(row);

            QString icon = item.level == "Error" ? "🔴" : "🟡";
            ui->tbw_recent_issues->setItem(row, 0,
                new QTableWidgetItem(QString("%1 [%2] %3").arg(icon, item.code, item.title)));
            ui->tbw_recent_issues->setItem(row, 1, new QTableWidgetItem(item.description));

            auto *btnView = new QPushButton("查看");
            ui->tbw_recent_issues->setCellWidget(row, 2, btnView);
        }
    }

    // 切换到校验总览页
    ui->tab_vertify->setCurrentIndex(0);
}

void MainWindow::syncMasterInfoFromExcel()
{
    if (!DBManager::instance().isProjectOpen())
        return;
    if (m_selected_ExcelFile.isEmpty() || !QFile::exists(m_selected_ExcelFile))
        return;

    XlsxParser parser;
    auto yxList = parser.parseFlexible(m_selected_ExcelFile, true);
    auto ycList = parser.parseFlexible(m_selected_ExcelFile, false);

    auto &db = DBManager::instance();
    int updatedYx = 0, updatedYc = 0;

    for (const auto &p : yxList) {
        if (db.updatePointMasterInfoByIoa(p.id, p.id, p.signalName))
            updatedYx++;
    }
    for (const auto &p : ycList) {
        if (db.updatePointMasterInfoByIoa(p.id, p.id, p.signalName))
            updatedYc++;
    }

    qDebug() << "[syncMasterInfoFromExcel] 遥信回写" << updatedYx
             << "条，遥测回写" << updatedYc << "条，共"
             << (updatedYx + updatedYc) << "条";
}

void MainWindow::filterFileValidateTable()
{
    // 旧的过滤方法不再使用，保留空实现避免链接错误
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

void MainWindow::onValidateFile()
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
        auto ieds = DBManager::instance().loadIeds();
        if (!ieds.isEmpty()) {
            QVector<IEDInfo> iedList;
            for (const auto &row : qAsConst(ieds)) {
                IEDInfo ied;
                ied.name         = row["name"].toString();
                ied.manufacturer = row["manufacturer"].toString();
                ied.desc         = row["description"].toString();
                AccessPointInfo ap;
                ap.name = row["access_point"].toString();
                ap.ip   = row["ip"].toString();
                if (!ap.name.isEmpty()) ied.accessPoints.append(ap);
                auto pts = DBManager::instance().loadPointsByIed(row["id"].toInt());
                for (const auto &pt : pts) {
                    Point p;
                    p.ldInst  = pt["ld_inst"].toString();
                    p.lnClass = pt["ln_class"].toString();
                    p.lnInst  = pt["ln_inst"].toString();
                    p.doName  = pt["do_name"].toString();
                    p.daName  = pt["da_name"].toString();
                    p.fc      = pt["fc"].toString();
                    p.reference = pt["reference"].toString();
                    p.desc    = pt["description"].toString();
                    ied.points.append(p);
                }
                iedList.append(ied);
            }
            vm.validateScd(iedList, m_lastValidateResult);
        }
    }

    // RCD 校验
    if (selectedCategories.contains("RCD")) {
        RcdParser rcdParser;
        if (rcdParser.parse(m_selected_RCDFile)) {
            vm.validateRcd(rcdParser, m_lastValidateResult);

            // 如果同时选了 SCD，还做一致性校核
            if (selectedCategories.contains("SCD") && DBManager::instance().isProjectOpen()) {
                auto ieds = DBManager::instance().loadIeds();
                if (!ieds.isEmpty()) {
                    QVector<IEDInfo> iedList;
                    for (const auto &row : qAsConst(ieds)) {
                        IEDInfo ied;
                        ied.name = row["name"].toString();
                        ied.manufacturer = row["manufacturer"].toString();
                        ied.desc = row["description"].toString();
                        AccessPointInfo ap;
                        ap.name = row["access_point"].toString();
                        ap.ip   = row["ip"].toString();
                        if (!ap.name.isEmpty()) ied.accessPoints.append(ap);
                        auto pts = DBManager::instance().loadPointsByIed(row["id"].toInt());
                        for (const auto &pt : pts) {
                            Point p;
                            p.ldInst  = pt["ld_inst"].toString();
                            p.lnClass = pt["ln_class"].toString();
                            p.lnInst  = pt["ln_inst"].toString();
                            p.doName  = pt["do_name"].toString();
                            p.daName  = pt["da_name"].toString();
                            p.fc      = pt["fc"].toString();
                            p.reference = pt["reference"].toString();
                            p.desc    = pt["description"].toString();
                            ied.points.append(p);
                        }
                        iedList.append(ied);
                    }
                    vm.validateMapping(iedList, rcdParser, m_lastValidateResult);
                }
            }
        }
    }

    // 主站点表校验
    if (selectedCategories.contains("PointTable")) {
        vm.validatePointTable(m_selected_ExcelFile, m_lastValidateResult);
    }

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
    QString keyword = ui->le_filter_coherence->text().trimmed();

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
    int fvErr = 0, fvWarn = 0, fvInfo = 0;
    for (const auto &item : filtered) {
        if (item.level == "Error")      fvErr++;
        else if (item.level == "Warning") fvWarn++;
        else fvInfo++;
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

void MainWindow::onExportValidateReport()
{
    // 校验结果为空时提示
    if (m_lastValidateResult.items.isEmpty()) {
        QMessageBox::information(this, "提示", "暂无校验结果，请先点击「开始校验」。");
        return;
    }

    QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    QString savePath = QFileDialog::getSaveFileName(this, "导出校验报告",
        lastDir + "/校验报告.csv", "CSV文件(*.csv)");
    if (savePath.isEmpty()) return;

    QFile file(savePath);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, "错误", "无法创建文件");
        return;
    }

    // UTF-8 BOM（Excel 识别中文必需）
    file.write("\xEF\xBB\xBF");

    // CSV 字段转义
    auto csvField = [](const QString &raw) -> QByteArray {
        QByteArray escaped = raw.toUtf8();
        if (raw.contains(',') || raw.contains('"') || raw.contains('\n') || raw.contains('\r')) {
            QByteArray quoted;
            quoted += '"';
            for (int i = 0; i < escaped.size(); ++i) {
                char c = escaped[i];
                if (c == '"') quoted += "\"\"";
                else quoted += c;
            }
            quoted += '"';
            return quoted;
        }
        return escaped;
    };

    auto writeLine = [&](const QByteArray &line) {
        file.write(line);
        file.write("\n");
    };

    writeLine(QByteArray("等级,错误码,分类,对象,描述,建议"));

    // 收集勾选的文件类型
    QStringList selectedCategories;
    if (ui->chk_fv_scd->isChecked())        selectedCategories << "SCD";
    if (ui->chk_fv_rcd->isChecked())        selectedCategories << "RCD";
    if (ui->chk_fv_cime->isChecked())       selectedCategories << "CIME";
    if (ui->chk_fv_pointtable->isChecked()) selectedCategories << "PointTable";

    for (const auto &item : m_lastValidateResult.items) {
        if (!selectedCategories.contains(item.category))
            continue;
        QByteArray line;
        line += csvField(item.level) + ',' +
                csvField(item.code) + ',' +
                csvField(item.category) + ',' +
                csvField(item.objectName) + ',' +
                csvField(item.description) + ',' +
                csvField(item.suggestion);
        writeLine(line);
    }

    file.close();
    QMessageBox::information(this, "提示", "校验报告已导出");
}

void MainWindow::onValidateCategorySelected(QTreeWidgetItem *current, QTreeWidgetItem *prev)
{
    Q_UNUSED(current);
    Q_UNUSED(prev);
    // 校验分类树已移除，保留空实现避免链接错误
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
    m_currentProjectDir = projectDir;

    // 从 project_info.ini 读取工程名称
    QSettings info(projectDir + "/project_info.ini", QSettings::IniFormat);
    QString projName = info.value("Info/name").toString();
    QString stationName = info.value("Info/stationName").toString();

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

    // 主站点表数据回写 point 表
    syncMasterInfoFromExcel();

    // 预刷新一致性校验表格
    refreshDataVerifyTable();
    // 清空校验结果列
    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row)
        ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem(""));
    updateCoherenceStats();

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
        m_page61850->loadFromDB();
    } else {
        qDebug() << "No SCD file found for this project";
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
        if (m_currentProjectDir == 0) {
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

    // 将选中的 IED 及点位写入数据库（无 projectId，因为每个 DB 属于单一工程）
    if (!selectedIedNames.isEmpty()) {
        qDebug() << "=== DB write: selectedIedNames.size=" << selectedIedNames.size()
                 << "m_parsedIedData.size=" << m_parsedIedData.size();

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

                DBManager::instance().savePoint(
                    iedId,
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
