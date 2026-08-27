#include "networktooldialog.h"
#include "ui_networktooldialog.h"
#include "ui/controllers/networktoolcontroller.h"

#include <QFileDialog>
#include <QTextDocument>

using namespace NetworkTool;

NetworkToolDialog::NetworkToolDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::NetworkToolDialog>())
    , m_controller(std::make_unique<NetworkToolController>())
{
    ui->setupUi(this);
    setupConnections();
    applyCommonTarget();
    applyScenarioDefaults(ui->cmb_scenario->currentIndex());
    updateInterfaceProbeControls(ui->cmb_interface_probe_type->currentIndex());
    ui->txb_results->document()->setMaximumBlockCount(2000);
}

NetworkToolDialog::~NetworkToolDialog()
{
    m_controller->shutdown();
}

void NetworkToolDialog::setupConnections()
{
    connect(ui->le_target, &QLineEdit::textChanged, this, [this]() { applyCommonTarget(); });
    connect(ui->cmb_scenario, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) { applyScenarioDefaults(index); });
    connect(ui->cmb_interface_probe_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) { updateInterfaceProbeControls(index); });

    connect(ui->btn_refresh, &QPushButton::clicked, m_controller.get(),
            &NetworkToolController::refreshNetworkInformation);
    connect(ui->btn_ping, &QPushButton::clicked, this,
            [this]() { m_controller->startPing(pingRequest()); });
    connect(ui->btn_tcp_probe, &QPushButton::clicked, this,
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
    connect(ui->btn_local_port, &QPushButton::clicked, this, [this]() {
        m_controller->queryLocalPort({static_cast<quint16>(ui->spb_local_port->value())});
    });
    connect(ui->btn_interface_probe, &QPushButton::clicked, this, [this]() {
        InterfaceProbeRequest request;
        request.interfaceId = ui->cmb_interface_probe->currentData().toString();
        request.localAddress = ui->cmb_interface_probe->currentText();
        request.target = ui->le_interface_target->text().trimmed();
        request.type = ui->cmb_interface_probe_type->currentIndex() == 0
            ? InterfaceProbeType::Ping : InterfaceProbeType::Tcp;
        request.port = static_cast<quint16>(ui->spb_interface_port->value());
        m_controller->startInterfaceProbe(request);
    });
    connect(ui->btn_arp_refresh, &QPushButton::clicked, m_controller.get(),
            &NetworkToolController::refreshArpTable);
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
    connect(ui->btn_clear, &QPushButton::clicked, ui->txb_results, &QTextBrowser::clear);
    connect(ui->btn_export, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出排障报告"), QString(),
            QStringLiteral("Markdown (*.md);;文本文件 (*.txt)"));
        if (!path.isEmpty())
            m_controller->exportReport(path);
    });
    connect(m_controller.get(), &NetworkToolController::logAdded,
            this, &NetworkToolDialog::appendLog);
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

void NetworkToolDialog::appendLog(const LogEntry &entry)
{
    static const char *levels[] = {"INFO", "SUCCESS", "WARNING", "ERROR"};
    ui->txb_results->append(QStringLiteral("[%1] [%2] %3")
        .arg(entry.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
             QString::fromLatin1(levels[static_cast<int>(entry.level)]), entry.message));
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
