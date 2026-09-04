#include "networktooldialog.h"
#include "ui_networktooldialog.h"
#include "tools/networktool/ui/networktoolcontroller.h"
#include "networktoolsettingsdialog.h"
#include "tools/networktool/core/networktoolvalidation.h"

#include <QClipboard>
#include <QFileDialog>
#include <QHeaderView>
#include <QMessageBox>
#include <QScrollBar>
#include <QTableWidgetItem>
#include <QTextDocument>
#include <QTimer>

using namespace NetworkTool;

NetworkToolDialog::NetworkToolDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::NetworkToolDialog>())
    , m_controller(std::make_unique<NetworkToolController>())
{
    ui->setupUi(this);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);

    // 表格初始化
    ui->txb_results->document()->setMaximumBlockCount(m_controller->settings().logMaxEntries);
    ui->tbw_interfaces->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->tbw_arp->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);

    setupConnections();
    applySettings(m_controller->settings());
    applyCommonTarget();
    applyScenarioDefaults(ui->cmb_scenario->currentIndex());
    updateInterfaceProbeControls(ui->cmb_interface_probe_type->currentIndex());
    m_controller->refreshNetworkInformation();

    // 状态栏定时更新
    updateStatusBar();
    m_statusTimer = std::make_unique<QTimer>();
    connect(m_statusTimer.get(), &QTimer::timeout, this, &NetworkToolDialog::updateStatusBar);
    m_statusTimer->start(1000);
}

NetworkToolDialog::~NetworkToolDialog()
{
    auto settings = m_controller->settings();
    settings.lastTarget = ui->le_target->text().trimmed();
    m_controller->setSettings(settings);
    m_controller->shutdown();
}

void NetworkToolDialog::setupConnections()
{
    // ── 公共目标联动 ──
    connect(ui->le_target, &QLineEdit::textChanged, this, [this]() { applyCommonTarget(); });
    connect(ui->cmb_scenario, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) { applyScenarioDefaults(index); });
    connect(ui->cmb_interface_probe_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) { updateInterfaceProbeControls(index); });

    // ── 顶部工具栏 ──
    connect(ui->btn_refresh, &QPushButton::clicked, m_controller.get(),
            &NetworkToolController::refreshNetworkInformation);
    connect(ui->btn_settings, &QPushButton::clicked, this, [this]() {
        NetworkToolSettingsDialog dialog(this);
        dialog.setSettings(m_controller->settings());
        if (dialog.exec() == QDialog::Accepted) {
            auto settings = dialog.settings();
            settings.lastTarget = ui->le_target->text().trimmed();
            applySettings(settings);
        }
    });

    // ── 顶部快捷检测按钮 ──
    connect(ui->btn_quick_ping, &QPushButton::clicked, this,
            [this]() { m_controller->startPing(pingRequest()); });
    connect(ui->btn_quick_tcp, &QPushButton::clicked, this,
            [this]() { m_controller->startTcpProbe(tcpProbeRequest()); });
    connect(ui->btn_quick_104, &QPushButton::clicked, this,
            [this]() { m_controller->startQuickIec104Probe(ui->le_target->text().trimmed()); });
    connect(ui->btn_quick_61850, &QPushButton::clicked, this,
            [this]() { m_controller->startQuickIec61850Probe(ui->le_target->text().trimmed()); });
    connect(ui->btn_diagnose, &QPushButton::clicked, this, [this]() {
        DiagnosisRequest request;
        request.target = ui->le_target->text().trimmed();
        request.scenario = ui->cmb_scenario->currentIndex() == 1
            ? Scenario::Iec61850 : Scenario::Iec104;
        request.pingCount = ui->spb_ping_count->value();
        request.pingTimeoutMs = ui->spb_ping_timeout->value();
        m_controller->startDiagnosis(request);
    });

    // ── Ping 卡片 ──
    connect(ui->btn_ping_start, &QPushButton::clicked, this,
            [this]() { m_controller->startPing(pingRequest()); });

    // ── TCP 端口检测卡片 ──
    connect(ui->btn_tcp_probe_start, &QPushButton::clicked, this,
            [this]() { m_controller->startTcpProbe(tcpProbeRequest()); });
    connect(ui->btn_tcp_102, &QPushButton::clicked, this, [this]() {
        ui->spb_tcp_port->setValue(102);
    });
    connect(ui->btn_tcp_2404, &QPushButton::clicked, this, [this]() {
        ui->spb_tcp_port->setValue(2404);
    });

    // ── 本机端口占用卡片 ──
    connect(ui->btn_local_port, &QPushButton::clicked, this, [this]() {
        m_controller->queryLocalPort({static_cast<quint16>(ui->spb_local_port->value())});
    });

    // ── 网卡详情与路由 ──
    connect(ui->btn_interface_details, &QPushButton::clicked, this, [this]() {
        showInterfaceDetails();
        showRouteAnalysis();
    });

    // ── 指定网卡连接测试 ──
    connect(ui->btn_interface_probe, &QPushButton::clicked, this, [this]() {
        InterfaceProbeRequest request;
        request.interfaceId = ui->cmb_interface_probe->currentData().toString();
        request.localAddress = ui->cmb_interface_probe->currentData(Qt::UserRole + 1).toString();
        request.target = ui->le_interface_target->text().trimmed();
        request.type = ui->cmb_interface_probe_type->currentIndex() == 0
            ? InterfaceProbeType::Ping : InterfaceProbeType::Tcp;
        request.port = static_cast<quint16>(ui->spb_interface_port->value());
        m_controller->startInterfaceProbe(request);
    });

    // ── ARP ──
    connect(ui->btn_arp_refresh, &QPushButton::clicked, m_controller.get(),
            &NetworkToolController::refreshArpTable);

    // ── 抓包 ──
    connect(ui->btn_capture_start, &QPushButton::clicked, this, [this]() {
        PacketCaptureRequest request;
        request.interfaceId = ui->cmb_capture_interface->currentData().toString();
        request.filter = ui->le_capture_filter->text().trimmed();
        m_controller->startPacketCapture(request);
    });
    connect(ui->btn_capture_stop, &QPushButton::clicked, m_controller.get(),
            &NetworkToolController::stopPacketCapture);
    connect(ui->btn_capture_save, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("保存抓包文件"), QString(), QStringLiteral("PCAP (*.pcap)"));
        if (!path.isEmpty())
            m_controller->savePacketCapture(path);
    });

    // ── 运行结果按钮 ──
    connect(ui->btn_copy_all, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(ui->txb_results->toPlainText());
    });
    connect(ui->btn_clear, &QPushButton::clicked, ui->txb_results, &QTextBrowser::clear);
    connect(ui->btn_export, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出排障报告"), QString(),
            QStringLiteral("Markdown (*.md);;文本文件 (*.txt)"));
        if (!path.isEmpty()) {
            auto settings = m_controller->settings();
            settings.lastTarget = ui->le_target->text().trimmed();
            m_controller->setSettings(settings);
            m_controller->exportReport(path);
        }
    });

    // ── Controller 信号 ──
    connect(m_controller.get(), &NetworkToolController::logAdded,
            this, &NetworkToolDialog::appendLog);

    connect(m_controller.get(), &NetworkToolController::interfacesChanged,
            this, [this](const QList<NetworkInterfaceInfo> &interfaces) {
        ui->tbw_interfaces->setRowCount(interfaces.size());
        ui->cmb_interface_probe->clear();
        ui->cmb_capture_interface->clear();
        for (int row = 0; row < interfaces.size(); ++row) {
            const auto &info = interfaces.at(row);
            auto nameItem = std::make_unique<QTableWidgetItem>(info.name);
            auto addressItem = std::make_unique<QTableWidgetItem>(info.ipv4Address);
            auto gatewayItem = std::make_unique<QTableWidgetItem>(info.gateway);
            auto stateItem = std::make_unique<QTableWidgetItem>(info.state);
            ui->tbw_interfaces->setItem(row, 0, nameItem.release());
            ui->tbw_interfaces->setItem(row, 1, addressItem.release());
            ui->tbw_interfaces->setItem(row, 2, gatewayItem.release());
            ui->tbw_interfaces->setItem(row, 3, stateItem.release());
            const QString display = QStringLiteral("%1 - %2").arg(info.name, info.ipv4Address);
            ui->cmb_interface_probe->addItem(display, info.id);
            ui->cmb_interface_probe->setItemData(row, info.ipv4Address, Qt::UserRole + 1);
            ui->cmb_capture_interface->addItem(display, info.id);
        }
        updateStatusBar();
    });

    connect(m_controller.get(), &NetworkToolController::arpTableChanged,
            this, [this](const QList<ArpEntry> &entries) {
        ui->tbw_arp->setRowCount(entries.size());
        for (int row = 0; row < entries.size(); ++row) {
            auto ipItem = std::make_unique<QTableWidgetItem>(entries.at(row).ipAddress);
            auto macItem = std::make_unique<QTableWidgetItem>(entries.at(row).macAddress);
            auto typeItem = std::make_unique<QTableWidgetItem>(entries.at(row).type);
            ui->tbw_arp->setItem(row, 0, ipItem.release());
            ui->tbw_arp->setItem(row, 1, macItem.release());
            ui->tbw_arp->setItem(row, 2, typeItem.release());
        }
    });

    connect(m_controller.get(), &NetworkToolController::stateChanged,
            this, [this](ToolState state) {
        static const char *states[] = {"就绪", "检测中", "抓包中", "异常"};
        const int idx = static_cast<int>(state);
        m_toolState = state;
        ui->lbl_tool_status->setText(QStringLiteral("状态：%1")
            .arg(QString::fromUtf8(states[idx])));
        ui->btn_capture_start->setEnabled(state != ToolState::Capturing);
        ui->btn_capture_stop->setEnabled(state == ToolState::Capturing);
        if (state == ToolState::Capturing) {
            m_captureRunning = true;
            ui->lbl_capture_status->setText(m_capturePacketCount == 0
                ? QStringLiteral("正在抓包…")
                : QStringLiteral("已捕获 %1 个数据包").arg(m_capturePacketCount));
        } else if (m_captureRunning) {
            m_captureRunning = false;
        }
    });
    connect(m_controller.get(), &NetworkToolController::taskRunningChanged,
            this, [this](TaskType task, bool running) {
        if (task == TaskType::Ping) {
            ui->btn_quick_ping->setEnabled(!running);
            ui->btn_ping_start->setEnabled(!running);
        } else if (task == TaskType::TcpProbe || task == TaskType::InterfaceProbe) {
            ui->btn_quick_tcp->setEnabled(!running);
            ui->btn_quick_104->setEnabled(!running);
            ui->btn_quick_61850->setEnabled(!running);
            ui->btn_tcp_probe_start->setEnabled(!running);
            ui->btn_interface_probe->setEnabled(!running);
        } else if (task == TaskType::Diagnosis) {
            ui->btn_diagnose->setEnabled(!running && ui->cmb_scenario->currentIndex() < 2);
        } else if (task == TaskType::LocalPortLookup) {
            ui->btn_local_port->setEnabled(!running);
            ui->btn_refresh->setEnabled(!running);
        } else if (task == TaskType::ArpLookup) {
            ui->btn_arp_refresh->setEnabled(!running);
            ui->btn_refresh->setEnabled(!running);
        } else if (task == TaskType::RouteAnalysis) {
            ui->btn_refresh->setEnabled(!running);
            ui->btn_interface_details->setEnabled(!running);
        } else if (task == TaskType::PacketCapture || task == TaskType::CaptureSave) {
            ui->btn_capture_save->setEnabled(!running);
        }
    });

    connect(m_controller.get(), &NetworkToolController::operationFinished,
            this, [this](const OperationResult &result) {
        if (result.task != TaskType::PacketCapture) return;
        ui->lbl_capture_status->setText(result.success
            ? QStringLiteral("抓包已停止，共 %1 个数据包").arg(m_capturePacketCount)
            : QStringLiteral("抓包异常：%1").arg(result.summary));
    });

    connect(m_controller.get(), &NetworkToolController::packetCountChanged,
            this, [this](quint64 packetCount) {
        m_capturePacketCount = packetCount;
        if (m_toolState == ToolState::Capturing) {
            ui->lbl_capture_status->setText(packetCount == 0
                ? QStringLiteral("正在抓包…")
                : QStringLiteral("已捕获 %1 个数据包").arg(packetCount));
        }
    });

    connect(m_controller.get(), &NetworkToolController::routeAnalysisReady,
            this, [this](const RouteAnalysisResult &result) {
        const QString formatted = formatRouteAnalysis(result);
        const QString existing = ui->txb_route_analysis->toPlainText();
        ui->txb_route_analysis->setText(existing.isEmpty()
            ? formatted : existing + QStringLiteral("\n\n") + formatted);
    });
    connect(m_controller.get(), &NetworkToolController::diagnosisReady,
            this, [this](const DiagnosisReport &report) {
        const QString scenario = report.scenario == Scenario::Iec61850
            ? QStringLiteral("IEC 61850 MMS") : QStringLiteral("IEC 104");
        QString text = QStringLiteral("诊断目标：%1\n场景：%2\n")
            .arg(report.target, scenario);
        for (const DiagnosisStep &step : report.steps) {
            text += QStringLiteral("%1 %2：%3\n")
                .arg(step.passed ? QStringLiteral("✓") : QStringLiteral("✕"),
                     step.name, step.description);
            if (!step.suggestion.isEmpty()) text += QStringLiteral("  建议：%1\n").arg(step.suggestion);
        }
        text += QStringLiteral("综合判断：%1").arg(report.conclusion);
        ui->txb_results->append(text);
    });
}

void NetworkToolDialog::applyCommonTarget()
{
    const QString target = ui->le_target->text().trimmed();
    ui->le_ping_target->setText(target);
    ui->le_tcp_target->setText(target);
    ui->le_interface_target->setText(target);
    if (!target.isEmpty() && ui->cmb_scenario->currentIndex() < 2) {
        const int port = ui->cmb_scenario->currentIndex() == 0 ? 2404 : 102;
        ui->le_capture_filter->setText(
            QStringLiteral("host %1 and tcp port %2").arg(target).arg(port));
    }
}

void NetworkToolDialog::applyScenarioDefaults(int index)
{
    ui->btn_diagnose->setEnabled(index < 2);
    if (index >= 2)
        return;
    const int port = index == 0 ? 2404 : 102;
    ui->spb_tcp_port->setValue(port);
    ui->spb_local_port->setValue(port);
    ui->spb_interface_port->setValue(port);
    applyCommonTarget();
}

void NetworkToolDialog::updateInterfaceProbeControls(int index)
{
    ui->spb_interface_port->setEnabled(index == 1);
}

void NetworkToolDialog::updateStatusBar()
{
    // 计算机名
    ui->lbl_hostname->setText(QStringLiteral("计算机名：%1").arg(m_controller->hostName()));
    // 默认出口网卡
    const NetworkInterfaceInfo defIface = m_controller->defaultGatewayInterface();
    if (!defIface.name.isEmpty()) {
        ui->lbl_current_iface->setText(QStringLiteral("当前网卡：%1（%2）")
            .arg(defIface.name, defIface.ipv4Address));
    } else {
        ui->lbl_current_iface->setText(QStringLiteral("当前网卡：-"));
    }
    // 当前时间
    ui->lbl_datetime->setText(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
}

void NetworkToolDialog::showInterfaceDetails()
{
    const auto interfaces = m_controller->cachedInterfaces();
    if (interfaces.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("网卡详情"), QStringLiteral("无可用网卡信息，请先刷新。"));
        return;
    }

    QString detail;
    for (const NetworkInterfaceInfo &iface : interfaces) {
        detail += QStringLiteral("── %1 ──\n").arg(iface.name);
        detail += QStringLiteral("  系统描述：%1\n").arg(
            iface.description.isEmpty() ? QStringLiteral("-") : iface.description);
        detail += QStringLiteral("  状态：%1\n").arg(iface.state);
        detail += QStringLiteral("  IPv4 地址：%1\n").arg(iface.ipv4Address);
        detail += QStringLiteral("  子网掩码：%1\n").arg(iface.netmask);
        detail += QStringLiteral("  默认网关：%1\n").arg(
            iface.gateway.isEmpty() ? QStringLiteral("-") : iface.gateway);
        detail += QStringLiteral("  DNS：%1\n").arg(
            iface.dns.isEmpty() ? QStringLiteral("-") : iface.dns);
        detail += QStringLiteral("  MAC 地址：%1\n").arg(iface.macAddress);
        detail += QStringLiteral("  MTU：%1\n").arg(iface.mtu > 0
            ? QString::number(iface.mtu) : QStringLiteral("-"));
        detail += QStringLiteral("  速率：%1\n").arg(iface.speedBitsPerSecond > 0
            ? QStringLiteral("%1 Mbps").arg(iface.speedBitsPerSecond / 1000.0 / 1000.0, 0, 'f', 0)
            : QStringLiteral("-"));
        detail += QStringLiteral("  Interface Index：%1\n\n").arg(iface.interfaceIndex);
    }

    // 路由表
    const auto routes = m_controller->cachedRoutes();
    if (!routes.isEmpty()) {
        detail += QStringLiteral("── 路由表 ──\n");
        detail += QStringLiteral("%1 | %2 | %3 | %4 | %5\n")
            .arg(QStringLiteral("目标网络"), QStringLiteral("子网掩码"),
                 QStringLiteral("网关"), QStringLiteral("网卡"), QStringLiteral("Metric"));
        for (const RouteInfo &route : routes) {
            detail += QStringLiteral("%1 | %2 | %3 | %4 | %5\n")
                .arg(route.destination, route.netmask, route.gateway,
                     route.interfaceName).arg(route.metric);
        }
    }

    ui->txb_route_analysis->setText(detail);
}

void NetworkToolDialog::showRouteAnalysis()
{
    const QString target = ui->le_target->text().trimmed();
    if (target.isEmpty()) return;
    m_controller->requestRouteAnalysis(target);
}

void NetworkToolDialog::appendLog(const LogEntry &entry)
{
    static const char *levels[] = {"INFO", "SUCCESS", "WARNING", "ERROR"};
    QScrollBar *scrollBar = ui->txb_results->verticalScrollBar();
    const int previousValue = scrollBar->value();
    ui->txb_results->append(QStringLiteral("[%1] [%2] %3")
        .arg(entry.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
             QString::fromLatin1(levels[static_cast<int>(entry.level)]), entry.message));
    if (!m_controller->settings().autoScrollResults) scrollBar->setValue(previousValue);
}

void NetworkToolDialog::applySettings(const NetworkToolSettings &settings)
{
    m_controller->setSettings(settings);
    ui->spb_ping_count->setValue(settings.pingCount);
    ui->spb_ping_timeout->setValue(settings.pingTimeoutMs);
    ui->txb_results->document()->setMaximumBlockCount(settings.logMaxEntries);
    if (settings.rememberLastTarget && !settings.lastTarget.isEmpty()) {
        ui->le_target->setText(settings.lastTarget);
    }
}

PingRequest NetworkToolDialog::pingRequest() const
{
    return {ui->le_ping_target->text().trimmed(), ui->spb_ping_count->value(),
            ui->spb_ping_timeout->value(), QString()};
}

TcpProbeRequest NetworkToolDialog::tcpProbeRequest() const
{
    TcpProbeRequest request;
    request.target = ui->le_tcp_target->text().trimmed();
    request.port = static_cast<quint16>(ui->spb_tcp_port->value());
    return request;
}
