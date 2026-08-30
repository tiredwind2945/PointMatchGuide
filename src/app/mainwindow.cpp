#include "mainwindow.h"
#include <QTimer>
#include "./ui_mainwindow.h"
#include "importscddialog.h"
#include "ui/dialogs/applauncherdialog.h"
#include "ui/dialogs/iec104clientdialog.h"
#include "simu104controller.h"
#include "simu61850controller.h"
#include "importcontroller.h"
#include "validationcontroller.h"
#include "networkconfigcontroller.h"
#include "channelconfigcontroller.h"
#include "linuxdirectlinkroutecontroller.h"
#include "core/linuxdirectlinkroutepolicy.h"
#include "stationremotecheckengine.h"
#include "ui/controllers/pointmatchtransportadapter.h"
#include "stationremotecheckcontroller.h"
#include "core/masterstationpointmatchengine.h"
#include "core/sequenceforwardingengine.h"
#include "ui/controllers/masterstationpointmatchcontroller.h"
#include "ui/controllers/sequenceforwardingcontroller.h"
#include "backendverifycontroller.h"
#include "reportpagecontroller.h"
#include "logging/logmanager.h"
#include "ui/dialogs/logwindow.h"
#include "logging/logcategories.h"
#include "ui/simuuihelper.h"
#include "./include/constexprstring.h"
#include "./include/networkhelper.h"
#include "powerdictmanager.h"
#include "powerpointenginepro.h"
#include "dbmanager.h"
#include "projectmanager.h"
#include "usermanagerdialog.h"
#include "include/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 3, "RcdParser ABI mismatch");
#include "import/scdworker.h"
#include "projecteditdialog.h"
#include "projectmode.h"
#include "core/iec61850clientreadinesspolicy.h"
#include "simu104senddialog.h"
#include "protocol61850dialog.h"
#include "models/simu104filterproxy.h"
#include "models/simu61850filterproxy.h"
#include "validate/validatormanager.h"
#include <QComboBox>
#include <QApplication>
#include <QMessageBox>
#include <QSettings>
#include <QFileDialog>
#include <QThread>
#include <QTimer>
#include <QDateTime>
#include <QRadioButton>
#include <QInputDialog>
#include <QSplitter>
#include <QTreeView>
#include <QStandardItemModel>
#include <QHeaderView>
#include <QListWidget>
#include <QMap>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QtMath>
#include <QClipboard>
#include <QTimer>
#include <QStandardPaths>
#include <QFile>
#include <QDir>
#include <QtGlobal>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QButtonGroup>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QProcess>
#include <QSet>
#include <QProgressDialog>
#include <QSignalBlocker>
#include <QMenu>
#include <QSqlDatabase>
#include <QSqlError>
MainWindow *MainWindow::mainwindow_pointer = nullptr;
MainWindow::MainWindow(QWidget *parent)
    : QWidget(parent)
    , ui(std::make_unique<Ui::MainWindow>())
{
    ui->setupUi(this);
    mainwindow_pointer = this;

    // 日志系统：全局消息处理器（无单例，实例归主窗口持有）
    m_logManager = new LogManager(this);
    m_logManager->install();
    const QString logIni = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                           + "/logging.ini";
    if (QFile::exists(logIni))
        m_logManager->loadRules(logIni);
    qCInfo(logApp, "PointMatchGuide 启动 版本=%s",
           qUtf8Printable(QCoreApplication::applicationVersion()));

    // 对点工作页 模拟控制器（持有 ui 与主窗口，供 104/61850 模拟页联动）
    m_simu104Ctrl = new Simu104Controller(ui.get(), this);
    m_simu61850Ctrl = std::make_unique<Simu61850Controller>(ui.get(), this);

    // 数据导入页~3 控制器（数据导入 / 静态校验 / 通道与网络配置）
    m_importCtrl = std::make_unique<ImportController>(ui.get(), this);
    m_validationCtrl = std::make_unique<ValidationController>(ui.get(), this);
    m_netConfigCtrl = std::make_unique<NetworkConfigController>(ui.get(), this);
    m_channelCtrl = std::make_unique<ChannelConfigController>(ui.get(), this, m_netConfigCtrl.get());
    m_linuxDirectLinkRouteCtrl = std::make_unique<LinuxDirectLinkRouteController>(this);
#ifdef Q_OS_WIN
    // 双直连路由依赖 Linux 内核的 ip/sysctl；Windows 不展示不可用操作。
    ui->chk_61850_linux_direct_link->setChecked(false);
    ui->chk_61850_linux_direct_link->setVisible(false);
#endif

    // SCD 导入结束后刷新 61850 模拟点表与第三页 61850 通道配置
    connect(m_importCtrl.get(), &ImportController::scdImportFinished, this, [this](bool ok) {
        Q_UNUSED(ok);
        if (m_simu61850Ctrl) {
            m_simu61850Ctrl->setScdFile(m_selected_SCDFile);
            m_simu61850Ctrl->reloadFromDB();
            // 初次加载 SCD：用 DOI 描述刷新点表名称列（导入已同源解析，
            // 此处仅兜底；服务启动/重新加载不再重复解析）
            m_simu61850Ctrl->applyP6DescsToModel();
        }
        if (m_currentProjectId > 0)
            m_channelCtrl->loadProtocol61850ConfigToUI(m_currentProjectId);
    });
    // 任一数据源导入都会重建或补充映射，自动对点表必须同步刷新。
    connect(m_importCtrl.get(), &ImportController::dataImported, this, [this]() {
        // 数据源变化后立即重载一致性表格，使主站点表导入后恢复主站三列，
        // 同时载入本次重建得到的主站关联，不必等待用户切换页面。
        if (m_validationCtrl)
            m_validationCtrl->refreshDataVerifyTable();
        if (m_stationCheckCtrl)
            m_stationCheckCtrl->reloadPointTable();
        if (m_masterStationPointMatchController)
            m_masterStationPointMatchController->reloadMappings();
        if (m_sequenceForwardingController)
            m_sequenceForwardingController->reloadTaskTables();
    });

    this->initUI();
}

MainWindow::~MainWindow()
{
    // UI 尚存活时先终止业务与通信，避免 QObject 子对象析构阶段仍有协议回调。
    if (m_stationCheckEngine)
        m_stationCheckEngine->stop();
    if (m_sequenceForwardingEngine)
        m_sequenceForwardingEngine->stop();
    if (m_masterStationPointMatchEngine)
        m_masterStationPointMatchEngine->stop();
    if (m_simu104Ctrl)
        m_simu104Ctrl->shutdown();
    if (m_simu61850Ctrl && !m_simu61850Ctrl->shutdownAndWait())
        qCritical() << "主窗口退出：61850 通信线程未能在限定时间内结束";
    mainwindow_pointer = nullptr;
}

void MainWindow::initUI()
{
    this->setWindowTitle("自动对点向导");
    // 窗口图标：SVG 必须先经 QPixmap 加载再包成 QIcon。
    // 直接 QIcon("xxx.svg") 走 SVG 图标引擎（qsvgicon），在该 Qt 5.15.2 (msvc2019_64)
    // 构建上会破坏堆导致启动闪退（已实测二分确认）；QPixmap 走图片格式插件（qsvg），
    // 稳定可用（下方 logo 与 QSS 图片均走此路径）。
    this->setWindowIcon(QIcon(QPixmap(":/resources/appicon.svg")));
    ui->lbl_logo->setPixmap(QPixmap(":/resources/stategrid_h1_white.svg").scaled(150, 50, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    // temp hide (保留 btn_login 隐藏)
    ui->btn_login->hide();

    m_recentMenu = nullptr;

    ui->stepBar->setStepCount(5);
    ui->stepBar->setStepTitles(WISCOM::VAR::LS_STEPBAR_TITLE);

    this->initImportPage();
    this->initValidationPage();
    this->initChannelConfigPage();
    this->initPointCheckPage();
    this->initAcceptanceReportPage();

    // signal-slot
    // 主页“全部应用”入口：打开类安卓应用列表
    connect(ui->btn_all_apps, &QPushButton::clicked, this, [this]() {
        AppLauncherDialog dlg(this);
        dlg.exec();
    });
    // 日志窗口入口
    connect(ui->btn_log, &QPushButton::clicked, this, [this]() {
        if (!m_logWindow)
            m_logWindow = new LogWindow(m_logManager, this);
        m_logWindow->show();
        m_logWindow->raise();
        m_logWindow->activateWindow();
    });
    const auto stopCommunicationServices = [this]() {
        // 先以明确原因停止所有业务任务，再关闭底层通信；避免状态被解释为正常完成。
        if (m_stationCheckCtrl)
            m_stationCheckCtrl->handleAllChannelsDisconnected();
        if (m_masterStationPointMatchController)
            m_masterStationPointMatchController->handleAllChannelsDisconnected();
        if (m_sequenceForwardingEngine)
            m_sequenceForwardingEngine->stop();
        if (m_simu104Ctrl)
            m_simu104Ctrl->disconnectChannel();
        if (m_simu61850Ctrl)
            m_simu61850Ctrl->stopServer();
    };
    connect(ui->btn_disconnect_all, &QPushButton::clicked,
            this, stopCommunicationServices);
    connect(ui->btn_master_station_disconnect_all, &QPushButton::clicked,
            this, stopCommunicationServices);
    connect(ui->btn_sequence_forwarding_disconnect_all, &QPushButton::clicked,
            this, stopCommunicationServices);
    connect(ui->chk_master_station_advanced, &QCheckBox::toggled,
            this, &MainWindow::setMasterStationAdvancedDebugVisible);
        connect(ui->chk_sequence_forwarding_advanced, &QCheckBox::toggled,
            this, &MainWindow::setSequenceForwardingAdvancedDebugVisible);

    connect(ui->stepBar, &StepBar::stepClicked, this, [=](int step){
        ui->stepBar->setCurrentStep(step);
        ui->stk_main->setCurrentIndex(step - 1);

        if (step == 2) {
            if (m_validationCtrl)
                m_validationCtrl->refreshValidationPage();
        } else if(step == 4) {
            // 进入数据模拟页时刷新通道 IP 标签
            if (m_simu104Ctrl) m_simu104Ctrl->refreshIpLabels();
            if (m_simu61850Ctrl) m_simu61850Ctrl->refreshIpLabels();
        } else if (step == 5) {
            // 进入验收报告页时重新生成报告（对点/后台验证结果可能已变化）
            if (m_reportCtrl) m_reportCtrl->refresh();
        }
    });
}

void MainWindow::initImportPage()
{
    if (m_importCtrl) m_importCtrl->init();
}

void MainWindow::initValidationPage()
{
    if (m_validationCtrl) m_validationCtrl->init();
}

void MainWindow::initChannelConfigPage()
{
    // ---- 网络部分：网卡联动 / 连接测试 / A-B 网 / IED 表 ----
    m_netConfigCtrl->init();

    // ---- 104 通道互斥组与切换 ----
    auto *channelGroup = setupChannelGroup("rdo_104_channel", &m_currentChannelIndex);
    connect(channelGroup, &QButtonGroup::idClicked, this, [this](int id) {
        if (m_simu104Ctrl) m_simu104Ctrl->setChannelIndex(id);
        m_netConfigCtrl->switchChannel104(
            id, &m_currentChannelIndex,
            [this](int pid, int idx) { m_channelCtrl->saveCurrentChannel104Config(pid, idx); },
            [this](int pid, int idx) { m_channelCtrl->loadChannel104ConfigToUI(pid, idx); },
            [this]() {
                ui->le_104_ip->clear();
                ui->le_104_mask->clear();
                ui->le_104_gateway->clear();
                ui->le_104_remote_ip->clear();
                ui->le_104_remote_port->clear();
                ui->le_104_asdu->clear();
                ui->le_104_timeout->clear();
            });
    });

    // ---- 104 / 61850 / 后台 保存并应用网络 ----
    connect(m_simu104Ctrl, &Simu104Controller::clientStateChanged,
            this, [this](Iec104Client::ConnState state) {
        switch (state) {
        case Iec104Client::Connected:
            m_netConfigCtrl->updateChannelConnStatus(0, "已连接");
            break;
        case Iec104Client::Connecting:
            m_netConfigCtrl->updateChannelConnStatus(0, "连接中...");
            break;
        case Iec104Client::Disconnected:
            m_netConfigCtrl->updateChannelConnStatus(0, "未连接");
            break;
        }
    });
    connect(ui->btn_netconfig_104, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::warning(this, "104应用配置", "请先打开工程！");
            return;
        }
        if (!m_netConfigCtrl->is104TestPassed()) {
            QMessageBox::warning(this, "104保存并连接", "请先完成当前远动地址的连接测试！");
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        QString err = m_channelCtrl->saveSection104(projectId, m_currentChannelIndex);
        if (!err.isEmpty()) {
            QMessageBox::warning(this, "104应用配置", "104配置保存失败:\n" + err);
            return;
        }
        // 本机 A 网配置确认生效后再启动真实 IEC 104 客户端，避免异步提权期间提前建链。
        m_netConfigCtrl->applyNetConfig104([this]() {
            if (m_simu104Ctrl)
                m_simu104Ctrl->connectChannel();
        });
    });
    connect(ui->btn_netconfig_advanced, &QPushButton::clicked, this, [this]() {
        // 弹出 61850 协议配置弹窗
        Protocol61850Dialog dlg(this);
        dlg.setVersion(m_channelCtrl->protocolVersion());
        dlg.setMmsPort(m_channelCtrl->mmsPort());
        dlg.setGooseEnabled(m_channelCtrl->gooseEnabled());
        dlg.setSvEnabled(m_channelCtrl->svEnabled());
        if (dlg.exec() == QDialog::Accepted) {
            m_channelCtrl->setProtocolVersion(dlg.version());
            m_channelCtrl->setMmsPort(dlg.mmsPort());
            m_channelCtrl->setGooseEnabled(dlg.gooseEnabled());
            m_channelCtrl->setSvEnabled(dlg.svEnabled());
            // 弹窗"确定"即持久化协议配置，取消勾选 GOOSE/SV 立即生效；
            // 否则未点"保存并应用"时库中仍为旧值，启动 61850 会额外触发 GOOSE 提权
            if (DBManager::instance().isProjectOpen()) {
                const int projectId = DBManager::instance().currentProjectId();
                const QString err = m_channelCtrl->saveProtocol61850DialogSettings(projectId);
                if (!err.isEmpty())
                    QMessageBox::warning(this, "61850协议配置",
                                         "协议配置保存失败:\n" + err);
                else if (m_simu61850Ctrl)
                    m_simu61850Ctrl->reloadClientReadinessConfig();
            }
        }
    });
    connect(ui->btn_netconfig_61850, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::warning(this, "61850保存配置", "请先打开工程！");
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        QString err = m_channelCtrl->saveSection61850(projectId);
        if (!err.isEmpty()) {
            QMessageBox::warning(this, "61850保存配置", "61850配置保存失败:\n" + err);
            return;
        }
        // 本机 B 网配置确认生效后再启动服务，避免异步提权期间提前绑定失败。
        m_netConfigCtrl->applyNetConfig61850([this](qintptr listenSocket) {
            if (m_simu61850Ctrl) {
                m_simu61850Ctrl->setExternalListenSocket(listenSocket);
                m_simu61850Ctrl->startServer();
            }
        });
    });

    connect(m_simu61850Ctrl.get(), &Simu61850Controller::serverStateChanged,
            this, [this](Ported61850Server::ServerState state) {
        const QString sequenceStatus = state == Ported61850Server::Running
            ? QStringLiteral("61850：服务已启动")
            : (state == Ported61850Server::Starting
                   ? QStringLiteral("61850：服务启动中")
                   : QStringLiteral("61850：服务已停止"));
        if (ui->lbl_sequence_forwarding_61850_status)
            ui->lbl_sequence_forwarding_61850_status->setText(sequenceStatus);
        switch (state) {
        case Ported61850Server::Running:
            m_netConfigCtrl->updateChannelConnStatus(2, "已启动");
            break;
        case Ported61850Server::Starting:
            m_netConfigCtrl->updateChannelConnStatus(2, "启动中...");
            break;
        case Ported61850Server::Stopped:
            m_netConfigCtrl->updateChannelConnStatus(2, "已停止");
            break;
        }
        update61850ClientReceiverStatus();
    });
    connect(m_simu61850Ctrl.get(), &Simu61850Controller::clientCountChanged,
            this, [this](int count) {
        if (ui->lbl_sequence_forwarding_61850_status) {
            if (!m_simu61850Ctrl->isServerRunning()) {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：服务已停止"));
            } else if (count > 0) {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：服务已启动，客户端 %1 个").arg(count));
            } else {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：服务已启动，暂无客户端连接"));
            }
        }
        if (count > 0)
            m_netConfigCtrl->updateChannelConnStatus(2,
                QString("客户端已连接（%1）").arg(count));
        else if (m_simu61850Ctrl->isServerRunning())
            m_netConfigCtrl->updateChannelConnStatus(2, "已启动");
        update61850ClientReceiverStatus();
    });
    connect(m_simu61850Ctrl.get(), &Simu61850Controller::reportReadinessChanged,
            this, [this]() {
        if (!m_simu61850Ctrl->isServerRunning())
            return;
        const bool ready = m_simu61850Ctrl->hasRequiredReportReceivers();
        if (ui->lbl_sequence_forwarding_61850_status) {
            ui->lbl_sequence_forwarding_61850_status->setText(ready
                ? QStringLiteral("61850：至少一个 Client 已连接")
                : QStringLiteral("61850：等待 Client 连接"));
        }
        m_netConfigCtrl->updateChannelConnStatus(
            2, ready ? QStringLiteral("至少一个 Client 已连接")
                     : QStringLiteral("等待 Client 连接"));
        update61850ClientReceiverStatus();
    });
    connect(m_simu61850Ctrl.get(), &Simu61850Controller::clientSessionStateChanged,
            this, [this]() {
        // RptEna 状态不改变转发准入，只刷新接收方会话显示。
        update61850ClientReceiverStatus();
    });
    connect(ui->btn_61850_save_client_receivers, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::warning(this, "报告接收方配置", "请先打开工程！");
            return;
        }
        const QString error = m_channelCtrl->saveClientReceiverConfig(
            DBManager::instance().currentProjectId());
        if (!error.isEmpty()) {
            QMessageBox::warning(this, "报告接收方配置", "配置保存失败：\n" + error);
            return;
        }
        if (m_simu61850Ctrl)
            m_simu61850Ctrl->reloadClientReadinessConfig();
        update61850ClientReceiverStatus();
        if (!ui->chk_61850_linux_direct_link->isChecked()) {
            QMessageBox::information(this, "报告接收方配置",
                "已保存远动机和监控后台的 Client 源 IP 识别配置。");
            return;
        }
        const Protocol61850Config config = DBManager::instance().loadProtocol61850Config(
            DBManager::instance().currentProjectId());
        // 写主机路由只依赖两张物理网卡，不依赖 61850 Server 的 A/B 双网服务开关。
        const LinuxDirectLinkRouteConfig routes{config.remoteDeviceClientIp,
                                                 config.remoteDeviceInterface,
                                                 config.monitoringBackendClientIp,
                                                 config.monitoringBackendInterface};
        const QString routeError = LinuxDirectLinkRoutePolicy::validate(routes);
        if (!routeError.isEmpty()) {
            QMessageBox::warning(this, "报告接收方配置",
                "接收方配置已保存，但未应用双直连路由：\n" + routeError);
            return;
        }
        m_linuxDirectLinkRouteCtrl->apply(routes, [this](bool success, const QString &detail) {
            if (success)
                QMessageBox::information(this, "报告接收方配置",
                    "已保存接收方配置，并应用两条 /32 主机路由及双直连 ARP 参数。"
                    "重启后请按现场系统网络策略重新应用。");
            else
                QMessageBox::warning(this, "报告接收方配置",
                    "接收方配置已保存，但双直连路由应用失败：\n" + detail);
        });
    });

    // ---- 61850 通道互斥组与切换 ----
    auto *g = setupChannelGroup("rdo_61850_channel", &m_current61850ChannelIndex);
    connect(g, &QButtonGroup::idClicked, this, [this](int id) {
        if (m_simu61850Ctrl) {
            m_simu61850Ctrl->setChannelIndex(id);
            m_simu61850Ctrl->refreshIpLabels();
        }
        // 61850 作为服务端时没有逐通道远端配置，切换仅影响模拟页面上下文。
        m_current61850ChannelIndex = id;
    });
}

void MainWindow::update61850ClientReceiverStatus()
{
    if (!m_simu61850Ctrl)
        return;
    const auto updateLabel = [this](QLabel *label, Iec61850ClientRole role) {
        const QString status = m_simu61850Ctrl->clientReceiverStatus(role);
        label->setText(status);
        const bool ready = status.contains(QStringLiteral("已连接"));
        const bool pending = status == QStringLiteral("等待连接")
            || status == QStringLiteral("未配置源 IP");
        label->setStyleSheet(ready
            ? QStringLiteral("color: #228B22; font-weight: bold;")
            : (pending ? QStringLiteral("color: #C86E00;")
                       : QStringLiteral("color: #666666;")));
    };
    updateLabel(ui->lbl_61850_remote_device_client_state,
                Iec61850ClientRole::RemoteDevice);
    updateLabel(ui->lbl_61850_monitoring_backend_client_state,
                Iec61850ClientRole::MonitoringBackend);
}

void MainWindow::startScdImport(const QString &filePath)
{
    if (m_importCtrl) m_importCtrl->startScdImport(filePath);
}

QButtonGroup *MainWindow::setupChannelGroup(const QString &radioPrefix, int *currentIndex)
{
    auto *g = new QButtonGroup(this);
    g->setExclusive(true);
    QAbstractButton *first = nullptr;
    for (int i = 1; i <= 4; ++i) {
        if (auto *b = findChild<QAbstractButton*>(radioPrefix + QString::number(i))) {
            g->addButton(b, i - 1);
            if (!first) first = b;
        }
    }
    if (first) { first->setChecked(true); *currentIndex = 0; }
    return g;
}

void MainWindow::initPointCheckPage()
{
    // ===== A网模拟（104）控制器 =====
    if (m_simu104Ctrl) m_simu104Ctrl->init();

    // ===== B网模拟（61850）控制器 =====
    if (m_simu61850Ctrl) {
        m_simu61850Ctrl->init();
        m_simu61850Ctrl->setScdFile(m_selected_SCDFile);
    }

    // 自动对点执行引擎与控制器（对点工作页 "自动对点" tab，控件在 .ui 中声明）
    m_pointMatchTransport = new PointMatchTransportAdapter(m_simu104Ctrl, m_simu61850Ctrl.get(), this);
    m_stationCheckEngine = new StationRemoteCheckEngine(m_pointMatchTransport, this);
    m_sequenceForwardingEngine = std::make_unique<SequenceForwardingEngine>(m_pointMatchTransport);
    m_stationCheckCtrl = new StationRemoteCheckController(ui.get(), this, m_stationCheckEngine);
    m_stationCheckCtrl->init();

    // 主厂站自动对点使用相反的数据方向：104 接收后按三表映射更新 61850 模型。
    m_masterStationPointMatchEngine = new MasterStationPointMatchEngine(m_pointMatchTransport, this);
    m_masterStationPointMatchController = new MasterStationPointMatchController(
        ui.get(), this, m_masterStationPointMatchEngine);
    m_masterStationPointMatchController->init();

    // 顺序转发按 RCD 类型内顺序创建不可变任务快照，由独立 Engine 调度。
    m_sequenceForwardingController = std::make_unique<SequenceForwardingController>(
        ui.get(), m_sequenceForwardingEngine.get());
    m_sequenceForwardingController->init();
    // 页面切换只补充首次加载；导入完成信号会主动强制刷新，避免大点表反复同步重建。
    connect(ui->tab_point_check_workspace, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == ui->tab_point_check_workspace->indexOf(ui->tab_sequence_forwarding)
            && m_sequenceForwardingController) {
            m_sequenceForwardingController->ensureTaskTablesLoaded();
        }
    });

    // 后台验证控制器（对点工作页 "后台验证" tab：告警导入 + 后台侧比对）
    m_backendCtrl = new BackendVerifyController(
        ui.get(), this, m_stationCheckEngine);
    m_backendCtrl->init();
}

void MainWindow::initAcceptanceReportPage()
{
    // 验收报告控制器（验收报告页：统计展示 + Excel/PDF 导出）
    m_reportCtrl = new ReportPageController(ui.get(), this);
    m_reportCtrl->init();
    if (m_sequenceForwardingController) {
        connect(m_sequenceForwardingController.get(),
                &SequenceForwardingController::reportDataChanged,
                m_reportCtrl, &ReportPageController::refresh);
        connect(m_sequenceForwardingController.get(),
            &SequenceForwardingController::reportNavigationRequested,
            this, [this]() {
                ui->stepBar->setCurrentStep(5);
                ui->stk_main->setCurrentIndex(4);
                if (m_reportCtrl)
                m_reportCtrl->refresh();
            });
    }
    m_reportCtrl->refresh();
}

void MainWindow::slot_openUserManager()
{
    UserManagerDialog dlg(this);
    dlg.exec();
}

void MainWindow::applyProjectMode()
{
    // 页面能力集中由 ProjectMode 定义。master-station 是厂站端执行模式，不能加载
    // 本工具的 104 模拟主站和后台结果判定功能。
    const ProjectMode::UiPolicy policy = ProjectMode::uiPolicy(m_projectMode);

    // ---- 对点工作页 数据模拟页 tab 显隐 ----
    const int idx104 = ui->tab_point_check_workspace->indexOf(ui->tab_debug_104);
    const int idx61850 = ui->tab_point_check_workspace->indexOf(ui->tab_debug_61850);
    const int idxStationCheck = ui->tab_point_check_workspace->indexOf(ui->tab_station_remote_check);
    const int idxMasterStationCheck = ui->tab_point_check_workspace->indexOf(ui->tab_master_station_point_match);
    const int idxSequenceForwarding = ui->tab_point_check_workspace->indexOf(ui->tab_sequence_forwarding);
    const int idxBackend = ui->tab_point_check_workspace->indexOf(ui->tab_backend_verify);
    const bool station = m_projectMode == QLatin1String(ProjectMode::kStationRemoteCheck);
    const bool masterStation = m_projectMode == QLatin1String(ProjectMode::kMasterStationPointMatch);
    const bool sequenceForwarding = m_projectMode == QLatin1String(ProjectMode::kSequenceForwarding);
    // station/master-station 都以各自自动对点页为主工作台，协议页通过高级调试开关显示。
    const bool show104 = masterStation ? m_masterStationAdvancedDebug
                                : policy.simulator104 && (!station || m_stationAdvancedDebug);
    const bool show61850 = masterStation ? m_masterStationAdvancedDebug
                                  : sequenceForwarding ? m_sequenceForwardingAdvancedDebug
                                  : policy.simulator61850 && (!station || m_stationAdvancedDebug);
    if (idx104 >= 0)
        ui->tab_point_check_workspace->setTabVisible(idx104, show104);
    if (idx61850 >= 0)
        ui->tab_point_check_workspace->setTabVisible(idx61850, show61850);
    if (idxStationCheck >= 0)
        ui->tab_point_check_workspace->setTabVisible(idxStationCheck, policy.localPointMatch);
    if (idxMasterStationCheck >= 0)
        ui->tab_point_check_workspace->setTabVisible(idxMasterStationCheck, policy.masterStationPointMatch);
    if (idxSequenceForwarding >= 0)
        ui->tab_point_check_workspace->setTabVisible(idxSequenceForwarding, policy.sequenceForwarding);
    if (idxBackend >= 0)
        ui->tab_point_check_workspace->setTabVisible(idxBackend, policy.backendVerification);
    ui->chk_station_check_advanced->setVisible(station && policy.localPointMatch);
    // 模式刷新只同步状态，不应再次触发页面切换槽。
    const QSignalBlocker advancedBlocker(ui->chk_station_check_advanced);
    ui->chk_station_check_advanced->setChecked(m_stationAdvancedDebug);
    const QSignalBlocker masterStationAdvancedBlocker(ui->chk_master_station_advanced);
    ui->chk_master_station_advanced->setChecked(m_masterStationAdvancedDebug);
    ui->chk_sequence_forwarding_advanced->setVisible(sequenceForwarding && policy.sequenceForwarding);
    const QSignalBlocker sequenceForwardingAdvancedBlocker(ui->chk_sequence_forwarding_advanced);
    ui->chk_sequence_forwarding_advanced->setChecked(m_sequenceForwardingAdvancedDebug);
    // 若当前页被新模式隐藏，切换到该模式第一个可用的厂站端功能页。
    if (!ui->tab_point_check_workspace->isTabVisible(ui->tab_point_check_workspace->currentIndex())) {
        const int preferred = idxSequenceForwarding >= 0 && ui->tab_point_check_workspace->isTabVisible(idxSequenceForwarding)
            ? idxSequenceForwarding
            : (idxMasterStationCheck >= 0 && ui->tab_point_check_workspace->isTabVisible(idxMasterStationCheck)
            ? idxMasterStationCheck
            : (idxStationCheck >= 0 && ui->tab_point_check_workspace->isTabVisible(idxStationCheck)
                ? idxStationCheck : (show104 ? idx104 : idx61850)));
        if (preferred >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(preferred);
    }

    // ---- 通道配置页 通道建立页分组显隐 ----
    ui->grp_netconfig_104->setVisible(policy.channel104);
    ui->grp_netconfig_61850->setVisible(policy.channel61850);
    ui->grp_61850_report_receivers->setVisible(policy.channel61850);
}

void MainWindow::setMasterStationAdvancedDebugVisible(bool visible)
{
    if (m_projectMode != QLatin1String(ProjectMode::kMasterStationPointMatch))
        return;
    if (m_masterStationAdvancedDebug == visible)
        return;
    m_masterStationAdvancedDebug = visible;
    applyProjectMode();
    if (m_masterStationAdvancedDebug) {
        const int idx104 = ui->tab_point_check_workspace->indexOf(ui->tab_debug_104);
        if (idx104 >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idx104);
    } else {
        const int idxMasterStation = ui->tab_point_check_workspace->indexOf(ui->tab_master_station_point_match);
        if (idxMasterStation >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idxMasterStation);
    }
}

void MainWindow::setSequenceForwardingAdvancedDebugVisible(bool visible)
{
    if (m_projectMode != QLatin1String(ProjectMode::kSequenceForwarding))
        return;
    if (m_sequenceForwardingAdvancedDebug == visible)
        return;
    m_sequenceForwardingAdvancedDebug = visible;
    applyProjectMode();
    if (m_sequenceForwardingAdvancedDebug) {
        const int idx61850 = ui->tab_point_check_workspace->indexOf(ui->tab_debug_61850);
        if (idx61850 >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idx61850);
    } else {
        const int idxSequenceForwarding = ui->tab_point_check_workspace->indexOf(
            ui->tab_sequence_forwarding);
        if (idxSequenceForwarding >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idxSequenceForwarding);
    }
}

void MainWindow::setStationAdvancedDebugVisible(bool visible)
{
    if (m_projectMode != QLatin1String(ProjectMode::kStationRemoteCheck))
        return;
    if (m_stationAdvancedDebug == visible)
        return;
    m_stationAdvancedDebug = visible;
    applyProjectMode();
    // 展开时直接进入主站模拟页；收起时 applyProjectMode 会回到自动对点页。
    if (m_stationAdvancedDebug) {
        const int idx104 = ui->tab_point_check_workspace->indexOf(ui->tab_debug_104);
        if (idx104 >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idx104);
    }
}

void MainWindow::showMasterSimDialog()
{
    if (m_masterSimDialog) {
        m_masterSimDialog->showNormal();
        m_masterSimDialog->raise();
        m_masterSimDialog->activateWindow();
        QTimer::singleShot(0, this, [this]() { hide(); });
        return;
    }

    // 主站模拟不进入五步向导，直接使用独立的 IEC 104 主站工作窗口。
    // 使用独立顶层窗口；若以主窗口为 owner，Windows 在隐藏 owner 时可能连带隐藏对话框。
    auto *dialog = new Iec104ClientDialog(nullptr);
    // QDialog 即使 parent 为空仍保持 Qt::Dialog 类型；当承载它的主窗口随后隐藏时，
    // Windows 可能不会为该对话框保留独立任务栏按钮。显式切换为 Qt::Window，
    // 使主站模拟工作台成为真正的应用顶层窗口，并沿用全局应用图标。
    dialog->setWindowFlags(((dialog->windowFlags() & ~Qt::WindowType_Mask) | Qt::Window)
                           | Qt::WindowMinimizeButtonHint
                           | Qt::WindowMaximizeButtonHint
                           | Qt::WindowCloseButtonHint);
    dialog->setWindowIcon(QApplication::windowIcon());
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    dialog->setWindowModality(Qt::NonModal);
    dialog->setWindowTitle(QStringLiteral("主站模拟 - IEC 60870-5-104 客户端"));
    m_masterSimDialog = dialog;
    connect(dialog, &QDialog::finished, this, [this, dialog]() {
        if (m_masterSimDialog == dialog)
            m_masterSimDialog = nullptr;
        // 主站模拟是一次独立工作会话，关闭工作台即关闭隐藏的主窗口并退出。
        QTimer::singleShot(0, this, &QWidget::close);
    });
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    // 工程管理对话框退出或 main.cpp 首次 show 可能发生在当前调用之后，
    // 延迟到事件循环尾部隐藏，确保最终可见窗口只有主站模拟工作台。
    QTimer::singleShot(0, this, [this]() {
        if (m_masterSimDialog)
            hide();
    });
}

bool MainWindow::isMasterSimWorkspaceActive() const
{
    return m_projectMode == QLatin1String(ProjectMode::kMasterStationSimulation)
        && !m_masterSimDialog.isNull();
}

void MainWindow::closeCurrentProject()
{
    if (m_currentProjectDir.isEmpty()) {
        qDebug() << "No project to close.";
        return;
    }
    qDebug() << "Closing project:" << m_currentProjectDir;
    qCInfo(logProject, "关闭工程：%s", qUtf8Printable(m_currentProjectDir));
    if (m_masterSimDialog) {
        m_masterSimDialog->close();
        m_masterSimDialog = nullptr;
    }
    // 先停止任务并保存终态，之后再关闭工程数据库，避免 finished 回调写库失败。
    if (m_stationCheckEngine) m_stationCheckEngine->stop();
    if (m_sequenceForwardingEngine) m_sequenceForwardingEngine->stop();
    if (m_stationCheckCtrl) m_stationCheckCtrl->reset();
    if (m_masterStationPointMatchController) m_masterStationPointMatchController->reset();
    if (m_sequenceForwardingController) m_sequenceForwardingController->reset();

    DBManager::instance().closeProject();
    if (m_logManager) m_logManager->setProjectDir(QString());
    m_currentProjectDir.clear();
    m_currentProjectId = 0;
    m_selected_SCDFile.clear();
    m_selected_RCDFile.clear();
    m_selected_CIMEFile.clear();
    m_selected_ExcelFile.clear();
    if (m_validationCtrl) m_validationCtrl->resetValidationState();
    if (m_validationCtrl) m_validationCtrl->updateOverviewUI();
    // 复位通道配置页 网络控制器的连接测试状态，避免跨工程残留"已连接"
    if (m_netConfigCtrl) m_netConfigCtrl->resetChannelStates();

    // 清空 A网模拟（104）控制器
    if (m_simu104Ctrl) m_simu104Ctrl->shutdown();

    // 停止 B网模拟（61850）控制器
    if (m_simu61850Ctrl) m_simu61850Ctrl->shutdown();

    // 停止自动对点引擎并复位其余面板
    if (m_backendCtrl) m_backendCtrl->reset();
    if (m_reportCtrl) m_reportCtrl->reset();

    // 重置窗口标题
    this->setWindowTitle("自动对点向导");

    // 复位为站内模式主工作台；协议调试页保持默认收起。
    m_projectMode = ProjectMode::defaultMode();
    m_stationAdvancedDebug = false;
    m_masterStationAdvancedDebug = false;
    applyProjectMode();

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
    if (m_validationCtrl) m_validationCtrl->resetValidationState();
    if (m_stationCheckCtrl) m_stationCheckCtrl->reset();   // 切换工程时清空上次对点结果
    if (m_masterStationPointMatchController) m_masterStationPointMatchController->reset();
    if (m_backendCtrl) m_backendCtrl->reset();
    m_currentProjectDir = projectDir;
    if (m_logManager) m_logManager->setProjectDir(projectDir);

    // 从 project_info.ini 读取工程名称
    QSettings info(projectDir + "/project_info.ini", QSettings::IniFormat);
    QString projName = info.value("Info/name").toString();
    QString stationName = info.value("Info/stationName").toString();
    qCInfo(logProject, "打开工程：%s 名称=%s", qUtf8Printable(projectDir),
           qUtf8Printable(projName));

    // addRecentProject 是按路径 UPSERT：每次成功打开工程都刷新最近打开时间。
    // 延迟刷新菜单，避免从“最近工程”菜单触发时在 QAction 回调中删除当前菜单项。
    DBManager::instance().addRecentProject(projName, projectDir, stationName);
    QTimer::singleShot(0, this, &MainWindow::refreshRecentProjectsMenu);

    // 新工程在创建之初已经确定并持久化模式，打开时直接使用该工程属性。
    const QString mode = ProjectMode::normalize(info.value("Info/mode").toString());
    m_stationAdvancedDebug = false;
    m_masterStationAdvancedDebug = false;
    m_projectMode = mode;

    // 初始化 project ID
    m_currentProjectId = DBManager::instance().ensureProject(projName, stationName, mode);
    // 上次异常退出不会触发正常 stop；重新打开工程时将遗留运行收口为“异常中断”。
    DBManager::instance().recoverInterruptedSequenceForwardingRuns(m_currentProjectId);
    if (m_backendCtrl) m_backendCtrl->reloadPersisted();
    if (m_stationCheckCtrl) m_stationCheckCtrl->reloadPointTable();
    if (m_masterStationPointMatchController) m_masterStationPointMatchController->reloadMappings();
    if (m_sequenceForwardingController) m_sequenceForwardingController->reloadTaskTables();

    // 更新窗口标题（含对点模式徽标）
    QString title = "自动对点向导";
    if (!projName.isEmpty())
        title += " — " + projName;
    title += QString(" 【%1】").arg(ProjectMode::displayName(mode));
    this->setWindowTitle(title);

    // 按模式应用界面显隐
    applyProjectMode();
    if (mode == QLatin1String(ProjectMode::kStationRemoteCheck)) {
        const int idxStationCheck = ui->tab_point_check_workspace->indexOf(ui->tab_station_remote_check);
        if (idxStationCheck >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idxStationCheck);
    } else if (mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        const int idxMasterStationCheck = ui->tab_point_check_workspace->indexOf(ui->tab_master_station_point_match);
        if (idxMasterStationCheck >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idxMasterStationCheck);
    } else if (mode == QLatin1String(ProjectMode::kSequenceForwarding)) {
        const int idxSequenceForwarding = ui->tab_point_check_workspace->indexOf(ui->tab_sequence_forwarding);
        if (idxSequenceForwarding >= 0)
            ui->tab_point_check_workspace->setCurrentIndex(idxSequenceForwarding);
    }

    // 更新厂站名
    if (!stationName.isEmpty()) {
        auto *lblStation = this->findChild<QLabel*>("lbl_substation");
        if (lblStation) lblStation->setText(stationName);
    }

    // 从 project_file 表查询各类型文件的当前版本
    auto &db = DBManager::instance();
    QStringList missingFiles;  // 记录丢失的文件名
    // memberVar 按引用传参：重新打开工程时恢复 m_selected_* 文件路径，
    // 供校验总览/一致性校验/61850 状态等依赖 scdFile()/excelFile() 的界面使用
    auto loadFile = [&](int fileType, QString &memberVar) {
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

        // 直接用 ui 访问器定位状态标签（不依赖 findChild，避免查找失败导致标签不刷新）
        QLabel *lbl = (fileType == 1) ? ui->lbl_isimport_scd
                    : (fileType == 2) ? ui->lbl_isimport_rcd
                    : (fileType == 3) ? ui->lbl_isimport_cime
                                      : ui->lbl_isimport_excel;
        const bool exists = !filePath.isEmpty() && QFile::exists(filePath);
        qInfo() << "loadFile type=" << fileType << "files=" << files.size()
                << "exists=" << exists << "path=" << filePath;
        if (exists) {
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

    loadFile(1 /* SCD */,  m_selected_SCDFile);
    loadFile(2 /* RCD */,  m_selected_RCDFile);
    loadFile(3 /* CIME */, m_selected_CIMEFile);
    loadFile(4 /* 主站点表 */, m_selected_ExcelFile);

    if (m_projectMode == QLatin1String(ProjectMode::kMasterStationSimulation)) {
        // 主站模拟是独立 104 客户端工作流，不执行五步向导的映射重建、
        // 静态校验、61850 模型加载和报告页刷新。
        if (!missingFiles.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("文件丢失"),
                QStringLiteral("以下文件已被删除，已自动清除记录：\n  %1\n\n请在主站模拟窗口重新导入。")
                    .arg(missingFiles.join(QStringLiteral("\n  "))));
        }
        showMasterSimDialog();
        qDebug() << "Master simulation project loaded:" << projectDir;
        return;
    }

    // 映射已在导入时构建并落库：仅当工程尚无任何映射记录时才重建
    // （旧工程升级/映射缺失等场景），避免每次打开都全量重算名称匹配导致卡顿
    if (m_currentProjectId > 0) {
        if (!DBManager::instance().hasPointMappings(m_currentProjectId)) {
            auto scdPoints    = DBManager::instance().loadAllScdPoints();
            auto rcdPoints    = DBManager::instance().loadAllRcdPoints();
            auto masterPoints = DBManager::instance().loadAllMasterPoints();

            QVector<MasterPointRecord> projectMaster;
            for (const auto &mp : masterPoints)
                if (mp.projectId == m_currentProjectId)
                    projectMaster.append(mp);

            // 映射重建整体包进一个事务，避免逐条提交
            QSqlDatabase::database("project_conn").transaction();
            if (!m_selected_RCDFile.isEmpty())
                DBManager::instance().buildRcdToScdMapping(m_currentProjectId, scdPoints, rcdPoints);
            if (!m_selected_ExcelFile.isEmpty()) {
                DBManager::instance().buildMasterToRcdMapping(m_currentProjectId, projectMaster, rcdPoints);
            }
            QSqlDatabase::database("project_conn").commit();
        }

        // 预刷新一致性校验表格（数据源为 point_mapping 实际映射）
        if (m_validationCtrl)
            m_validationCtrl->refreshDataVerifyTable();
    }
    // 已有工程的校验明细由当前文件和映射静默重建；
    // 直接调用单项校验，不弹出一键校验汇总结果。
    if (m_validationCtrl)
        m_validationCtrl->restoreExistingProjectValidation();

    // 加载 A网模拟点表
    if (m_simu104Ctrl) m_simu104Ctrl->reloadFromDB();

    // 同步 SCD 文件路径到 61850 控制器
    if (m_simu61850Ctrl) m_simu61850Ctrl->setScdFile(m_selected_SCDFile);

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
    } else if (m_simu61850Ctrl) {
        m_simu61850Ctrl->reloadFromDB();
    }

    // 加载网络配置
    if (m_currentProjectId > 0) {
        m_channelCtrl->loadChannel104ConfigToUI(m_currentProjectId, m_currentChannelIndex);
        m_channelCtrl->loadProtocol61850ConfigToUI(m_currentProjectId);
        // 同步当前通道索引到 61850 模拟，保证调试页面使用一致的通道上下文。
        if (m_simu61850Ctrl) {
            m_simu61850Ctrl->setChannelIndex(m_current61850ChannelIndex);
            m_simu61850Ctrl->refreshIpLabels();
        }
        update61850ClientReceiverStatus();
    }

    // 刷新验收报告页（工程切换后统计随映射重建更新）
    if (m_reportCtrl) m_reportCtrl->refresh();

    qDebug() << "Project loaded:" << projectDir;
}
