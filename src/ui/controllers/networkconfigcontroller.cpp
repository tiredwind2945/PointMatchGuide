#include "networkconfigcontroller.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "logging/logcategories.h"
#include "include/networkhelper.h"
#include "ui/simuuihelper.h"
#include "dbmanager.h"
#include "app/privilegedsockettransfer.h"

#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QTimer>
#include <QTcpSocket>
#include <QNetworkProxy>
#include <QMessageBox>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QIntValidator>
#include <QMenu>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QStandardPaths>
#include <QRandomGenerator>
#include <QFile>
#include <QDir>
#include <QDebug>

#include <memory>

namespace {
struct ReservedListenSocket
{
    ~ReservedListenSocket()
    {
        if (receiver >= 0)
            PrivilegedSocketTransfer::closeReceiver(receiver, socketPath);
    }

    qintptr take(QString *errorMsg)
    {
        if (receiver < 0)
            return -1;
        const qintptr socket = PrivilegedSocketTransfer::receiveSocket(
            receiver, socketPath, errorMsg);
        receiver = -1;
        socketPath.clear();
        return socket;
    }

    qintptr receiver = -1;
    QString socketPath;
    int port = 102;
};
} // namespace

NetworkConfigController::NetworkConfigController(Ui::MainWindow *ui, MainWindow *window)
    : ui(ui)
    , m_window(window)
{
}
void NetworkConfigController::init()
{
    // 当前远动地址 TCP 测试通过后，才允许保存配置并启动真实 104 连接。
    ui->btn_netconfig_104->setEnabled(false);
    ui->btn_netconfig_61850->setEnabled(false);
    // 异步连接测试 socket（104）
    m_testSocket = new QTcpSocket(this);
    // IEC 104 目标通常位于隔离工业局域网，禁止继承系统 HTTP/SOCKS 代理；
    // 代理 socket 引擎也不支持绑定指定的本机 A 网地址。
    m_testSocket->setProxy(QNetworkProxy::NoProxy);
    m_testTimeoutTimer = new QTimer(this);
    m_testTimeoutTimer->setSingleShot(true);
    connect(m_testSocket, &QTcpSocket::connected, this, [this]() {
        onTestConnected(ui->btn_conntest_104, m_testSocket,
                        ui->le_104_remote_ip, ui->le_104_remote_port,
                        &m_104TestPassed, &m_104Connected,
                        ui->lbl_connstatus_104, m_testTimeoutTimer, "104");
    });
    connect(m_testSocket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError e) {
        Q_UNUSED(e);
        onTestError(m_testTimeoutTimer, ui->btn_conntest_104,
                    &m_104TestPassed, &m_104Connected,
                    ui->lbl_connstatus_104, m_testSocket, "104");
    });
    connect(m_testTimeoutTimer, &QTimer::timeout, this, [this]() {
        onTestTimeout(m_testSocket, ui->btn_conntest_104,
                      &m_104TestPassed, &m_104Connected,
                      ui->lbl_connstatus_104, "104");
    });
    connect(ui->btn_conntest_104, &QPushButton::clicked,
            this, &NetworkConfigController::test104Connection);
    ui->le_104_remote_ip->setPlaceholderText("请输入IP地址");
    ui->le_104_remote_port->setPlaceholderText("请输入端口号");
    ui->le_104_ip->setPlaceholderText("请输入IP地址");
    ui->le_104_mask->setPlaceholderText("请输入子网掩码");
    ui->le_104_gateway->setPlaceholderText("请输入网关");
    ui->le_104_asdu->setPlaceholderText("请输入ASDU地址");
    ui->le_104_timeout->setPlaceholderText("请输入超时时间(ms)");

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
    auto resetStyle = [this](QLineEdit* le) {
        QObject::connect(le, &QLineEdit::textChanged, this, [le]() {
            le->setStyleSheet("");
        });
    };
    QList<QLineEdit*> list_le = {
        ui->le_104_remote_ip, ui->le_104_remote_port, ui->le_104_ip, ui->le_104_mask, ui->le_104_gateway,
        ui->le_104_asdu, ui->le_104_timeout
    };
    for(auto le : list_le) resetStyle(le);
    for (auto *le : list_le) {
        connect(le, &QLineEdit::textChanged, this, [this]() {
            // 配置变化时取消旧测试，避免旧目标稍后 connected 后误判新配置已通过。
            if (m_testSocket && m_testSocket->state() != QAbstractSocket::UnconnectedState) {
                m_104TestPassed = true; // abort 期间抑制 errorOccurred 的失败弹窗
                m_testTimeoutTimer->stop();
                m_testSocket->abort();
                ui->btn_conntest_104->setEnabled(true);
            }
            m_104TestPassed = false;
            m_104Connected = false;
            updateConnStatus(ui->lbl_connstatus_104, "未测试");
            updateApplyButtonStates();
        });
    }

    ui->cmb_104_netcard->addItems(WISCOM::NETWORK::getPhysicalNetworkCardsWithIp());
    connect(ui->cmb_104_netcard, &QComboBox::currentTextChanged, this,
            [this](const QString &netcard) { on104NetcardChanged(netcard); });

    if (!ui->cmb_104_netcard->currentText().isEmpty())
        this->on104NetcardChanged(ui->cmb_104_netcard->currentText());

    // === 后台通道：placeholder / 校验 / resetStyle / 网卡联动 / 测试连接 ===
    ui->le_backend_ip->setPlaceholderText("请输入IP地址");
    ui->le_backend_mask->setPlaceholderText("请输入子网掩码");
    ui->le_backend_gateway->setPlaceholderText("请输入网关");
    ui->le_backend_remoteip->setPlaceholderText("请输入后台IP地址");
    ui->le_backend_remoteport->setPlaceholderText("端口");
    ui->le_backend_timeout->setPlaceholderText("超时(秒)");

    ui->le_backend_ip->setValidator(ipValidator);
    ui->le_backend_mask->setValidator(ipValidator);
    ui->le_backend_gateway->setValidator(ipValidator);
    ui->le_backend_remoteip->setValidator(ipValidator);

    ui->le_backend_remoteport->setValidator(portValidator);
    QIntValidator *timeoutValidatorBackend = new QIntValidator(1, 600, this);
    ui->le_backend_timeout->setValidator(timeoutValidatorBackend);

    for (auto le : {ui->le_backend_ip, ui->le_backend_mask, ui->le_backend_gateway,
                    ui->le_backend_remoteip, ui->le_backend_remoteport, ui->le_backend_timeout})
        resetStyle(le);

    // 后台网卡下拉 + 联动
    ui->cmb_backend_netcard->addItems(WISCOM::NETWORK::getPhysicalNetworkCardsWithIp());
    connect(ui->cmb_backend_netcard, &QComboBox::currentTextChanged, this,
            [this](const QString &netcard) { onBackendNetcardChanged(netcard); });

    if (!ui->cmb_backend_netcard->currentText().isEmpty())
        this->onBackendNetcardChanged(ui->cmb_backend_netcard->currentText());

    // 61850 绑定网卡下拉
    ui->cmb_61850_netcard->addItems(WISCOM::NETWORK::getPhysicalNetworkCardsWithIp());
    connect(ui->cmb_61850_netcard, &QComboBox::currentTextChanged, this,
            [this](const QString &netcard) { on61850NetcardChanged(netcard); });
    if (!ui->cmb_61850_netcard->currentText().isEmpty())
        this->on61850NetcardChanged(ui->cmb_61850_netcard->currentText());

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
    ui->le_61850_remote_port->setValidator(portValidator);
    { QIntValidator *v = new QIntValidator(100, 60000, this); ui->le_61850_timeout->setValidator(v); }
    for (auto le : {ui->le_61850_remote_ip, ui->le_61850_remote_port, ui->le_61850_timeout}) resetStyle(le);
    for (auto *le : {ui->le_61850_ip, ui->le_61850_mask, ui->le_61850_gateway,
                     ui->le_61850_remote_ip, ui->le_61850_remote_port, ui->le_61850_timeout}) {
        connect(le, &QLineEdit::textChanged, this, [this]() {
            cancel61850Ping();
            m_61850TestPassed = false;
            m_61850Connected = false;
            updateConnStatus(ui->lbl_connstatus_61850, "未测试");
            updateApplyButtonStates();
        });
    }
    // 61850 是本机服务端，测试按钮仅 Ping 远动客户端 IP，不主动连接其 102 端口。
    m_61850PingProcess = new QProcess(this);
    m_61850TestTimer  = new QTimer(this);
    m_61850TestTimer->setSingleShot(true);
    connect(m_61850PingProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        if (m_61850PingTimedOut)
            return;
        QString detail = QString::fromLocal8Bit(
            m_61850PingProcess->readAllStandardError()).trimmed();
        if (detail.isEmpty())
            detail = QString::fromLocal8Bit(
                m_61850PingProcess->readAllStandardOutput()).trimmed();
        finish61850Ping(status == QProcess::NormalExit && exitCode == 0, detail);
    });
    connect(m_61850PingProcess, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !m_61850PingTimedOut)
            finish61850Ping(false, "无法启动系统 ping 命令");
    });
    connect(m_61850TestTimer, &QTimer::timeout, this, [this]() {
        m_61850PingTimedOut = true;
        if (m_61850PingProcess->state() != QProcess::NotRunning)
            m_61850PingProcess->kill();
        finish61850Ping(false, "Ping 超时");
    });
    connect(ui->btn_conntest_61850, &QPushButton::clicked, this, &NetworkConfigController::test61850Connection);

    // 61850 A/B 网切换：交换网卡+本机IP配置并刷新 IED 表 IP 列
    connect(ui->rdo_netconfig_61850_A, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) switchNet61850Network(false);   // 切到 A 网
    });
    connect(ui->rdo_netconfig_61850_B, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked) return;
        // B 网依赖双网卡冗余，只有一个网卡时 B 网配置不可用，提示并退回 A 网
        if (WISCOM::NETWORK::getPhysicalNetworkCardsWithIp().size() < 2) {
            QMessageBox::warning(m_window, "B 网配置", "当前仅有一个网卡，B 网配置不可用。");
            QSignalBlocker blockerA(ui->rdo_netconfig_61850_A);
            ui->rdo_netconfig_61850_A->setChecked(true);
            return;
        }
        switchNet61850Network(true);    // 切到 B 网
    });
    // 只有一个网卡时直接置灰 B 网配置入口（网卡变化时由 updateBnetEnablement 刷新）
    updateBnetEnablement();
    // IED 表格右键菜单：IP互换 / 复制 / 全选 / 全不选
    ui->tableWidget_ied->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->tableWidget_ied, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu menu(m_window);
        QAction *actSwap = menu.addAction("IP互换");
        QAction *actCopy = menu.addAction("复制");
        menu.addSeparator();
        QAction *actAll  = menu.addAction("全选");
        QAction *actNone = menu.addAction("全不选");
        QAction *chosen = menu.exec(ui->tableWidget_ied->viewport()->mapToGlobal(pos));
        if (chosen == actSwap)
            swapIedAbIp();
        else if (chosen == actCopy)
            copyIedTable();
        else if (chosen == actAll)
            setAllIedChecked(true);
        else if (chosen == actNone)
            setAllIedChecked(false);
    });
    // 后台测试连接
    m_backendTestSocket = new QTcpSocket(this);
    m_backendTestTimer  = new QTimer(this);
    m_backendTestTimer->setSingleShot(true);
    connect(m_backendTestSocket, &QTcpSocket::connected, this, [this]() {
        onTestConnected(ui->btn_conntest_backend, m_backendTestSocket,
                        ui->le_backend_remoteip, ui->le_backend_remoteport,
                        &m_backendTestPassed, &m_backendConnected,
                        ui->lbl_connstatus_backend, m_backendTestTimer, "后台");
    });
    connect(m_backendTestSocket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::errorOccurred),
            this, [this](QAbstractSocket::SocketError e) {
        Q_UNUSED(e);
        onTestError(m_backendTestTimer, ui->btn_conntest_backend,
                    &m_backendTestPassed, &m_backendConnected,
                    ui->lbl_connstatus_backend, m_backendTestSocket, "后台");
    });
    connect(m_backendTestTimer, &QTimer::timeout, this, [this]() {
        onTestTimeout(m_backendTestSocket, ui->btn_conntest_backend,
                      &m_backendTestPassed, &m_backendConnected,
                      ui->lbl_connstatus_backend, "后台");
    });
    connect(ui->btn_conntest_backend, &QPushButton::clicked, this, &NetworkConfigController::testBackendConnection);

    // 连接断开时自动更新状态标签
    auto onDisconnected = [this](QTcpSocket *sock, bool *flag, QLabel *label) {
        connect(sock, &QTcpSocket::disconnected, this, [this, flag, label]() {
            // 测试成功后的主动断开保留"已连接"状态；异常断开/切换通道时由
            // 调用方先置 false，这里才降级为"未连接"
            if (flag && *flag) return;
            *flag = false;
            updateConnStatus(label, "未连接");
        });
    };
    onDisconnected(m_testSocket, &m_104Connected, ui->lbl_connstatus_104);
    onDisconnected(m_backendTestSocket, &m_backendConnected, ui->lbl_connstatus_backend);
    // 说明：通道配置页 的 socket 仅用于连通性探测，探测后即断开，不持有长连接，
    // 因此不需要连接监控定时器（原 connMonitor 会在测试成功后把“已连接”改回“未连接”）。
}

void NetworkConfigController::refreshNetworkStatusWidget(const QString &netcard, bool *connectedFlag, QLabel *statusLabel)
{
    QString trimmedNetcard = netcard.trimmed();
    if (trimmedNetcard.isEmpty()) {
        if (connectedFlag) *connectedFlag = false;
        updateConnStatus(statusLabel, "未连接");
        return;
    }

    bool isUp = WISCOM::NETWORK::isNetcardUp(trimmedNetcard);
    if (!isUp) {
        if (connectedFlag) *connectedFlag = false;
        updateConnStatus(statusLabel, "网卡未就绪");
    } else if (!connectedFlag || !*connectedFlag) {
        updateConnStatus(statusLabel, "网卡就绪");
    }
}

void NetworkConfigController::handleNetcardChanged(const QString &netcard,
                                      QLineEdit *ipLe, QLineEdit *maskLe, QLineEdit *gwLe,
                                      bool *connectedFlag, QLabel *statusLabel)
{
    // 更换网卡视为新的通信上下文：清除上一次测试的"已连接"状态
    if (connectedFlag) *connectedFlag = false;
    // 这里由用户的下拉选择信号触发，必须展示新网卡的实时配置。
    // 数据库是否保存过旧网卡配置不应阻止刷新。
    fillNetcardInfo(netcard, ipLe, maskLe, gwLe);
    refreshNetworkStatusWidget(netcard, connectedFlag, statusLabel);
}

QStringList NetworkConfigController::collectCheckedIedIPs()
{
    QStringList ips;
    for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
        // 跳过被 A/B 网过滤隐藏的 IED，只收集当前网络的 IP
        if (ui->tableWidget_ied->isRowHidden(r)) continue;
        auto *chkItem = ui->tableWidget_ied->item(r, 0);
        auto *ipItem  = ui->tableWidget_ied->item(r, 2);
        if (chkItem && chkItem->checkState() == Qt::Checked && ipItem) {
            QString ip = ipItem->text().trimmed();
            if (!ip.isEmpty())
                ips << ip;
        }
    }
    return ips;
}

void NetworkConfigController::fillNetcardInfo(const QString &netcard, QLineEdit *ipLe, QLineEdit *maskLe, QLineEdit *gwLe)
{
    WISCOM::NETWORK::NetcardInfo info = WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (info.valid) {
        ipLe->setText(info.ip);
        maskLe->setText(info.netmask);
        gwLe->setText(info.gateway);
    } else {
        ipLe->clear();
        maskLe->clear();
        gwLe->clear();
    }
}

void NetworkConfigController::selectNetcard(QComboBox *cmb, const QString &netcard)
{
    if (netcard.isEmpty())
        return;
    QSignalBlocker blocker(cmb);
    const int idx = cmb->findText(netcard);
    if (idx >= 0) {
        cmb->setCurrentIndex(idx);
    } else {
        // 网卡不存在时不弹窗打断启动/载入，仅记录日志并回退到当前项
        qCWarning(logComm, "保存的网卡 %s 在当前机器上不存在，已回退到 %s",
                  qUtf8Printable(netcard), qUtf8Printable(cmb->currentText()));
    }
}

bool NetworkConfigController::has104LocalNetData() const
{
    if (!DBManager::instance().isProjectOpen())
        return false;
    const int pid = DBManager::instance().currentProjectId();
    const Channel104Config cfg = DBManager::instance().loadChannel104Config(
        pid, m_window->current104ChannelIndex() + 1);
    return !cfg.netcard.isEmpty() || !cfg.ip.isEmpty()
        || !cfg.mask.isEmpty() || !cfg.gateway.isEmpty();
}

bool NetworkConfigController::hasBackendLocalNetData() const
{
    if (!DBManager::instance().isProjectOpen())
        return false;
    const int pid = DBManager::instance().currentProjectId();
    const ChannelBackendConfig cfg = DBManager::instance().loadChannelBackendConfig(
        pid, m_window->currentBackendChannelIndex() + 1);
    return !cfg.netcard.isEmpty() || !cfg.ip.isEmpty()
        || !cfg.mask.isEmpty() || !cfg.gateway.isEmpty();
}

bool NetworkConfigController::has61850LocalNetData() const
{
    if (!DBManager::instance().isProjectOpen())
        return false;
    const int pid = DBManager::instance().currentProjectId();
    const Protocol61850Config cfg = DBManager::instance().loadProtocol61850Config(pid);
    return !cfg.netcard.isEmpty() || !cfg.localIp.isEmpty()
        || !cfg.localMask.isEmpty() || !cfg.localGateway.isEmpty()
        || !cfg.netcardB.isEmpty() || !cfg.localIpB.isEmpty()
        || !cfg.localMaskB.isEmpty() || !cfg.localGatewayB.isEmpty();
}

void NetworkConfigController::on104NetcardChanged(const QString &netcard)
{
    m_104TestPassed = false;
    handleNetcardChanged(netcard,
                         ui->le_104_ip, ui->le_104_mask, ui->le_104_gateway,
                         &m_104Connected, ui->lbl_connstatus_104);
    updateApplyButtonStates();
}

bool NetworkConfigController::startConnectionTest(
    QLineEdit *ipLe, QLineEdit *portLe, int timeoutMs,
    QPushButton *btn, QTcpSocket *socket, QTimer *timer,
    bool *testPassedFlag, QLabel *statusLabel,
    const QString &title, bool *extraFlag)
{
    QString remoteIp = ipLe->text().trimmed();
    int remotePort = portLe->text().trimmed().toInt();
    if (remoteIp.isEmpty() || remotePort <= 0) {
        QMessageBox::warning(m_window, "测试连接", QString("请输入有效的%1IP地址和端口号！").arg(title));
        return false;
    }
    btn->setEnabled(false);
    *testPassedFlag = false;
    if (extraFlag) *extraFlag = false;
    if (socket->state() != QAbstractSocket::UnconnectedState)
        socket->abort();
    timer->stop();

    updateConnStatus(statusLabel, "测试中...");
    socket->connectToHost(remoteIp, remotePort);
    timer->start(timeoutMs);
    return true;
}

void NetworkConfigController::test104Connection()
{
    m_104Connected = false;
    updateApplyButtonStates();
    int timeoutMs = ui->le_104_timeout->text().trimmed().toInt();
    if (timeoutMs <= 0) timeoutMs = 3000;
    startConnectionTest(ui->le_104_remote_ip, ui->le_104_remote_port, timeoutMs,
        ui->btn_conntest_104, m_testSocket, m_testTimeoutTimer,
        &m_104TestPassed, ui->lbl_connstatus_104, "远动");
}

void NetworkConfigController::test61850Connection()
{
    cancel61850Ping();
    m_61850Connected = false;
    m_61850TestPassed = false;
    updateApplyButtonStates();
    const QString remoteIp = ui->le_61850_remote_ip->text().trimmed();
    if (remoteIp.isEmpty() || !ui->le_61850_remote_ip->hasAcceptableInput()) {
        updateConnStatus(ui->lbl_connstatus_61850, "未测试");
        QMessageBox::warning(m_window, "测试连接", "请输入合法的远动 IP 地址！");
        return;
    }
    int timeoutMs = ui->le_61850_timeout->text().trimmed().toInt();
    if (timeoutMs <= 0) timeoutMs = 3000;
    ui->btn_conntest_61850->setEnabled(false);
    updateConnStatus(ui->lbl_connstatus_61850, "Ping 测试中...");
    m_61850PingTimedOut = false;
#ifdef Q_OS_WIN
    m_61850PingProcess->start("ping", {"-n", "1", "-w", QString::number(timeoutMs), remoteIp});
#else
    const int timeoutSec = qMax(1, (timeoutMs + 999) / 1000);
    m_61850PingProcess->start("ping", {"-c", "1", "-W", QString::number(timeoutSec), remoteIp});
#endif
    m_61850TestTimer->start(timeoutMs + 500);
}

void NetworkConfigController::finish61850Ping(bool passed, const QString &detail)
{
    m_61850TestTimer->stop();
    m_61850TestPassed = passed;
    m_61850Connected = passed;
    ui->btn_conntest_61850->setEnabled(true);
    updateApplyButtonStates();
    updateConnStatus(ui->lbl_connstatus_61850, passed ? "测试通过" : "测试失败");
    if (passed) {
        QMessageBox::information(m_window, "测试连接",
            QString("远动 IP 可达，Ping 测试通过！\n目标地址: %1")
                .arg(ui->le_61850_remote_ip->text().trimmed()));
    } else {
        const QString suffix = detail.isEmpty() ? QString() : "\n原因: " + detail;
        QMessageBox::warning(m_window, "测试连接", "远动 IP Ping 不通。" + suffix);
    }
}

void NetworkConfigController::cancel61850Ping()
{
    if (m_61850TestTimer)
        m_61850TestTimer->stop();
    m_61850PingTimedOut = true;
    if (m_61850PingProcess && m_61850PingProcess->state() != QProcess::NotRunning) {
        m_61850PingProcess->kill();
        // 确保复用 QProcess 发起下一次测试时，旧进程已经完全退出。
        m_61850PingProcess->waitForFinished(1000);
    }
    if (ui->btn_conntest_61850)
        ui->btn_conntest_61850->setEnabled(true);
}

void NetworkConfigController::onTestConnected(QPushButton *btn, QTcpSocket *socket,
                                  QLineEdit *ipLe, QLineEdit *portLe,
                                  bool *testPassed, bool *connected,
                                  QLabel *statusLabel, QTimer *timer,
                                  const QString &name)
{
    timer->stop();
    *testPassed = true;
    *connected = true;   // 测试成功：保留"已连接"状态，直到通道/网卡切换
    updateApplyButtonStates();
    btn->setEnabled(true);
    QString remoteIp = ipLe->text().trimmed();
    int remotePort = portLe->text().trimmed().toInt();
    qCInfo(logComm, "连接测试成功 通道=%s 目标=%s:%d",
           qUtf8Printable(name), qUtf8Printable(remoteIp), remotePort);
    QMessageBox::information(m_window, "测试连接",
        QString("%1连接测试成功！\n目标地址: %2:%3").arg(name, remoteIp).arg(remotePort));
    // 通道配置页 的 socket 仅为连通性探测，探测后即断开，不持有长连接状态
    // TCP 探测通过不等于正式 IEC 104 已连接；正式状态由 STARTDT 确认后更新。
    updateConnStatus(statusLabel, name == QLatin1String("104") ? "测试通过" : "已连接");
    socket->disconnectFromHost();
}

void NetworkConfigController::onTestError(QTimer *timer, QPushButton *btn,
                              bool *testPassed, bool *connected,
                              QLabel *statusLabel, QTcpSocket *socket,
                              const QString &name)
{
    timer->stop();
    if (*testPassed) return;
    *connected = false;
    updateApplyButtonStates();
    updateConnStatus(statusLabel, "未连接");
    btn->setEnabled(true);
    qCCritical(logComm, "连接测试失败 通道=%s 原因=%s",
               qUtf8Printable(name), qUtf8Printable(socket->errorString()));
    QMessageBox::critical(m_window, "测试连接",
        QString("%1连接测试失败！\n原因: %2").arg(name).arg(socket->errorString()));
}

void NetworkConfigController::onTestTimeout(QTcpSocket *socket, QPushButton *btn,
                                bool *testPassed, bool *connected,
                                QLabel *statusLabel, const QString &name)
{
    // 先标记本次测试已结束：abort() 可能触发 errorOccurred，
    // 避免“测试失败”弹窗与“测试超时”弹窗重复弹出
    *testPassed = true;
    socket->abort();
    *connected = false;
    updateApplyButtonStates();
    updateConnStatus(statusLabel, "未连接");
    btn->setEnabled(true);
    qCWarning(logComm, "连接测试超时 通道=%s", qUtf8Printable(name));
    QMessageBox::critical(m_window, "测试连接", QString("%1连接测试超时！").arg(name));
}

void NetworkConfigController::onBackendNetcardChanged(const QString &netcard)
{
    handleNetcardChanged(netcard,
                         ui->le_backend_ip, ui->le_backend_mask, ui->le_backend_gateway,
                         &m_backendConnected, ui->lbl_connstatus_backend);
}

void NetworkConfigController::on61850NetcardChanged(const QString &netcard)
{
    m_61850TestPassed = false;
    handleNetcardChanged(netcard,
                         ui->le_61850_ip, ui->le_61850_mask, ui->le_61850_gateway,
                         &m_61850Connected, ui->lbl_connstatus_61850);
    // 网卡数量可能因热插拔变化，顺带刷新 B 网入口可用状态
    updateBnetEnablement();
    updateApplyButtonStates();
}

// 按当前网卡数量刷新 B 网入口可用状态（双网冗余需要至少两张网卡）
void NetworkConfigController::updateBnetEnablement()
{
    ui->rdo_netconfig_61850_B->setEnabled(
        WISCOM::NETWORK::getPhysicalNetworkCardsWithIp().size() >= 2);
}

void NetworkConfigController::testBackendConnection()
{
    int timeoutSec = ui->le_backend_timeout->text().trimmed().toInt();
    if (timeoutSec <= 0) timeoutSec = 10;
    startConnectionTest(ui->le_backend_remoteip, ui->le_backend_remoteport, timeoutSec * 1000,
        ui->btn_conntest_backend, m_backendTestSocket, m_backendTestTimer,
        &m_backendTestPassed, ui->lbl_connstatus_backend, "后台");
}

void NetworkConfigController::updateConnStatus(QLabel *label, const QString &status)
{
    if (!label) return;
    // 状态信号可能重复到达；相同文本和样式无需再次触发布局与重绘。
    const bool unchanged = label->text() == status;
    const QString style =
        (status == "已连接" || status == "已启动" || status == "测试通过"
         || status.startsWith("客户端已连接"))
            ? QStringLiteral("color: green; font-weight: bold;")
        : (status == "未连接" || status == "已停止" || status == "测试失败")
            ? QStringLiteral("color: red;")
            : QStringLiteral("color: orange;");
    if (unchanged && label->styleSheet() == style)
        return;

    label->setText(status);
    label->setStyleSheet(style);
}

void NetworkConfigController::updateApplyButtonStates()
{
    ui->btn_netconfig_104->setEnabled(is104TestPassed());
    ui->btn_netconfig_61850->setEnabled(is61850TestPassed());
}

void NetworkConfigController::applyNetConfig(const NetConfigArgs &args)
{
    QString netcard = args.netcardCmb->currentText();
    QString ip   = args.ipLe->text().trimmed();
    QString mask = args.maskLe->text().trimmed();
    QString gw   = args.gatewayLe->text().trimmed();

    if (netcard.isEmpty()) {
        QMessageBox::warning(m_window, args.tag, "请选择要设置的网卡！");
        return;
    }
    auto markRed = [](QLineEdit *le) { le->setStyleSheet("border: 1px solid red;"); };
    QString ipLabel = args.label.isEmpty() ? "IP地址" : args.label + "IP地址";

    if (ip.isEmpty() || !args.ipLe->hasAcceptableInput())   { markRed(args.ipLe);   QMessageBox::warning(m_window, args.tag, ipLabel + "不合法！"); return; }
    if (mask.isEmpty() || !args.maskLe->hasAcceptableInput()) { markRed(args.maskLe); QMessageBox::warning(m_window, args.tag, "子网掩码不合法！"); return; }
    if (!gw.isEmpty() && !args.gatewayLe->hasAcceptableInput()) { markRed(args.gatewayLe); QMessageBox::warning(m_window, args.tag, "网关地址不合法！"); return; }

    // 检测当前 IP 是否已匹配
    // 网关可空：为空时视为“不要求网关一致”，避免把已匹配误判为需要重设
    WISCOM::NETWORK::NetcardInfo curInfo = WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (curInfo.valid && curInfo.ip == ip && curInfo.netmask == mask
        && (gw.isEmpty() || curInfo.gateway == gw)) {
        if (args.connectedFlag) *args.connectedFlag = false;
        qCInfo(logComm, "网卡IP已匹配 网卡=%s IP=%s", qUtf8Printable(netcard),
               qUtf8Printable(ip));
        args.onStatusUpdate("网卡就绪");
        QMessageBox::information(m_window, args.tag, "网卡 IP 已匹配，无需重复设置。");
        if (args.onApplied) args.onApplied();
        return;
    }

    QString msg = QString("确定要设置网卡 %1 的网络信息吗？\n\nIP地址: %2\n子网掩码: %3").arg(netcard, ip, mask);
    if (!gw.isEmpty()) msg += "\n网关: " + gw;
    if (QMessageBox::question(m_window, args.tag, msg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

#ifdef Q_OS_WIN
    // ================= Windows：netsh 设置（需管理员权限）=================
    {
        QJsonObject obj;
        obj["netcard"] = netcard;
        obj["ip"]      = ip;
        obj["mask"]    = mask;
        obj["gateway"] = gw;
        obj["osId"]    = "windows";
        if (args.extraJson) args.extraJson(obj);

        // 已以管理员身份运行：直接执行 netsh
        if (WISCOM::NETWORK::isRoot()) {
            QString err;
            if (WISCOM::NETWORK::setNetConfig_Windows(netcard, ip, mask, gw, &err)) {
                qCInfo(logComm, "网络设置成功 网卡=%s IP=%s", qUtf8Printable(netcard),
                       qUtf8Printable(ip));
                QMessageBox::information(m_window, args.tag, "网络设置成功！");
                args.onSuccess(netcard);
                if (args.connectedFlag) *args.connectedFlag = false;
                args.onStatusUpdate("网卡就绪");
                if (args.onAfterSuccess) args.onAfterSuccess();
                if (args.onApplied) args.onApplied();
            } else {
                QMessageBox::critical(m_window, args.tag,
                                      QString("网络设置失败！\n%1").arg(err));
            }
            return;
        }

        // 非管理员：写临时 JSON，经 UAC 提权重启自身执行（与 Linux pkexec 模式对应）
        QString tmpFile = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                          + "/" + args.tmpFilePrefix + "_"
                          + QString::number(QRandomGenerator::global()->generate64(), 16)
                          + ".json";
        QFile f(tmpFile);
        if (!f.open(QIODevice::WriteOnly)) {
            QMessageBox::warning(m_window, args.tag, "无法写入临时配置文件！");
            return;
        }
        f.write(QJsonDocument(obj).toJson());
        f.close();

        const QString appPath = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        const QString cmdLine = QString("\"%1\" \"%2\"").arg(args.pkexecArg, tmpFile);
        const std::wstring appW = appPath.toStdWString();
        const std::wstring cmdW = cmdLine.toStdWString();
        HINSTANCE hr = ShellExecuteW(nullptr, L"runas", appW.c_str(), cmdW.c_str(),
                                     nullptr, SW_HIDE);
        if (reinterpret_cast<qintptr>(hr) <= 32) {
            QFile::remove(tmpFile);
            QMessageBox::warning(m_window, args.tag,
                "无法请求管理员权限（UAC）。\n请以管理员身份运行本程序，或手动配置网卡后重试。");
            return;
        }
        QMessageBox::information(m_window, args.tag,
            "已请求管理员权限，请在 UAC 弹窗中点击「是」。\n"
            "设置完成后可点击「测试连接」验证连通性。");

        // UAC 提权进程无退出码回传：短暂延迟后自动检测网卡 IP 是否已生效
        QTimer::singleShot(4000, this, [this, args, netcard, ip, mask]() {
            const auto cur = WISCOM::NETWORK::getNetcardInfoByName(netcard);
            if (cur.valid && cur.ip == ip && cur.netmask == mask) {
                QMessageBox::information(m_window, args.tag, "网卡 IP 已生效。");
                args.onStatusUpdate("网卡就绪");
                if (args.onApplied) args.onApplied();
            }
        });
        return;
    }
#else
    WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();

    if (!WISCOM::NETWORK::isRoot()) {
        if (os.id != "kylin" && os.id != "kylin-v10" && os.id != "ubuntu" && os.id != "linx") {
            QMessageBox::warning(m_window, args.tag,
                QString("当前操作系统 (%1) 不支持自动设置网络。\n请手动配置网卡后重试。").arg(os.name));
            return;
        }

        QJsonObject obj;
        obj["netcard"] = netcard;
        obj["ip"]      = ip;
        obj["mask"]    = mask;
        obj["gateway"] = gw;
        obj["osId"]    = os.id;
        if (args.extraJson) args.extraJson(obj);

        QString tmpFile = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                          + "/" + args.tmpFilePrefix + "_"
                          + QString::number(QRandomGenerator::global()->generate64(), 16)
                          + ".json";
        QFile f(tmpFile);
        if (!f.open(QIODevice::WriteOnly)) {
            QMessageBox::warning(m_window, args.tag, "无法写入临时配置文件！");
            return;
        }
        f.write(QJsonDocument(obj).toJson());
        // 临时文件仅属主可读写，避免网卡/IP 信息泄露
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        f.close();

        QString appPath = QCoreApplication::applicationFilePath();

        // 异步等待 pkexec 结束：通过退出码感知成功/失败，并在结束后清理临时文件
        auto *proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this, proc, tmpFile, netcard, ip, args](int exitCode, QProcess::ExitStatus status) {
            proc->deleteLater();
            QFile::remove(tmpFile);   // helper 读取后也会删除，这里兜底清理

            // 汇总提权链路的诊断输出（helper 的 qWarning 与 nmcli/netplan stderr）
            const QString detail = WISCOM::NETWORK::tailOfText(
                QString::fromUtf8(proc->readAllStandardError()), 800);

            // helper 仅在设置成功时返回 0，退出码即为权威结果
            const bool applied = (status == QProcess::NormalExit && exitCode == 0);
            if (applied) {
                qCInfo(logComm, "网络设置成功 网卡=%s IP=%s", qUtf8Printable(netcard),
                       qUtf8Printable(ip));
                QMessageBox::information(m_window, args.tag, "网络设置成功！");
                args.onSuccess(netcard);
                if (args.connectedFlag) *args.connectedFlag = false;
                args.onStatusUpdate("网卡就绪");
                // 说明：非 root 场景的附加操作（61850 绑 IED IP）已由 pkexec
                // 助手以 root 完成，这里不再调用 onAfterSuccess，避免重复绑定失败弹错
                if (args.onApplied) args.onApplied();
            } else {
                qCWarning(logComm, "网络设置失败 网卡=%s exit=%d detail=%s",
                          qUtf8Printable(netcard), exitCode, qUtf8Printable(detail));
                QString text;
                if (status != QProcess::NormalExit) {
                    text = QStringLiteral("网络设置未完成：提权进程异常退出。");
                } else if (exitCode == 126) {
                    // pkexec 约定：126 = 用户关闭了认证窗口
                    text = QStringLiteral("网络设置未完成：认证窗口被取消。"
                                          "请重新点击「设置网络」并完成密码认证。");
                } else if (!detail.isEmpty()) {
                    // 其余退出码（127=pkexec 拒绝/找不到程序，1=nmcli/netplan 失败等）
                    // 都把真实原因透出给用户，避免只能看到笼统的失败提示
                    text = QStringLiteral("网络设置未完成。\n详细原因：\n%1").arg(detail);
                } else {
                    text = QStringLiteral("网络设置未完成，请检查认证是否成功，或手动配置网卡后重试。");
                }
                QMessageBox::warning(m_window, args.tag, text);
            }
        });
        // pkexec 不存在/无法启动时的兜底：提示并清理临时文件
        connect(proc, &QProcess::errorOccurred, this,
                [this, proc, tmpFile, args](QProcess::ProcessError err) {
            if (err != QProcess::FailedToStart)
                return;
            proc->deleteLater();
            QFile::remove(tmpFile);
            QMessageBox::warning(m_window, args.tag,
                "无法通过 pkexec 提权，请使用 sudo 运行本程序后重试。");
        });
        // 经 /bin/sh 中转启动：绕过 pkexec 对非 root 属主程序的执行限制，
        // 并为随包 Qt 运行库补回被 pkexec 清掉的 LD_LIBRARY_PATH 等环境变量
        proc->start("pkexec", WISCOM::NETWORK::buildPkexecHelperArgs(
                                  appPath, args.pkexecArg, tmpFile));
        QMessageBox::information(m_window, args.tag,
            "正在请求管理员权限……\n请在弹出的认证窗口中输入密码完成网络设置。");
        return;
    }

    // root 直接执行
    auto doSet = [&](QString *errMsg) -> bool {
        if (os.id == "kylin" || os.id == "kylin-v10") {
            QString err;
            const bool ok = WISCOM::NETWORK::setNetConfig_Kylin(netcard, {ip}, mask, gw, &err);
            if (errMsg) *errMsg = err;
            return ok;
        }
        if (os.id == "ubuntu") return WISCOM::NETWORK::setNetConfig_Ubuntu(netcard, ip, mask, gw);
        if (os.id == "linx")   return WISCOM::NETWORK::setNetConfig_Linx(netcard, {ip}, mask, gw);
        if (errMsg) *errMsg = QStringLiteral("不支持的系统: %1").arg(os.id);
        return false;
    };

    QString setErr;
    if (doSet(&setErr)) {
        qCInfo(logComm, "网络设置成功 网卡=%s IP=%s", qUtf8Printable(netcard),
               qUtf8Printable(ip));
        QMessageBox::information(m_window, args.tag, "网络设置成功！");
        args.onSuccess(netcard);
        if (args.connectedFlag) *args.connectedFlag = false;
        args.onStatusUpdate("网卡就绪");
        if (args.onAfterSuccess) args.onAfterSuccess();
        if (args.onApplied) args.onApplied();
    } else {
        // root 直连场景也尽量回传具体原因，不再只弹笼统的“失败”
        QMessageBox::critical(m_window, args.tag,
                              setErr.isEmpty() ? QStringLiteral("网络设置失败！")
                                               : QStringLiteral("网络设置失败！\n%1").arg(setErr));
    }
#endif
}

void NetworkConfigController::applyNetConfig104(const std::function<void()> &onApplied)
{
    applyNetConfig({
        ui->cmb_104_netcard, ui->le_104_ip, ui->le_104_mask, ui->le_104_gateway,
        QString(), "pmg_net104", "--apply-net-104", "设置网络",
        [this](const QString &netcard) { on104NetcardChanged(netcard); },
        [this](const QString &s) { updateConnStatus(ui->lbl_connstatus_104, s); },
        &m_104Connected,
        {},
        {},
        onApplied
    });
}

void NetworkConfigController::applyNetConfigBackend()
{
    applyNetConfig({
        ui->cmb_backend_netcard, ui->le_backend_ip, ui->le_backend_mask, ui->le_backend_gateway,
        "后台本机", "pmg_netbackend", "--apply-net-backend", "设置网络",
        [this](const QString &netcard) { onBackendNetcardChanged(netcard); },
        [this](const QString &s) { updateConnStatus(ui->lbl_connstatus_backend, s); },
        &m_backendConnected
    });
}

void NetworkConfigController::applyNetConfig61850(const std::function<void(qintptr)> &onApplied)
{
    QString netcard = ui->cmb_61850_netcard->currentText();
    if (netcard.isEmpty()) {
        QMessageBox::information(m_window, "61850保存配置", "61850配置已保存。（未选择网卡，跳过网络设置）");
        return;
    }

    QString localIp   = ui->le_61850_ip->text().trimmed();
    QString localMask = ui->le_61850_mask->text().trimmed();
    QString localGw   = ui->le_61850_gateway->text().trimmed();
    QStringList iedIPs = collectCheckedIedIPs();

    auto reservation = std::make_shared<ReservedListenSocket>();
#ifndef Q_OS_WIN
    const Protocol61850Config protocol = DBManager::instance().loadProtocol61850Config(
        DBManager::instance().currentProjectId());
    reservation->port = protocol.mmsPort > 0 ? protocol.mmsPort : 102;
    if (!WISCOM::NETWORK::isRoot() && reservation->port < 1024) {
        reservation->socketPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
            + "/pmg_61850_listen_"
            + QString::number(QRandomGenerator::global()->generate64(), 16) + ".sock";
        QString error;
        reservation->receiver = PrivilegedSocketTransfer::createReceiver(
            reservation->socketPath, &error);
        if (reservation->receiver < 0) {
            QMessageBox::warning(m_window, "61850设置网络",
                                 "无法准备一次提权启动：\n" + error);
            return;
        }
    }
#endif
    const auto finishApplied = [this, reservation, onApplied]() {
        QString error;
        const qintptr listenSocket = reservation->take(&error);
        if (!error.isEmpty()) {
            QMessageBox::warning(m_window, "61850设置网络",
                                 "网络已设置，但102端口预绑定失败：\n" + error);
            return;
        }
        if (onApplied) onApplied(listenSocket);
    };

    // 检测当前网卡 IP 是否已匹配
    WISCOM::NETWORK::NetcardInfo curInfo = WISCOM::NETWORK::getNetcardInfoByName(netcard);
    if (curInfo.valid && curInfo.ip == localIp && curInfo.netmask == localMask
        && (localGw.isEmpty() || curInfo.gateway == localGw)) {
        if (WISCOM::NETWORK::isRoot()) {
            QString err;
#ifdef Q_OS_WIN
            // 即使当前地址来自 DHCP 且数值相同，也先明确设置界面 IP 为静态主 IP；
            // 随后添加的 IED 地址才不会被 Windows 提升为首选地址。
            const bool primaryReady = WISCOM::NETWORK::setNetConfig_Windows(
                netcard, localIp, localMask, localGw, &err);
#else
        // Linux 必须明确应用界面填写的主 IP，不能仅因当前地址相同就跳过。
        const WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();
        bool primaryReady = false;
        if (os.id == "kylin" || os.id == "kylin-v10") {
            primaryReady = WISCOM::NETWORK::setNetConfig_Kylin(
                netcard, {localIp}, localMask, localGw, &err);
        } else if (os.id == "ubuntu") {
            primaryReady = WISCOM::NETWORK::setNetConfig_Ubuntu(
                netcard, localIp, localMask, localGw);
        } else if (os.id == "linx") {
            primaryReady = WISCOM::NETWORK::setNetConfig_Linx(
                netcard, {localIp}, localMask, localGw);
        } else {
            err = tr("不支持的Linux发行版: %1").arg(os.id);
        }
#endif
        if (primaryReady && WISCOM::NETWORK::addIedIPs(
                                netcard, iedIPs, &err, localMask)) {
                QMessageBox::information(m_window, "61850设置网络",
                    QString("网卡 IP 已匹配，成功绑定 %1 个 IED IP。").arg(iedIPs.size()));
                finishApplied();
            } else
                QMessageBox::warning(m_window, "61850设置网络", "IED IP 绑定失败：\n" + err);
        } else {
            QJsonObject obj;
            obj["netcard"] = netcard;
            obj["osId"]    = WISCOM::NETWORK::getOSInfo().id;
            // 两个平台都把主 IP 与副 IP 交给同一个提权助手，确保只授权一次。
            obj["ip"]      = localIp;
            obj["mask"]    = localMask;
            obj["gateway"] = localGw;
            if (reservation->receiver >= 0) {
                obj["listenSocketPath"] = reservation->socketPath;
                obj["listenPort"] = reservation->port;
            }
            QJsonArray arr; for (const auto &ip : iedIPs) arr.append(ip);
            obj["iedIPs"] = arr;
            QString tmpFile = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                              + "/pmg_net61850_"
                              + QString::number(QRandomGenerator::global()->generate64(), 16)
                              + ".json";
            QFile f(tmpFile);
            if (!f.open(QIODevice::WriteOnly)) {
                QMessageBox::warning(m_window, "61850设置网络", "无法写入临时配置文件！");
                return;
            }
            f.write(QJsonDocument(obj).toJson());
            f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            f.close();
            QString appPath = QCoreApplication::applicationFilePath();

#ifdef Q_OS_WIN
            // Windows：UAC 提权执行 --apply-net-61850（同时设置 IP + 绑定 IED IP）
            const QString winPath = QDir::toNativeSeparators(appPath);
            const QString cmdLine = QString("\"--apply-net-61850\" \"%1\"").arg(tmpFile);
            const std::wstring appW = winPath.toStdWString();
            const std::wstring cmdW = cmdLine.toStdWString();
            HINSTANCE hr = ShellExecuteW(nullptr, L"runas", appW.c_str(), cmdW.c_str(),
                                         nullptr, SW_HIDE);
            if (reinterpret_cast<qintptr>(hr) <= 32) {
                QFile::remove(tmpFile);
                QMessageBox::warning(m_window, "61850设置网络",
                    "无法请求管理员权限（UAC）。\n请以管理员身份运行本程序后重试。");
            } else {
                QMessageBox::information(m_window, "61850设置网络",
                    QString("已请求管理员权限绑定 %1 个 IED IP，请在 UAC 弹窗中点击「是」。")
                        .arg(iedIPs.size()));
                QTimer::singleShot(4000, this, [this, netcard, localIp, localMask, finishApplied]() {
                    const auto current = WISCOM::NETWORK::getNetcardInfoByName(netcard);
                    if (!current.valid || current.ip != localIp || current.netmask != localMask) {
                        QMessageBox::warning(m_window, "61850设置网络",
                            "网卡配置未确认生效，已取消启动61850服务。");
                        updateConnStatus(ui->lbl_connstatus_61850, "网卡未就绪");
                        return;
                    }
                    finishApplied();
                });
            }
#else
            // 异步等待 pkexec 结束：通过退出码感知绑定成功/失败，并清理临时文件
            auto *proc = new QProcess(this);
            connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                    this, [this, proc, tmpFile, iedIPs, finishApplied](int exitCode, QProcess::ExitStatus status) {
                proc->deleteLater();
                QFile::remove(tmpFile);
                // 汇总提权链路的诊断输出（helper 的 qWarning 与 nmcli/ip stderr）
                const QString detail = WISCOM::NETWORK::tailOfText(
                    QString::fromUtf8(proc->readAllStandardError()), 800);
                if (status == QProcess::NormalExit && exitCode == 0) {
                    QMessageBox::information(m_window, "61850设置网络",
                        QString("成功绑定 %1 个 IED IP。").arg(iedIPs.size()));
                    finishApplied();
                } else if (status == QProcess::NormalExit && exitCode == 126) {
                    // pkexec 约定：126 = 用户关闭了认证窗口
                    QMessageBox::warning(m_window, "61850设置网络",
                        "IED IP 绑定未完成：认证窗口被取消，请重试并完成密码认证。");
                } else if (!detail.isEmpty()) {
                    qCWarning(logComm, "IED IP 绑定失败 exit=%d detail=%s",
                              exitCode, qUtf8Printable(detail));
                    QMessageBox::warning(m_window, "61850设置网络",
                        QStringLiteral("IED IP 绑定失败。\n详细原因：\n%1").arg(detail));
                } else {
                    QMessageBox::warning(m_window, "61850设置网络",
                        "IED IP 绑定失败，请检查认证是否成功。");
                }
            });
            connect(proc, &QProcess::errorOccurred, this,
                    [this, proc, tmpFile](QProcess::ProcessError err) {
                if (err != QProcess::FailedToStart)
                    return;
                proc->deleteLater();
                QFile::remove(tmpFile);
                QMessageBox::warning(m_window, "61850设置网络", "无法通过 pkexec 提权。");
            });
            // 经 /bin/sh 中转启动：绕过 pkexec 对非 root 属主程序的执行限制，
            // 并为随包 Qt 运行库补回被 pkexec 清掉的 LD_LIBRARY_PATH 等环境变量
            proc->start("pkexec", WISCOM::NETWORK::buildPkexecHelperArgs(
                                      appPath, "--apply-net-61850", tmpFile));
            QMessageBox::information(m_window, "61850设置网络",
                QString("网卡 IP 已匹配，即将绑定 %1 个 IED IP，请在认证窗口输入密码。").arg(iedIPs.size()));
#endif
        }
        return;
    }

    // IP 不匹配 → 复用 applyNetConfig 设置 IP，成功后绑定 IED
    applyNetConfig({
        ui->cmb_61850_netcard, ui->le_61850_ip, ui->le_61850_mask, ui->le_61850_gateway,
        "61850", "pmg_net61850", "--apply-net-61850", "61850设置网络",
        [this](const QString &netcard) { on61850NetcardChanged(netcard); },
        [this](const QString &s) { updateConnStatus(ui->lbl_connstatus_61850, s); },
        &m_61850Connected,
        [iedIPs, reservation](QJsonObject &obj) {   // extraJson
            if (!iedIPs.isEmpty()) {
                QJsonArray arr; for (const auto &ip : iedIPs) arr.append(ip);
                obj["iedIPs"] = arr;
            }
            if (reservation->receiver >= 0) {
                obj["listenSocketPath"] = reservation->socketPath;
                obj["listenPort"] = reservation->port;
            }
        },
        [netcard, iedIPs, localMask, this]() {     // onAfterSuccess
            if (!iedIPs.isEmpty()) {
                QString err;
                if (!WISCOM::NETWORK::addIedIPs(netcard, iedIPs, &err, localMask))
                    QMessageBox::warning(m_window, "61850设置网络", "IED IP 绑定失败：\n" + err);
            }
        },
        finishApplied
    });
}


void NetworkConfigController::switchChannel(int id, int *currentIndex, QTcpSocket *socket,
                                bool *connected, QLabel *statusLabel,
                                std::function<void(int,int)> saveFn,
                                std::function<void(int,int)> loadFn,
                                std::function<void()> clearFn,
                                QTimer *testTimer,
                                bool *testPassed,
                                QPushButton *testBtn)
{
    // 取消进行中的连接测试：中止 socket、停止测试定时器并标记本次测试已结束，
    // 避免 abort 触发的 errorOccurred/超时回调弹出误报的"测试失败/超时"弹窗。
    if (socket && socket->state() != QAbstractSocket::UnconnectedState) {
        socket->abort();
        *connected = false;
        updateConnStatus(statusLabel, "未连接");
        if (testTimer) testTimer->stop();
        if (testPassed) *testPassed = true;
        if (testBtn) testBtn->setEnabled(true);
    }

    if (!DBManager::instance().isProjectOpen()) {
        *currentIndex = id;
        // 无工程时没有通道配置可载入，清空通道字段，避免界面残留上一通道数据造成误解
        if (clearFn) clearFn();
        return;
    }

    int projectId = DBManager::instance().currentProjectId();
    saveFn(projectId, *currentIndex);
    *currentIndex = id;
    loadFn(projectId, id);
    // 测试结果只属于原通道，切换后必须重新验证。
    *connected = false;
    if (testPassed) *testPassed = false;
    updateApplyButtonStates();
}

void NetworkConfigController::captureNet61850Fields(NetConfigPair &slot)
{
    slot.netcard = ui->cmb_61850_netcard->currentText();
    slot.ip      = ui->le_61850_ip->text().trimmed();
    slot.mask    = ui->le_61850_mask->text().trimmed();
    slot.gateway = ui->le_61850_gateway->text().trimmed();
}

void NetworkConfigController::applyNet61850Fields(const NetConfigPair &slot)
{
    // 选择目标网络槽位的网卡；网卡为空或不存在时回退到第0项
    if (slot.netcard.isEmpty()) {
        if (ui->cmb_61850_netcard->count() > 0)
            ui->cmb_61850_netcard->setCurrentIndex(0);
    } else {
        selectNetcard(ui->cmb_61850_netcard, slot.netcard);
    }
    ui->le_61850_ip->setText(slot.ip);
    ui->le_61850_mask->setText(slot.mask);
    ui->le_61850_gateway->setText(slot.gateway);
}

void NetworkConfigController::switchNet61850Network(bool toB)
{
    m_61850TestPassed = false;
    m_61850Connected = false;
    updateApplyButtonStates();
    // 保存当前界面值到原网络槽位
    NetConfigPair &leave = toB ? m_61850NetA : m_61850NetB;
    captureNet61850Fields(leave);
    // 载入目标网络配置
    const NetConfigPair &target = toB ? m_61850NetB : m_61850NetA;
    applyNet61850Fields(target);
    // 目标槽位为空（该网从未配置）→ 自动回填所选网卡的真实参数
    // 不能用 has61850LocalNetData()：另一侧有配置时会导致本侧空字段不回填
    const bool targetEmpty = target.netcard.isEmpty() && target.ip.isEmpty()
        && target.mask.isEmpty() && target.gateway.isEmpty();
    if (targetEmpty)
        fillNetcardInfo(ui->cmb_61850_netcard->currentText(),
                        ui->le_61850_ip, ui->le_61850_mask, ui->le_61850_gateway);
    // 刷新 IED 表 IP 列与行过滤
    refreshIedIpColumn();
}

void NetworkConfigController::refreshIedIpColumn()
{
    if (!DBManager::instance().isProjectOpen())
        return;

    // 当前选中的网络
    const bool isB = ui->rdo_netconfig_61850_B->isChecked();
    const QString netName = isB ? "B网" : "A网";

    // 按 IED 名称建立“当前网络 IP”映射（无该网 IP 的 IED 隐藏）
    // 轻量读取 IED 名称与 IP，避免 loadIedList 全量加载点表
    QMap<QString, QString> ipMap;
    const QVector<QVariantMap> iedRows = DBManager::instance().loadIeds();
    for (const auto &row : iedRows) {
        const QString name = row["name"].toString();
        if (name.isEmpty())
            continue;
        const QString ip = isB ? row["ip_b"].toString() : row["ip"].toString();
        ipMap.insert(name, ip);
    }

    ui->tableWidget_ied->blockSignals(true);
    int visibleCount = 0;
    for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
        auto *nameItem = ui->tableWidget_ied->item(r, 1);
        if (!nameItem) continue;
        QString ip = ipMap.value(nameItem->text());
        ui->tableWidget_ied->setItem(r, 2, new QTableWidgetItem(ip));
        // 当前网络无 IP 的 IED 行隐藏，避免 A/B 网混显
        ui->tableWidget_ied->setRowHidden(r, ip.isEmpty());
        if (!ip.isEmpty()) visibleCount++;
    }
    ui->tableWidget_ied->blockSignals(false);
    resizeTableColumnsToContents(ui->tableWidget_ied);

    // 提示标签同步当前网络与可见 IED 数
    ui->lbl_iednum_hint->setText(QString("● %1共%2个IED设备").arg(netName).arg(visibleCount));
}

void NetworkConfigController::swapIedAbIp()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::warning(m_window, "IP互换", "请先打开工程！");
        return;
    }
    if (QMessageBox::question(m_window, "IP互换",
            "确定要互换全部 IED 的 A/B 网 IP 吗？\n互换后 A 网将显示原 B 网 IP，B 网将显示原 A 网 IP。",
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!DBManager::instance().swapIedAbIp()) {
        QMessageBox::warning(m_window, "IP互换", "IP 互换失败！");
        return;
    }
    refreshIedIpColumn();
}

void NetworkConfigController::copyIedTable()
{
    QStringList lines;
    for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
        if (ui->tableWidget_ied->isRowHidden(r))
            continue;
        auto *nameItem = ui->tableWidget_ied->item(r, 1);
        if (!nameItem)
            continue;
        auto *ipItem = ui->tableWidget_ied->item(r, 2);
        lines << QString("%1\t%2").arg(nameItem->text(), ipItem ? ipItem->text() : QString());
    }
    QApplication::clipboard()->setText(lines.join("\n"));
    QMessageBox::information(m_window, "复制",
        QString("已复制 %1 行 IED 名称与 IP 地址。").arg(lines.size()));
}

void NetworkConfigController::setAllIedChecked(bool checked)
{
    // 勾选是跨 A/B 网共享的 IED 属性：全选/全不选作用于全部行（含被 A/B 网过滤隐藏的行），
    // 与 saveSection61850 保存全部行勾选的语义保持一致
    for (int r = 0; r < ui->tableWidget_ied->rowCount(); ++r) {
        auto *chkItem = ui->tableWidget_ied->item(r, 0);
        if (chkItem)
            chkItem->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
}
// 指定通道（0=104 1=后台 2=61850）的连接状态标签刷新
void NetworkConfigController::refreshChannelStatus(int channel, const QString &netcard)
{
    bool *flag = nullptr;
    QLabel *lbl = nullptr;
    if (channel == 0)        { flag = &m_104Connected;     lbl = ui->lbl_connstatus_104; }
    else if (channel == 1)   { flag = &m_backendConnected; lbl = ui->lbl_connstatus_backend; }
    else                     { flag = &m_61850Connected;   lbl = ui->lbl_connstatus_61850; }
    refreshNetworkStatusWidget(netcard, flag, lbl);
}

void NetworkConfigController::updateChannelConnStatus(int channel, const QString &status)
{
    QLabel *lbl = nullptr;
    if (channel == 0)      lbl = ui->lbl_connstatus_104;
    else if (channel == 1) lbl = ui->lbl_connstatus_backend;
    else                   lbl = ui->lbl_connstatus_61850;
    updateConnStatus(lbl, status);
}

void NetworkConfigController::resetChannelStates()
{
    cancel61850Ping();
    m_104Connected = false;
    m_backendConnected = false;
    m_61850Connected = false;
    m_104TestPassed = false;
    m_backendTestPassed = false;
    m_61850TestPassed = false;
    updateApplyButtonStates();
    updateConnStatus(ui->lbl_connstatus_104, "未连接");
    updateConnStatus(ui->lbl_connstatus_backend, "未连接");
    updateConnStatus(ui->lbl_connstatus_61850, "未连接");
}

void NetworkConfigController::switchChannel104(
    int id, int *currentIndex,
    const std::function<void(int,int)> &saveFn,
    const std::function<void(int,int)> &loadFn,
    const std::function<void()> &clearFn)
{
    switchChannel(id, currentIndex, m_testSocket, &m_104Connected, ui->lbl_connstatus_104,
                  saveFn, loadFn, clearFn, m_testTimeoutTimer, &m_104TestPassed, ui->btn_conntest_104);
}

void NetworkConfigController::switchChannelBackend(
    int id, int *currentIndex,
    const std::function<void(int,int)> &saveFn,
    const std::function<void(int,int)> &loadFn,
    const std::function<void()> &clearFn)
{
    switchChannel(id, currentIndex, m_backendTestSocket, &m_backendConnected, ui->lbl_connstatus_backend,
                  saveFn, loadFn, clearFn, m_backendTestTimer, &m_backendTestPassed, ui->btn_conntest_backend);
}

void NetworkConfigController::switchChannel61850(
    int id, int *currentIndex,
    const std::function<void(int,int)> &saveFn,
    const std::function<void(int,int)> &loadFn,
    const std::function<void()> &clearFn)
{
    cancel61850Ping();
    switchChannel(id, currentIndex, nullptr, &m_61850Connected, ui->lbl_connstatus_61850,
                  saveFn, loadFn, clearFn, m_61850TestTimer, &m_61850TestPassed, ui->btn_conntest_61850);
}

void NetworkConfigController::setNetSlots(const NetConfigPair &a, const NetConfigPair &b)
{
    m_61850NetA = a;
    m_61850NetB = b;
}

// 读取界面上的网卡与本机字段到当前网络槽位（isB=true 存 B 网）
void NetworkConfigController::captureNetSlotFromUi(bool isB)
{
    captureNet61850Fields(isB ? m_61850NetB : m_61850NetA);
}

// 把当前网络槽位的配置应用到界面（useB=true 应用 B 网）
void NetworkConfigController::applyNetSlotToUi(bool useB)
{
    applyNet61850Fields(useB ? m_61850NetB : m_61850NetA);
}
