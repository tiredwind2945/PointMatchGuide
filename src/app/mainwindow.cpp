#include "mainwindow.h"
#include "ui/widgets/windowchrome.h"
#include "ui/dialogs/projectmanagerdialog.h"
#include <QScopeGuard>
#include "app/mainwindowcontrollerbindings.h"
#include "./ui_mainwindow.h"
#include "ui/pages/import/importscddialog.h"
#include "tools/launcher/applauncherdialog.h"
#include "pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.h"
#include "simulation/ui/simu104controller.h"
#include "simulation/ui/simu61850controller.h"
#include "importcontroller.h"
#include "validationcontroller.h"
#include "networkconfigcontroller.h"
#include "channelconfigcontroller.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include "pointmatch/common/ui/pointmatchtransportadapter.h"
#include "pointmatch/common/ui/pointmatchstatus.h"
#include "pointmatch/stationremotecheck/ui/stationremotecheckcontroller.h"
#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"
#include "pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.h"
#include "pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h"
#include "pointmatch/stationremotecheck/ui/backendverifycontroller.h"
#include "reportpagecontroller.h"
#include <powercomm/logging/LogManager.h>
#include "logging/performancemonitor.h"
#include "ui/dialogs/logwindow.h"
#include "ui/controllers/helpmenu.h"
#include "ui/theme/themedicon.h"
#include "ui/theme/thememanager.h"
#include "logging/logcategories.h"
#include "ui/helpers/simuuihelper.h"
#include "ui/helpers/operationauthorizationfilter.h"
#include "projectdata/matching/powerdictmanager.h"
#include "projectdata/matching/powerpointenginepro.h"
#include "projectdata/pointtypes.h"
#include "store/facade/dbmanager.h"
#include "store/metadata/passwordsecurity.h"
#include "usermanagerdialog.h"
#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");
#include "projectdata/import/scdworker.h"
#include "projecteditdialog.h"
#include "pointmatch/common/core/projectmode.h"
#include "platform/network/common/iec61850clientreadinesspolicy.h"
#include "simulation/ui/simu104senddialog.h"
#include "protocol61850dialog.h"
#include "simulation/models/simu104filterproxy.h"
#include "simulation/models/simu61850filterproxy.h"
#include "projectdata/validate/validatormanager.h"

#include <QTimer>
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
#include <QFile>
#include <QDir>
#include <QtGlobal>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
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
#include <QStringList>

namespace {

/// 主工作流步骤标题属于应用装配层，不作为跨层公共常量暴露。
const QStringList kWorkflowStepTitles = {
    QStringLiteral("数据导入"),
    QStringLiteral("静态校验"),
    QStringLiteral("通道建立"),
    QStringLiteral("数据模拟"),
    QStringLiteral("查看报告")
};

} // namespace

MainWindow::MainWindow(PowerComm::Logging::LogManager *logManager, QWidget *parent)
    : QWidget(parent)
    , ui(std::make_unique<Ui::MainWindow>())
    , m_logManager(logManager)
{
    ui->setupUi(this);
    m_masterStationSimulationController =
        std::make_unique<MasterStationSimulationController>(this);

    m_performanceMonitor = new PerformanceMonitor(this);
    m_performanceMonitor->start();

    // 对点工作页模拟控制器仅持有生成 UI 和 QWidget 父对象。
    m_simu104Ctrl = new Simu104Controller(
        MainWindowControllerBindings::simu104(*ui), this);
    m_simu61850Ctrl = std::make_unique<Simu61850Controller>(
        MainWindowControllerBindings::simu61850(*ui), this);

    // 页面 Controller 通过最小工程上下文读取会话状态，由 App 层负责组装。
    m_importCtrl = std::make_unique<ImportController>(
        MainWindowControllerBindings::importPage(*ui), this, this);
    m_validationCtrl = std::make_unique<ValidationController>(
        MainWindowControllerBindings::validation(*ui), this, this);
    m_netConfigCtrl = std::make_unique<NetworkConfigController>(
        MainWindowControllerBindings::networkConfig(*ui), this);
    m_channelCtrl = std::make_unique<ChannelConfigController>(
        MainWindowControllerBindings::channelConfig(*ui),
        this, this, m_netConfigCtrl.get());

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
        if (m_validationCtrl) {
            m_validationCtrl->resetValidationState();
            m_validationCtrl->refreshDataVerifyTable();
            m_validationCtrl->updateOverviewUI();
        }
        if (m_stationCheckCtrl)
            m_stationCheckCtrl->reloadPointTable();
        if (m_masterStationPointMatchController)
            m_masterStationPointMatchController->reloadMappings();
        if (m_sequenceForwardingController)
            m_sequenceForwardingController->reloadTaskTables();
    });

    this->initUI();
    initializeOperationAuthorization();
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
    if (m_performanceMonitor)
        m_performanceMonitor->stop();
}

void MainWindow::initUI()
{
    this->setWindowTitle("自动对点向导");
    this->setWindowIcon(QIcon(QPixmap(":/resources/appicon.svg")));
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint
                   | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint
                   | Qt::WindowCloseButtonHint);
    ui->lbl_titlebar_icon->setPixmap(windowIcon().pixmap(24, 24));
    m_windowChrome = std::make_unique<WindowChrome>(
        this, ui->frm_window_titlebar, ui->lbl_window_title,
        ui->btn_window_minimize, ui->btn_window_maximize, ui->btn_window_close);
#else
    // 当前只替换 Linux/X11 和 Windows 主窗口装饰，其他平台保留原生标题栏。
    ui->frm_window_titlebar->hide();
#endif
    ui->lbl_logo->setPixmap(QPixmap(":/resources/wiscomlogo.png").scaled(150, 50, Qt::KeepAspectRatio, Qt::SmoothTransformation));
#if POINTMATCH_ENABLE_TEST_SECURITY
    ui->btn_login->setText(DBManager::instance().currentUsername());
    ui->btn_login->setToolTip(
        QStringLiteral("当前用户：%1（%2）")
            .arg(DBManager::instance().currentUsername(),
                 DBManager::instance().currentUserRole()));
    auto *accountMenu = new QMenu(ui->btn_login);
    QAction *changePassword = accountMenu->addAction(QStringLiteral("修改密码"));
    QAction *manageUsers = accountMenu->addAction(QStringLiteral("用户管理"));
    manageUsers->setVisible(
        DBManager::instance().canCurrentUser(DBManager::UserPermission::ManageUsers));
    ui->btn_login->setMenu(accountMenu);
    ui->btn_login->setPopupMode(QToolButton::InstantPopup);
    connect(manageUsers, &QAction::triggered, this, &MainWindow::slot_openUserManager);
    connect(changePassword, &QAction::triggered, this, [this]() {
        bool ok = false;
        const QString currentPassword = QInputDialog::getText(
            this, QStringLiteral("修改密码"), QStringLiteral("请输入当前密码："),
            QLineEdit::Password, QString(), &ok);
        if (!ok)
            return;
        if (!DBManager::instance().reauthenticateCurrentUser(currentPassword)) {
            DBManager::instance().recordSecurityAudit(
                QStringLiteral("CHANGE_PASSWORD"), DBManager::instance().currentUsername(),
                QString(), QStringLiteral("DENIED_PASSWORD"));
            QMessageBox::warning(this, QStringLiteral("修改密码"),
                                 QStringLiteral("当前密码错误。"));
            return;
        }
        const QString newPassword = QInputDialog::getText(
            this, QStringLiteral("修改密码"),
            QStringLiteral("请输入新密码（至少10个字符，包含字母和数字）："),
            QLineEdit::Password, QString(), &ok);
        if (!ok)
            return;
        QString passwordError;
        if (!PasswordSecurity::validateNewPassword(newPassword, &passwordError)) {
            QMessageBox::warning(this, QStringLiteral("修改密码"), passwordError);
            return;
        }
        const QString repeated = QInputDialog::getText(
            this, QStringLiteral("修改密码"), QStringLiteral("请再次输入新密码："),
            QLineEdit::Password, QString(), &ok);
        if (!ok || repeated != newPassword) {
            if (ok)
                QMessageBox::warning(this, QStringLiteral("修改密码"),
                                     QStringLiteral("两次输入的新密码不一致。"));
            return;
        }
        if (DBManager::instance().changeCurrentPassword(newPassword))
            QMessageBox::information(this, QStringLiteral("修改密码"),
                                     QStringLiteral("密码修改成功。"));
        else
            QMessageBox::warning(this, QStringLiteral("修改密码"),
                                 QStringLiteral("密码保存失败。"));
    });
#else
    ui->btn_login->hide();
#endif
    if (auto *themes = ThemeManager::applicationInstance())
        themes->bind(ui->btn_theme);
    const auto refreshLogIcon = [button = ui->btn_log] {
        button->ensurePolished();
        auto colors = button->palette();
        colors.setColor(QPalette::Text, colors.color(QPalette::ButtonText));
        button->setIcon(createThemedIcon(QStringLiteral(":/theme/log.svg"), colors));
    };
    refreshLogIcon();
    ui->btn_help->setMenu(new HelpMenu([this] { return projectDir(); }, this));
    const auto refreshHelpIcon = [button = ui->btn_help] {
        button->ensurePolished();
        auto colors = button->palette();
        colors.setColor(QPalette::Text, colors.color(QPalette::ButtonText));
        button->setIcon(createThemedIcon(QStringLiteral(":/theme/help.svg"), colors));
    };
    refreshHelpIcon();
    if (auto *themes = ThemeManager::applicationInstance()) {
        connect(themes, &ThemeManager::themeChanged, ui->btn_log, refreshLogIcon);
        connect(themes, &ThemeManager::themeChanged, ui->btn_help, refreshHelpIcon);
    }

    m_recentMenu = nullptr;

    ui->stepBar->setStepCount(5);
    ui->stepBar->setStepTitles(kWorkflowStepTitles);

    this->initImportPage();
    this->initValidationPage();
    this->initChannelConfigPage();
    this->initPointCheckPage();
    this->initAcceptanceReportPage();

    // signal-slot
    // 日志窗口入口
    connect(ui->btn_log, &QToolButton::clicked, this, [this]() {
        if (!m_logWindow)
            m_logWindow = new LogWindow(m_logManager, this);
        m_logWindow->showMaximized();
        m_logWindow->raise();
        m_logWindow->activateWindow();
    });
    const std::function<void()> stopProtocolServices = [this]() {
        if (m_simu104Ctrl)
            m_simu104Ctrl->disconnectChannel();
        if (m_simu61850Ctrl)
            m_simu61850Ctrl->stopServer();
    };
    const auto stopCommunicationServices = [this, stopProtocolServices]() {
        // 先以明确原因停止所有业务任务；顺序转发的在途原子更新结算后，
        // 才能关闭底层通信，否则真实回执可能在 Server 关停期间丢失。
        if (m_stationCheckCtrl)
            m_stationCheckCtrl->handleAllChannelsDisconnected();
        if (m_masterStationPointMatchController)
            m_masterStationPointMatchController->handleAllChannelsDisconnected();
        if (m_sequenceForwardingController)
            m_sequenceForwardingController->interruptManualSession();
        if (deferUntilSequenceStopped(stopProtocolServices))
            return;
        stopProtocolServices();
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

#ifdef Q_OS_WIN
bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, long *result)
{
    if (m_windowChrome && m_windowChrome->nativeEvent(eventType, message, result))
        return true;
    return QWidget::nativeEvent(eventType, message, result);
}
#endif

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

    // ---- IEC 104 保存并连接 / IEC 61850 保存、应用网络并启动 ----
    connect(m_simu104Ctrl, &Simu104Controller::clientStateChanged,
            this, [this](Iec104Client::ConnState state) {
        m_netConfigCtrl->setChannelActive(0, m_simu104Ctrl->anyChannelActive());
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
    connect(m_simu104Ctrl, &Simu104Controller::channelStateChanged, this,
            [this](int channel, Iec104Client::ConnState state) {
        const std::array<QLabel *, 4> labels{ui->lbl_104_channel_1, ui->lbl_104_channel_2,
            ui->lbl_104_channel_3, ui->lbl_104_channel_4};
        labels.at(channel)->setText(state == Iec104Client::Connected ? QStringLiteral("已连接")
            : state == Iec104Client::Connecting ? QStringLiteral("连接中") : QStringLiteral("未连接"));
        const bool active = m_simu104Ctrl->anyChannelActive();
        m_netConfigCtrl->setChannelActive(0, active);
        ui->cmb_104_active_channel->setEnabled(!active);
        ui->cmb_104_active_channel->setToolTip(QStringLiteral("断开 104 连接后可切换当前通道，避免对点过程中混入其他通道数据。"));
        ui->w_104_protocol_parameters->setEnabled(!active);
        const std::array<QCheckBox *, 4> enabled{ui->chk_104_channel_1, ui->chk_104_channel_2,
            ui->chk_104_channel_3, ui->chk_104_channel_4};
        const std::array<QLineEdit *, 4> addresses{ui->le_104_remote_ip, ui->le_104_remote_ip_2,
            ui->le_104_remote_ip_3, ui->le_104_remote_ip_4};
        for (int i = 0; i < 4; ++i) {
            enabled[i]->setEnabled(!active);
            addresses[i]->setEnabled(!active && enabled[i]->isChecked());
        }
    });
    connect(ui->btn_netconfig_104, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::warning(this, "104应用配置", "请先打开工程！");
            return;
        }
        int projectId = DBManager::instance().currentProjectId();
        QString err = m_channelCtrl->saveSection104(projectId);
        if (!err.isEmpty()) {
            QMessageBox::warning(this, "104应用配置", "104配置保存失败:\n" + err);
            return;
        }
        if (m_simu104Ctrl)
            m_simu104Ctrl->connectChannel();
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
        saveAndStart61850();
    });
    m_simu61850Ctrl->setProjectStartHandler([this]() { saveAndStart61850(); });

    connect(m_simu61850Ctrl.get(), &Simu61850Controller::serverStateChanged,
            this, [this](Ported61850Server::ServerState state) {
        const QString networkFault = m_simu61850Ctrl->networkFaultStatus();
        m_netConfigCtrl->setChannelActive(2, state != Ported61850Server::Stopped);
        const QString sequenceStatus = state == Ported61850Server::Running
            ? (networkFault.isEmpty() ? QStringLiteral("61850：服务已启动")
                                      : QStringLiteral("61850：") + networkFault)
            : (state == Ported61850Server::Stopping
                   ? QStringLiteral("61850：服务停止中…")
                   : (state == Ported61850Server::Starting
                   ? QStringLiteral("61850：服务启动中")
                   : QStringLiteral("61850：服务已停止")));
        if (ui->lbl_sequence_forwarding_61850_status)
            ui->lbl_sequence_forwarding_61850_status->setText(sequenceStatus);
        switch (state) {
        case Ported61850Server::Running:
            m_netConfigCtrl->updateChannelConnStatus(
                2, networkFault.isEmpty() ? QStringLiteral("已启动") : networkFault);
            break;
        case Ported61850Server::Starting:
            m_netConfigCtrl->updateChannelConnStatus(2, "启动中...");
            break;
        case Ported61850Server::Stopping:
            m_netConfigCtrl->updateChannelConnStatus(2, "停止中...");
            break;
        case Ported61850Server::Stopped:
            m_netConfigCtrl->updateChannelConnStatus(2, "已停止");
            break;
        }
        // 停止是异步过程；实际退出前不允许重复停止或重新启动。
        const bool stopping = state == Ported61850Server::Stopping;
        for (auto *button : {ui->btn_disconnect_all, ui->btn_master_station_disconnect_all,
                             ui->btn_sequence_forwarding_disconnect_all}) {
            button->setEnabled(!stopping);
            button->setText(stopping ? QStringLiteral("正在停止通信…") : QStringLiteral("停止通信服务"));
        }
        ui->btn_netconfig_61850->setEnabled(state == Ported61850Server::Stopped);
        update61850ClientReceiverStatus();
    });
    connect(m_simu61850Ctrl.get(), &Simu61850Controller::clientCountChanged,
            this, [this](int count) {
        const QString networkFault = m_simu61850Ctrl->networkFaultStatus();
        if (ui->lbl_sequence_forwarding_61850_status) {
            if (m_simu61850Ctrl->isServerStopping()) {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：服务停止中…"));
            } else if (!m_simu61850Ctrl->isServerRunning()) {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：服务已停止"));
            } else if (!networkFault.isEmpty()) {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：") + networkFault);
            } else if (count > 0) {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：服务已启动，客户端 %1 个").arg(count));
            } else {
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：服务已启动，暂无客户端连接"));
            }
        }
        if (m_simu61850Ctrl->isServerStopping())
            m_netConfigCtrl->updateChannelConnStatus(2, "停止中...");
        else if (!networkFault.isEmpty())
            m_netConfigCtrl->updateChannelConnStatus(2, networkFault);
        else if (count > 0)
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
        const QString networkFault = m_simu61850Ctrl->networkFaultStatus();
        if (!networkFault.isEmpty()) {
            if (ui->lbl_sequence_forwarding_61850_status)
                ui->lbl_sequence_forwarding_61850_status->setText(
                    QStringLiteral("61850：") + networkFault);
            m_netConfigCtrl->updateChannelConnStatus(2, networkFault);
            update61850ClientReceiverStatus();
            return;
        }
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
    connect(m_simu61850Ctrl.get(), &Simu61850Controller::networkHealthChanged,
            this, [this](const QString &status, bool healthy) {
        if (!m_simu61850Ctrl->isServerRunning())
            return;
        const QString channelStatus = healthy
            ? (m_simu61850Ctrl->clientCount() > 0
                   ? QStringLiteral("客户端已连接（%1）")
                         .arg(m_simu61850Ctrl->clientCount())
                   : QStringLiteral("已启动"))
            : status;
        m_netConfigCtrl->updateChannelConnStatus(2, channelStatus);
        if (ui->lbl_sequence_forwarding_61850_status) {
            ui->lbl_sequence_forwarding_61850_status->setText(healthy
                ? (m_simu61850Ctrl->clientCount() > 0
                       ? QStringLiteral("61850：服务已启动，客户端 %1 个")
                             .arg(m_simu61850Ctrl->clientCount())
                       : QStringLiteral("61850：服务已启动，暂无客户端连接"))
                : QStringLiteral("61850：") + status);
        }
        update61850ClientReceiverStatus();
    });
    connect(ui->w_61850_receiver_config, &Iec61850ReceiverConfigWidget::configurationChanged,
            this, &MainWindow::update61850ClientReceiverStatus);

}

void MainWindow::update61850ClientReceiverStatus()
{
    if (!m_simu61850Ctrl)
        return;
    const auto config = ui->w_61850_receiver_config->configuration();
    for (int row = 0; row < config.receivers.size(); ++row) {
        const auto &receiver = config.receivers[row];
        QString status = QStringLiteral("未启用");
        if (receiver.enabled) {
            const QString statusA = m_simu61850Ctrl->clientReceiverStatusForIp(receiver.ip);
            if (ui->w_61850_receiver_config->dualNetworkEnabled()) {
                const QString statusB = m_simu61850Ctrl->clientReceiverStatusForIp(receiver.ipB);
                status = QStringLiteral("A: %1；B: %2").arg(statusA, statusB);
            } else {
                status = ui->w_61850_receiver_config->useBNetwork()
                    ? m_simu61850Ctrl->clientReceiverStatusForIp(receiver.ipB) : statusA;
            }
        }
        ui->w_61850_receiver_config->setReceiverStatus(row, status);
    }
}

void MainWindow::startScdImport(const QString &filePath)
{
    if (m_importCtrl) m_importCtrl->startScdImport(filePath);
}

void MainWindow::initPointCheckPage()
{
    PointMatchStatus::activate(
        MainWindowControllerBindings::pointMatchStatus(*ui),
        QLatin1String(ProjectMode::kStationRemoteCheck), QStringLiteral("站内远动校核"),
        QStringLiteral("等待打开工程"),
        QStringLiteral("打开工程后，底栏会集中显示操作结论、具体原因和处理建议。"));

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
    m_stationCheckCtrl = new StationRemoteCheckController(
        MainWindowControllerBindings::stationRemoteCheck(*ui),
        this, m_stationCheckEngine);
    connect(m_stationCheckCtrl,
            &StationRemoteCheckController::advancedDebugVisibilityRequested,
            this, &MainWindow::setStationAdvancedDebugVisible);
    m_stationCheckCtrl->init();

    // 主厂站自动对点使用相反的数据方向：104 接收后按三表映射更新 61850 模型。
    m_masterStationPointMatchEngine = new MasterStationPointMatchEngine(m_pointMatchTransport, this);
    m_masterStationPointMatchController = new MasterStationPointMatchController(
        MainWindowControllerBindings::masterStationPointMatch(*ui),
        this, m_masterStationPointMatchEngine,
        m_simu104Ctrl, m_simu61850Ctrl.get());
    m_masterStationPointMatchController->init();

    // 顺序转发按 RCD 类型内顺序创建不可变任务快照，由独立 Engine 调度。
    m_sequenceForwardingController = std::make_unique<SequenceForwardingController>(
        MainWindowControllerBindings::sequenceForwarding(*ui),
        m_sequenceForwardingEngine.get());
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
        MainWindowControllerBindings::backendVerify(*ui),
        this, m_stationCheckEngine);
    m_backendCtrl->init();
}

void MainWindow::initAcceptanceReportPage()
{
    // 验收报告控制器（验收报告页：统计展示 + Excel/PDF 导出）
    m_reportCtrl = new ReportPageController(
        MainWindowControllerBindings::reportPage(*ui),
        this, this, m_backendCtrl);
    m_reportCtrl->init();
    if (m_sequenceForwardingController) {
        connect(m_sequenceForwardingController.get(),
                &SequenceForwardingController::reportDataChanged,
                m_reportCtrl, &ReportPageController::refreshSequenceForwardingRun);
        connect(m_sequenceForwardingController.get(),
                &SequenceForwardingController::automaticRunCompleted,
                this, [this](int runId, int pointType, int total, int completed,
                             int succeeded, int failed) {
            QMessageBox box(this);
            box.setIcon(failed > 0 ? QMessageBox::Warning : QMessageBox::Information);
            box.setWindowTitle(QStringLiteral("自动转发完成"));
            box.setText(QStringLiteral("%1自动转发已完成，报告已生成")
                            .arg(pointTypeName(pointType)));
            box.setInformativeText(
                QStringLiteral("本轮任务：%1，已处理：%2，成功：%3，异常：%4。\n"
                               "报告编号：#%5。完成仅表示本地 IEC 61850 模型更新结果。")
                    .arg(total).arg(completed).arg(succeeded).arg(failed).arg(runId));
            QPushButton *viewReport = box.addButton(
                QStringLiteral("查看报告"), QMessageBox::AcceptRole);
            box.addButton(QStringLiteral("留在当前页"), QMessageBox::RejectRole);
            box.setDefaultButton(viewReport);
            box.exec();
            if (box.clickedButton() == viewReport) {
                ui->stepBar->setCurrentStep(5);
                ui->stk_main->setCurrentIndex(4);
            }
        });
    }
    m_reportCtrl->refresh();
}

void MainWindow::slot_openUserManager()
{
    if (!DBManager::instance().canCurrentUser(DBManager::UserPermission::ManageUsers)) {
        DBManager::instance().recordSecurityAudit(
            QStringLiteral("OPEN_USER_MANAGER"), QStringLiteral("user_manager"),
            QString(), QStringLiteral("DENIED_ROLE"));
        QMessageBox::warning(this, QStringLiteral("权限不足"),
                             QStringLiteral("只有管理员可以管理用户。"));
        return;
    }
    UserManagerDialog dlg(this);
    dlg.exec();
}

void MainWindow::initializeOperationAuthorization()
{
    m_operationAuthorization = std::make_unique<OperationAuthorizationFilter>(this);
    const auto protect = [this](QObject *target, const char *action, const char *description) {
        m_operationAuthorization->protect(
            target, QString::fromLatin1(action), QString::fromUtf8(description));
    };

    protect(ui->btn_netconfig_104, "APPLY_NETWORK_104", "保存104配置并连接远动机");
    protect(ui->btn_netconfig_61850, "START_61850_SERVICE", "保存配置并启动61850服务");
    protect(ui->btn_netconfig_advanced, "CHANGE_61850_PROTOCOL", "修改61850协议参数");
    protect(ui->btn_61850_start, "START_61850_SERVICE", "启动61850服务");
    protect(ui->btn_61850_send_all, "SEND_61850_VALUES", "批量发送61850点值");
    protect(ui->btn_61850_auto_start, "START_61850_AUTOMATION", "启动61850自动模拟");
    protect(ui->btn_61850_reset_yx, "RESET_61850_YX", "复归全部遥信");
    protect(ui->btn_61850_reset_all, "RESET_61850_ALL", "复归全部模拟值");
    protect(ui->tbv_61850->viewport(), "SEND_61850_POINT", "修改单个61850点值");

    protect(ui->btn_station_check_start, "START_STATION_ACCEPTANCE", "启动站内远动校核");
    protect(ui->btn_master_station_start, "START_MASTER_ACCEPTANCE", "启动主厂站自动对点");
    protect(ui->btn_sequence_forwarding_yx_start, "START_SEQUENCE_YX", "启动遥信顺序转发");
    protect(ui->btn_sequence_forwarding_yc_start, "START_SEQUENCE_YC", "启动遥测顺序转发");
    protect(ui->btn_sequence_forwarding_manual_session, "START_SEQUENCE_MANUAL",
            "开始顺序转发人工验收批次");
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
    const PointMatchStatusView statusView = MainWindowControllerBindings::pointMatchStatus(*ui);
    if (station) {
        PointMatchStatus::activate(
            statusView, QLatin1String(ProjectMode::kStationRemoteCheck),
            QStringLiteral("站内远动校核"), QStringLiteral("等待开始自动对点"),
            QStringLiteral("请确认 104 已连接、61850 服务已运行，并且远动装置已接入。"));
    } else if (masterStation) {
        PointMatchStatus::activate(
            statusView, QLatin1String(ProjectMode::kMasterStationPointMatch),
            QStringLiteral("主厂站自动对点"), QStringLiteral("等待开始点位转发"),
            QStringLiteral("请确认三表映射有效、104 接收通道和 61850 服务均已就绪。"));
    } else if (sequenceForwarding) {
        PointMatchStatus::activate(
            statusView, QLatin1String(ProjectMode::kSequenceForwarding),
            QStringLiteral("顺序转发"), QStringLiteral("等待开始顺序转发"),
            QStringLiteral("手动模式先开始批次再双击点位；自动模式只执行当前遥信或遥测 Tab。"));
    } else if (statusView.container) {
        // 主站模拟预验收使用独立工作台，本次不接入主界面共享底栏。
        statusView.container->hide();
    }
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

bool MainWindow::isMasterSimWorkspaceActive() const
{
    return m_projectMode == QLatin1String(ProjectMode::kMasterStationSimulation)
        && m_masterStationSimulationController
        && m_masterStationSimulationController->isWorkspaceActive();
}

bool MainWindow::selectProject()
{
    // 两个顶层窗口交接期间不能因最后一个窗口关闭而退出事件循环。
    const bool quitOnClose = QApplication::quitOnLastWindowClosed();
    QApplication::setQuitOnLastWindowClosed(false);
    const auto restoreQuitPolicy = qScopeGuard([quitOnClose]() {
        QApplication::setQuitOnLastWindowClosed(quitOnClose);
    });
    ProjectManagerDialog dialog;
    connect(&dialog, &ProjectManagerDialog::allAppsRequested, &dialog, [&dialog]() {
        AppLauncherDialog launcher(&dialog);
        launcher.exec();
    });
    hide();
    if (dialog.exec() != QDialog::Accepted)
        return false;
    loadProjectContext(dialog.selectedProjectPath());
    if (!isMasterSimWorkspaceActive())
        show();
    return true;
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
            if (m_netConfigCtrl->isReceiverNetworkBusy())
                return;
            if (QFile::exists(path + "/project.db")) {
                const auto open = [this, path]() {
                    if (DBManager::instance().openProject(path))
                        loadProjectContext(path);
                };
                if (!deferUntilSequenceStopped(open))
                    open();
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
    if (m_netConfigCtrl->isReceiverNetworkBusy()) {
        QMessageBox::warning(this, "切换工程", "网络操作正在进行，请完成后再切换工程。");
        return;
    }
    if (m_validationCtrl) m_validationCtrl->resetValidationState();
    if (m_stationCheckCtrl) m_stationCheckCtrl->reset();   // 切换工程时清空上次对点结果
    if (m_masterStationPointMatchController) m_masterStationPointMatchController->reset();
    if (m_backendCtrl) m_backendCtrl->reset();
    m_currentProjectDir = projectDir;
    if (m_logManager) m_logManager->setContextDirectory(projectDir);

    // 从 project_info.ini 读取工程名称
    QSettings info(projectDir + "/project_info.ini", QSettings::IniFormat);
    QString projName = info.value("Info/name").toString();
    QString stationName = info.value("Info/stationName").toString();
    qCInfo(PointMatchGuide::Logging::projectCategory,
           "打开工程：%s 名称=%s", qUtf8Printable(projectDir),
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

        const bool exists = !filePath.isEmpty() && QFile::exists(filePath);
        qInfo() << "loadFile type=" << fileType << "files=" << files.size()
                << "exists=" << exists << "path=" << filePath;
        if (exists) {
            memberVar = filePath;
        }
    };

    loadFile(1 /* SCD */,  m_selected_SCDFile);
    loadFile(2 /* RCD */,  m_selected_RCDFile);
    loadFile(3 /* CIME */, m_selected_CIMEFile);
    loadFile(4 /* 主站点表 */, m_selected_ExcelFile);
    if (m_importCtrl) m_importCtrl->refreshFileCards(true);

    if (m_projectMode == QLatin1String(ProjectMode::kMasterStationSimulation)) {
        // 主站模拟是独立 104 客户端工作流，不执行五步向导的映射重建、
        // 静态校验、61850 模型加载和报告页刷新。
        if (!missingFiles.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("文件丢失"),
                QStringLiteral("以下文件已被删除，已自动清除记录：\n  %1\n\n请在主站模拟窗口重新导入。")
                    .arg(missingFiles.join(QStringLiteral("\n  "))));
        }
        m_masterStationSimulationController->showWorkspace();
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
        m_channelCtrl->loadIec104ConfigToUi(m_currentProjectId);
        m_channelCtrl->loadProtocol61850ConfigToUI(m_currentProjectId);
        if (m_simu61850Ctrl)
            m_simu61850Ctrl->refreshIpLabels();
        update61850ClientReceiverStatus();
    }

    // 刷新验收报告页（工程切换后统计随映射重建更新）
    if (m_reportCtrl) m_reportCtrl->refresh();

    // 每次打开五步向导工程时最大化；首次显示仍由启动流程控制。
    setWindowState(Qt::WindowMaximized);

    qDebug() << "Project loaded:" << projectDir;
}
