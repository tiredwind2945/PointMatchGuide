#include "networktoolcontroller.h"
#include "tools/networktool/core/networktoolvalidation.h"

#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHostAddress>
#include <QHostInfo>
#include <QHash>
#include <QProcess>
#include <QTcpSocket>
#include <QTextStream>
#include <QTimer>
#include <QSettings>
#include <QSaveFile>
#include <QtConcurrent>

#include <limits>

namespace NetworkTool {
namespace {

NetworkToolSettings normalizedSettings(NetworkToolSettings settings)
{
    settings.pingCount = qBound(1, settings.pingCount, 100);
    settings.pingTimeoutMs = qBound(100, settings.pingTimeoutMs, 60000);
    settings.tcpTimeoutMs = qBound(500, settings.tcpTimeoutMs, 30000);
    settings.logMaxEntries = qBound(100, settings.logMaxEntries, 10000);
    settings.captureSaveDir = settings.captureSaveDir.trimmed();
    settings.lastTarget = settings.lastTarget.trimmed();
    return settings;
}

} // namespace

NetworkToolController::NetworkToolController(QObject *parent)
    : QObject(parent)
    , m_pingProcess(std::make_unique<QProcess>())
    , m_queryProcess(std::make_unique<QProcess>())
    , m_captureProcess(std::make_unique<QProcess>())
    , m_tcpSocket(std::make_unique<QTcpSocket>())
    , m_tcpTimer(std::make_unique<QTimer>())
    , m_captureCountTimer(std::make_unique<QTimer>())
{
    qRegisterMetaType<OperationResult>();
    qRegisterMetaType<LogEntry>();
    qRegisterMetaType<ToolState>();
    qRegisterMetaType<TaskType>();
    qRegisterMetaType<PingStatistics>();
    qRegisterMetaType<RouteAnalysisResult>();
    qRegisterMetaType<DiagnosisReport>();
    m_tcpTimer->setSingleShot(true);
    m_captureCountTimer->setInterval(500);
    loadSettings();

    connect(m_pingProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &NetworkToolController::handlePingFinished);
    connect(m_pingProcess.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishOperation(m_pingTask, false, QStringLiteral("无法启动系统 Ping 工具"));
    });
    connect(m_queryProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &NetworkToolController::handleSystemQueryFinished);
    connect(m_queryProcess.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishOperation(m_queryTask, false, QStringLiteral("无法启动系统网络信息工具"),
                            m_queryProcess->errorString());
    });
    connect(m_tcpSocket.get(), &QTcpSocket::connected, this, [this]() {
        m_tcpTimer->stop();
        const QString peerName = m_tcpSocket->peerName();
        const quint16 peerPort = m_tcpSocket->peerPort();
        m_tcpSocket->disconnectFromHost();
        const QString detail = QStringLiteral("%1:%2 已建立 TCP 连接，耗时 %3 ms")
            .arg(peerName).arg(peerPort).arg(m_tcpElapsedTimer.elapsed());
        finishOperation(m_tcpTask, true, QStringLiteral("TCP 端口可达"), detail);
    });
    connect(m_tcpSocket.get(), QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::errorOccurred),
            this, [this](QAbstractSocket::SocketError error) {
        if (error == QAbstractSocket::RemoteHostClosedError || !m_tcpTimer->isActive()) return;
        m_tcpTimer->stop();
        QString summary;
        switch (error) {
        case QAbstractSocket::ConnectionRefusedError:
            summary = QStringLiteral("TCP 连接被拒绝");
            break;
        case QAbstractSocket::HostNotFoundError:
            summary = QStringLiteral("TCP 域名解析失败");
            break;
        case QAbstractSocket::NetworkError:
        case QAbstractSocket::SocketAddressNotAvailableError:
            summary = QStringLiteral("目标网络不可达");
            break;
        case QAbstractSocket::SocketAccessError:
            summary = QStringLiteral("TCP 连接权限不足");
            break;
        default:
            summary = QStringLiteral("TCP 连接失败");
            break;
        }
        finishOperation(m_tcpTask, false, summary, m_tcpSocket->errorString());
    });
    connect(m_tcpTimer.get(), &QTimer::timeout, this, [this]() {
        m_tcpSocket->abort();
        finishOperation(m_tcpTask, false, QStringLiteral("TCP 连接超时"),
                        QStringLiteral("请检查路由、防火墙和对端服务。"));
    });
    connect(m_captureProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        if (!m_captureActive) return;
        updateCapturePacketCount();
        m_captureCountTimer->stop();
        m_captureActive = false;
        const QString error = QString::fromLocal8Bit(m_captureProcess->readAllStandardError()).trimmed();
        if (m_captureStopRequested) {
            finishOperation(TaskType::PacketCapture, true, QStringLiteral("抓包已停止"), m_capturePath);
        } else {
            const bool success = status == QProcess::NormalExit && exitCode == 0;
            finishOperation(TaskType::PacketCapture, success,
                            success ? QStringLiteral("抓包已完成")
                                    : Services::captureFailureSummary(error),
                            error.isEmpty() ? m_capturePath : error);
        }
        m_captureStopRequested = false;
    });
    connect(m_captureProcess.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_captureActive) return;
        m_captureCountTimer->stop();
        m_captureActive = false;
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("无法启动抓包工具"),
                        QStringLiteral("Windows 请安装 Wireshark/dumpcap；Linux 请安装 tcpdump 并授予权限。"));
    });
    connect(m_captureCountTimer.get(), &QTimer::timeout,
            this, &NetworkToolController::updateCapturePacketCount);
}

NetworkToolController::~NetworkToolController()
{
    shutdown();
}

void NetworkToolController::refreshNetworkInformation()
{
    if (m_queryProcess->state() != QProcess::NotRunning) {
        rejectOperation(TaskType::RouteAnalysis, QStringLiteral("已有系统信息查询正在执行"));
        return;
    }
    m_errorState = false;
    m_interfaces = Services::networkInterfaces();
    m_routes.clear();
    m_defaultGatewayIface = {};

    emit interfacesChanged(m_interfaces);
    appendLog(LogLevel::Success, QStringLiteral("已刷新 %1 个有效 IPv4 网卡地址。").arg(m_interfaces.size()));

    const Services::CommandSpec command = Services::routeQueryCommand();
    runSystemQuery(TaskType::RouteAnalysis, command.program, command.arguments);
}

void NetworkToolController::startPing(const PingRequest &request)
{
    startPingProcess(request, TaskType::Ping);
}

void NetworkToolController::startPingProcess(const PingRequest &request, TaskType resultTask)
{
    if (m_pingProcess->state() != QProcess::NotRunning) {
        rejectOperation(resultTask, QStringLiteral("已有 Ping 任务正在执行"));
        return;
    }
    if (!validateTarget(request.target, resultTask)
        || !validatePingParameters(request, resultTask)) return;
    m_pingTask = resultTask;
    m_pingActive = true;
    beginOperation(resultTask);
    const QString source = request.localAddress.isEmpty()
        ? QString() : QStringLiteral("，源地址 %1").arg(request.localAddress);
    appendLog(LogLevel::Info, QStringLiteral("正在 Ping %1（%2 次%3）…")
                  .arg(request.target).arg(request.count).arg(source));
    const Services::CommandSpec command = Services::pingCommand(request);
    m_pingProcess->start(command.program, command.arguments);
}

void NetworkToolController::startTcpProbe(const TcpProbeRequest &request)
{ startTcpSocketProbe(request, TaskType::TcpProbe); }

void NetworkToolController::startQuickIec104Probe(const QString &target)
{
    TcpProbeRequest request{target, 2404, m_settings.tcpTimeoutMs, QString()};
    startTcpSocketProbe(request, TaskType::TcpProbe);
}

void NetworkToolController::startQuickIec61850Probe(const QString &target)
{
    TcpProbeRequest request{target, 102, m_settings.tcpTimeoutMs, QString()};
    startTcpSocketProbe(request, TaskType::TcpProbe);
}

void NetworkToolController::queryLocalPort(const PortLookupRequest &request)
{
    if (m_queryProcess->state() != QProcess::NotRunning) {
        rejectOperation(TaskType::LocalPortLookup, QStringLiteral("已有系统信息查询正在执行"));
        return;
    }
    if (!validatePort(request.port, TaskType::LocalPortLookup)) return;
    m_queryProcess->setProperty("port", request.port);
    const Services::CommandSpec command = Services::localPortQueryCommand();
    runSystemQuery(TaskType::LocalPortLookup, command.program, command.arguments);
    appendLog(LogLevel::Info, QStringLiteral("正在查询本机 TCP %1 端口占用…").arg(request.port));
}

void NetworkToolController::startInterfaceProbe(const InterfaceProbeRequest &request)
{
    QHostAddress localAddress;
    if (request.interfaceId.trimmed().isEmpty() || request.localAddress.trimmed().isEmpty()) {
        rejectOperation(TaskType::InterfaceProbe, QStringLiteral("请选择网卡"));
        return;
    }
    if (!localAddress.setAddress(request.localAddress)
        || localAddress.protocol() != QAbstractSocket::IPv4Protocol) {
        rejectOperation(TaskType::InterfaceProbe, QStringLiteral("所选网卡没有有效 IPv4 地址"));
        return;
    }
    if (request.type == InterfaceProbeType::Ping) {
        startPingProcess({request.target, m_settings.pingCount,
                          m_settings.pingTimeoutMs, request.localAddress},
                         TaskType::InterfaceProbe);
    } else {
        startTcpSocketProbe({request.target, request.port, m_settings.tcpTimeoutMs, request.localAddress},
                            TaskType::InterfaceProbe);
    }
}

void NetworkToolController::refreshArpTable()
{
    const Services::CommandSpec command = Services::arpQueryCommand();
    runSystemQuery(TaskType::ArpLookup, command.program, command.arguments);
}

void NetworkToolController::startPacketCapture(const PacketCaptureRequest &request)
{
    if (request.interfaceId.isEmpty()) {
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("请选择网卡"));
        return;
    }
    if (m_captureProcess->state() != QProcess::NotRunning) {
        rejectOperation(TaskType::PacketCapture, QStringLiteral("抓包正在进行中"));
        return;
    }
    if (!Services::isValidCaptureFilter(request.filter)) {
        finishOperation(TaskType::PacketCapture, false,
                        QStringLiteral("过滤表达式无效，请检查后重试"));
        return;
    }

    QString pathError;
    m_capturePath = Services::createCapturePath(request, m_settings.captureSaveDir, &pathError);
    if (m_capturePath.isEmpty()) {
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("无法创建抓包文件"), pathError);
        return;
    }

    m_capturePacketCounter.reset();
    emit packetCountChanged(0);
    m_captureStopRequested = false;
    m_captureActive = true;
    beginOperation(TaskType::PacketCapture);
    appendLog(LogLevel::Info, QStringLiteral("正在启动抓包：%1").arg(m_capturePath));
    const Services::CommandSpec command = Services::captureCommand(request, m_capturePath);
    m_captureProcess->start(command.program, command.arguments);
    m_captureCountTimer->start();
}

void NetworkToolController::stopPacketCapture()
{
    if (m_captureProcess->state() == QProcess::NotRunning) return;
    m_captureStopRequested = true;
    m_captureProcess->terminate();
    QTimer::singleShot(3000, m_captureProcess.get(), [this]() {
        if (m_captureProcess->state() != QProcess::NotRunning) m_captureProcess->kill();
    });
}

void NetworkToolController::savePacketCapture(const QString &path)
{
    if (m_captureActive) {
        rejectOperation(TaskType::CaptureSave, QStringLiteral("请先停止抓包再保存文件"));
        return;
    }
    if (m_capturePath.isEmpty() || !QFile::exists(m_capturePath)) {
        rejectOperation(TaskType::CaptureSave, QStringLiteral("没有可保存的抓包文件"));
        return;
    }
    if (m_captureSaveActive) {
        rejectOperation(TaskType::CaptureSave, QStringLiteral("抓包文件正在保存"));
        return;
    }

    m_captureSaveActive = true;
    beginOperation(TaskType::CaptureSave);
    appendLog(LogLevel::Info, QStringLiteral("正在保存抓包文件…"));
    auto *watcher = new QFutureWatcher<Services::CaptureCopyResult>(this);
    connect(watcher, &QFutureWatcher<Services::CaptureCopyResult>::finished, this,
            [this, watcher]() {
        const Services::CaptureCopyResult result = watcher->result();
        watcher->deleteLater();
        m_captureSaveActive = false;
        finishOperation(TaskType::CaptureSave, result.success,
                        result.success ? QStringLiteral("抓包文件已保存")
                                       : QStringLiteral("抓包文件保存失败"),
                        result.detail);
    });
    const QString sourcePath = m_capturePath;
    watcher->setFuture(QtConcurrent::run([sourcePath, path]() {
        return Services::copyCaptureFile(sourcePath, path);
    }));
}

void NetworkToolController::startDiagnosis(const DiagnosisRequest &request)
{
    if (!validateTarget(request.target, TaskType::Diagnosis)) return;
    if (request.scenario == Scenario::Custom) {
        rejectOperation(TaskType::Diagnosis,
                        QStringLiteral("一键诊断仅支持 IEC 104 或 IEC 61850 场景"));
        return;
    }
    if (m_diagnosisActive) {
        rejectOperation(TaskType::Diagnosis, QStringLiteral("一键诊断正在执行"));
        return;
    }
    if (m_pingActive || m_tcpActive || m_queryActive) {
        rejectOperation(TaskType::Diagnosis, QStringLiteral("请等待当前检测任务结束后再执行一键诊断"));
        return;
    }
    if (!validatePingParameters({request.target, request.pingCount,
                                 request.pingTimeoutMs, QString()},
                                TaskType::Diagnosis)) {
        return;
    }
    const QString scenarioName = request.scenario == Scenario::Iec61850
        ? QStringLiteral("IEC 61850") : QStringLiteral("IEC 104");
    appendLog(LogLevel::Info, QStringLiteral("开始 %1 基础网络诊断。").arg(scenarioName));

    m_diagnosisActive = true;
    m_diagnosisRequest = request;
    m_diagnosisReport = {};
    m_diagnosisReport.target = request.target;
    m_diagnosisReport.scenario = request.scenario;
    m_settings.lastTarget = request.target;
    m_diagnosisExpectedTask = TaskType::RouteAnalysis;
    m_diagnosisRoute = {};
    m_diagnosisResolvedTarget.clear();
    beginOperation(TaskType::Diagnosis);
    // 网卡枚举同步完成，路由查询异步返回并驱动后续诊断步骤。
    refreshNetworkInformation();

    // 步骤 1: 网卡检查
    DiagnosisStep stepNic;
    stepNic.name = QStringLiteral("本机网卡");
    if (m_interfaces.isEmpty()) {
        stepNic.passed = false;
        stepNic.description = QStringLiteral("未发现有效网卡");
        stepNic.suggestion = QStringLiteral("请检查网卡是否启用");
    } else {
        stepNic.passed = true;
        QStringList summaries;
        for (const NetworkInterfaceInfo &iface : m_interfaces)
            summaries.append(QStringLiteral("%1 / %2").arg(iface.name, iface.ipv4Address));
        stepNic.description = summaries.join(QStringLiteral("；"));
    }
    m_diagnosisReport.steps.append(stepNic);
}

void NetworkToolController::exportReport(const QString &path)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        finishOperation(TaskType::ReportExport, false, QStringLiteral("报告导出失败"), file.errorString());
        return;
    }

    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    stream << QStringLiteral("# 网络排障报告\n\n");
    stream << QStringLiteral("**生成时间**: %1\n\n").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    stream << QStringLiteral("**计算机名**: %1\n\n").arg(hostName());

    if (!m_settings.lastTarget.isEmpty())
        stream << QStringLiteral("**目标地址**: %1\n\n").arg(m_settings.lastTarget);

    // 网卡信息
    if (!m_interfaces.isEmpty()) {
        stream << QStringLiteral("## 本机网卡\n\n");
        stream << QStringLiteral("| 网卡名称 | IPv4 地址 | 网关 | 状态 |\n");
        stream << QStringLiteral("|---|---|---|---|\n");
        for (const NetworkInterfaceInfo &iface : m_interfaces) {
            stream << QStringLiteral("| %1 | %2 | %3 | %4 |\n")
                .arg(iface.name, iface.ipv4Address, iface.gateway, iface.state);
        }
        stream << '\n';
    }

    if (!m_arpEntries.isEmpty()) {
        stream << QStringLiteral("## ARP 缓存\n\n");
        stream << QStringLiteral("| IP 地址 | MAC 地址 | 类型 |\n");
        stream << QStringLiteral("|---|---|---|\n");
        for (const ArpEntry &entry : m_arpEntries) {
            stream << QStringLiteral("| %1 | %2 | %3 |\n")
                .arg(entry.ipAddress, entry.macAddress, entry.type);
        }
        stream << '\n';
    }

    if (!m_diagnosisReport.steps.isEmpty()) {
        stream << QStringLiteral("## 一键诊断\n\n");
        stream << QStringLiteral("**场景**：%1\n\n").arg(
            m_diagnosisReport.scenario == Scenario::Iec61850
                ? QStringLiteral("IEC 61850 MMS") : QStringLiteral("IEC 104"));
        for (const DiagnosisStep &step : m_diagnosisReport.steps) {
            stream << QStringLiteral("- %1 **%2**：%3\n")
                .arg(step.passed ? QStringLiteral("✓") : QStringLiteral("✕"),
                     step.name, step.description);
            if (!step.suggestion.isEmpty())
                stream << QStringLiteral("  - 建议：%1\n").arg(step.suggestion);
        }
        stream << QStringLiteral("\n**综合判断**：%1\n\n").arg(m_diagnosisReport.conclusion);
    }

    if (!m_capturePath.isEmpty() && QFile::exists(m_capturePath))
        stream << QStringLiteral("## 抓包文件\n\n`%1`\n\n").arg(m_capturePath);

    // 日志
    stream << QStringLiteral("## 操作日志\n\n");
    static const char *levelNames[] = {"INFO", "SUCCESS", "WARNING", "ERROR"};
    for (const LogEntry &entry : m_reportLogs) {
        stream << QStringLiteral("- [%1] [%2] %3\n")
            .arg(entry.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                 QString::fromLatin1(levelNames[static_cast<int>(entry.level)]),
                 entry.message);
    }

    stream.flush();
    const bool saved = stream.status() == QTextStream::Ok && file.commit();
    finishOperation(TaskType::ReportExport, saved,
                    saved ? QStringLiteral("报告已导出") : QStringLiteral("报告导出失败"),
                    saved ? path : file.errorString());
}

NetworkToolSettings NetworkToolController::settings() const
{
    return m_settings;
}

void NetworkToolController::setSettings(const NetworkToolSettings &settings)
{
    m_settings = normalizedSettings(settings);
    saveSettings();
}

QString NetworkToolController::hostName() const
{
    const QString name = QHostInfo::localHostName();
    return name.isEmpty() ? QStringLiteral("未知") : name;
}

NetworkInterfaceInfo NetworkToolController::defaultGatewayInterface() const
{
    return m_defaultGatewayIface;
}

QList<RouteInfo> NetworkToolController::cachedRoutes() const
{
    return m_routes;
}

QList<NetworkInterfaceInfo> NetworkToolController::cachedInterfaces() const
{
    return m_interfaces;
}

RouteAnalysisResult NetworkToolController::analyzeTargetRoute(const QString &target) const
{
    return analyzeRouteFromTable(target, m_routes, m_interfaces);
}

void NetworkToolController::requestRouteAnalysis(const QString &target)
{
    if (!validateTarget(target, TaskType::RouteAnalysis)) return;
    if (m_routeLookupActive) {
        rejectOperation(TaskType::RouteAnalysis, QStringLiteral("目标路由分析正在执行"));
        return;
    }
    m_routeLookupActive = true;
    beginOperation(TaskType::RouteAnalysis);
    resolveRouteAnalysis(target.trimmed(), false);
}

void NetworkToolController::shutdown()
{
    if (m_shuttingDown) return;
    m_shuttingDown = true;
    m_diagnosisActive = false;
    m_routeLookupActive = false;
    m_tcpTimer->stop();
    m_captureCountTimer->stop();
    m_tcpSocket->abort();

    const auto stopProcess = [](QProcess *process, bool graceful) {
        if (!process || process->state() == QProcess::NotRunning) return;
        if (graceful) process->terminate(); else process->kill();
        if (!process->waitForFinished(graceful ? 1500 : 500)) {
            process->kill();
            process->waitForFinished(1000);
        }
    };
    stopProcess(m_pingProcess.get(), false);
    stopProcess(m_queryProcess.get(), false);
    if (m_captureProcess->state() != QProcess::NotRunning) {
        m_captureStopRequested = true;
        stopProcess(m_captureProcess.get(), true);
        updateCapturePacketCount();
    }
}

void NetworkToolController::appendLog(LogLevel level, const QString &message)
{
    const LogEntry entry{QDateTime::currentDateTime(), level, message};
    m_reportLogs.append(entry);

    // 控制日志条数上限
    while (m_reportLogs.size() > m_settings.logMaxEntries)
        m_reportLogs.removeFirst();

    emit logAdded(entry);
}

void NetworkToolController::finishOperation(TaskType task, bool success, const QString &summary,
                                             const QString &detail)
{
    if (m_pingActive && task == m_pingTask) m_pingActive = false;
    if (m_tcpActive && task == m_tcpTask) m_tcpActive = false;
    if (task == TaskType::RouteAnalysis || task == TaskType::ArpLookup
        || task == TaskType::LocalPortLookup) m_queryActive = false;
    if (!success) m_errorState = true;
    emit taskRunningChanged(task, false);
    appendLog(success ? LogLevel::Success : LogLevel::Error,
              detail.isEmpty() ? summary : QStringLiteral("%1：%2").arg(summary, detail));
    emit operationFinished({task, success, summary, detail});
    if (!m_shuttingDown) advanceDiagnosis(task, success, summary, detail);
    updateOverallState();
}

void NetworkToolController::rejectOperation(TaskType task, const QString &summary, const QString &detail)
{
    appendLog(LogLevel::Warning, detail.isEmpty() ? summary : QStringLiteral("%1：%2").arg(summary, detail));
    emit operationFinished({task, false, summary, detail});
}

bool NetworkToolController::validateTarget(const QString &target, TaskType task)
{
    if (isValidTarget(target)) return true;
    rejectOperation(task, QStringLiteral("请输入有效的 IPv4 地址或域名"));
    return false;
}

bool NetworkToolController::validatePort(int port, TaskType task)
{
    if (isValidPort(port)) return true;
    rejectOperation(task, QStringLiteral("端口号必须在 1 ~ 65535 之间"));
    return false;
}

bool NetworkToolController::validatePingParameters(const PingRequest &request, TaskType task)
{
    if (request.count < 1 || request.count > 100) {
        rejectOperation(task, QStringLiteral("Ping 次数必须在 1 ~ 100 之间"));
        return false;
    }
    if (request.timeoutMs < 100 || request.timeoutMs > 60000) {
        rejectOperation(task, QStringLiteral("Ping 超时必须在 100 ~ 60000 ms 之间"));
        return false;
    }
    return true;
}

void NetworkToolController::beginOperation(TaskType task)
{
    m_errorState = false;
    emit taskRunningChanged(task, true);
    updateOverallState();
}

void NetworkToolController::startTcpSocketProbe(const TcpProbeRequest &request, TaskType resultTask)
{
    if (m_tcpSocket->state() != QAbstractSocket::UnconnectedState) {
        rejectOperation(resultTask, QStringLiteral("已有 TCP 检测任务正在执行"));
        return;
    }
    if (!validateTarget(request.target, resultTask) || !validatePort(request.port, resultTask)) return;
    if (request.timeoutMs < 1) {
        rejectOperation(resultTask, QStringLiteral("TCP 超时时间必须大于 0 ms"));
        return;
    }

    m_tcpTask = resultTask;
    if (!request.localAddress.isEmpty()) {
        QHostAddress localAddress;
        if (!localAddress.setAddress(request.localAddress)
            || localAddress.protocol() != QAbstractSocket::IPv4Protocol
            || !m_tcpSocket->bind(localAddress)) {
            finishOperation(resultTask, false, QStringLiteral("绑定指定网卡失败"),
                            m_tcpSocket->errorString());
            return;
        }
    }
    m_tcpActive = true;
    beginOperation(resultTask);
    appendLog(LogLevel::Info, QStringLiteral("正在检测 %1:%2…").arg(request.target).arg(request.port));
    m_tcpElapsedTimer.start();
    m_tcpTimer->start(request.timeoutMs);
    m_tcpSocket->connectToHost(request.target.trimmed(), request.port);
}

void NetworkToolController::runSystemQuery(TaskType task, const QString &program,
                                           const QStringList &arguments)
{
    if (m_queryProcess->state() != QProcess::NotRunning) {
        rejectOperation(task, QStringLiteral("已有系统信息查询正在执行"));
        return;
    }
    m_queryTask = task;
    m_queryActive = true;
    beginOperation(task);
    m_queryProcess->start(program, arguments);
}

void NetworkToolController::handlePingFinished(int exitCode, QProcess::ExitStatus status)
{
    const QString output = QString::fromLocal8Bit(m_pingProcess->readAllStandardOutput())
        + QString::fromLocal8Bit(m_pingProcess->readAllStandardError());
    const bool success = status == QProcess::NormalExit && exitCode == 0;

    // 解析 Ping 统计信息
    const PingStatistics stats = parsePingOutput(output);
    if (stats.valid) {
        emit pingStatisticsReady(stats);
        finishOperation(m_pingTask, success,
                        success ? QStringLiteral("Ping 成功") : Services::pingFailureSummary(output),
                        formatPingStatistics(stats));
    } else {
        finishOperation(m_pingTask, success,
                        success ? QStringLiteral("Ping 完成") : Services::pingFailureSummary(output),
                        output.trimmed());
    }
}

void NetworkToolController::handleSystemQueryFinished(int exitCode, QProcess::ExitStatus status)
{
    const QString output = QString::fromLocal8Bit(m_queryProcess->readAllStandardOutput())
        + QString::fromLocal8Bit(m_queryProcess->readAllStandardError());

    if (m_queryTask == TaskType::ArpLookup) {
        m_arpEntries = parseArpOutput(output);
        emit arpTableChanged(m_arpEntries);
    }

    if (m_queryTask == TaskType::RouteAnalysis) {
        m_routes = Services::parseSystemRouteOutput(output);
        updateDefaultGateway();
        emit interfacesChanged(m_interfaces);
        emit routesChanged(m_routes);
        const bool success = status == QProcess::NormalExit && exitCode == 0;
        finishOperation(TaskType::RouteAnalysis, success,
                        success ? QStringLiteral("路由表读取完成") : QStringLiteral("路由表读取失败"),
                        success ? QString() : output.trimmed());
        return;
    }

    QString detail = output.trimmed();
    const bool success = status == QProcess::NormalExit && exitCode == 0;
    if (m_queryTask == TaskType::LocalPortLookup && success) {
        const quint16 port = static_cast<quint16>(m_queryProcess->property("port").toUInt());
        detail = Services::formatLocalPortResult(detail, port);
    }

    finishOperation(m_queryTask, success,
                    success ? QStringLiteral("系统信息查询完成") : QStringLiteral("系统信息查询失败"),
                    detail);
}

void NetworkToolController::updateDefaultGateway()
{
    m_defaultGatewayIface = {};
    QHash<int, int> interfaceMetrics;
    int defaultMetric = std::numeric_limits<int>::max();
    for (const RouteInfo &route : m_routes) {
        if (route.destination != QStringLiteral("0.0.0.0")) continue;
        for (int index = 0; index < m_interfaces.size(); ++index) {
            NetworkInterfaceInfo &iface = m_interfaces[index];
            if (iface.name == route.interfaceName || iface.id == route.interfaceName
                || iface.ipv4Address == route.interfaceName) {
                if (!interfaceMetrics.contains(index)
                    || route.metric < interfaceMetrics.value(index)) {
                    iface.gateway = route.gateway;
                    interfaceMetrics.insert(index, route.metric);
                }
                if (route.metric < defaultMetric) {
                    m_defaultGatewayIface = iface;
                    defaultMetric = route.metric;
                }
                break;
            }
        }
    }
    if (m_defaultGatewayIface.name.isEmpty()) {
        for (const NetworkInterfaceInfo &iface : m_interfaces) {
            if (!iface.gateway.isEmpty()) {
                m_defaultGatewayIface = iface;
                break;
            }
        }
    }
}

void NetworkToolController::updateOverallState()
{
    if (m_captureActive) {
        emit stateChanged(ToolState::Capturing);
    } else if (m_pingActive || m_tcpActive || m_queryActive
               || m_captureSaveActive || m_routeLookupActive || m_diagnosisActive) {
        emit stateChanged(ToolState::Probing);
    } else if (m_errorState) {
        emit stateChanged(ToolState::Error);
    } else {
        emit stateChanged(ToolState::Ready);
    }
}

void NetworkToolController::resolveRouteAnalysis(const QString &target, bool forDiagnosis)
{
    QHostAddress numericAddress;
    if (numericAddress.setAddress(target)
        && numericAddress.protocol() == QAbstractSocket::IPv4Protocol) {
        completeRouteAnalysis(target, {numericAddress}, forDiagnosis);
        return;
    }

    QHostInfo::lookupHost(target, this,
                          [this, target, forDiagnosis](const QHostInfo &hostInfo) {
        if (m_shuttingDown) return;
        completeRouteAnalysis(target, hostInfo.addresses(), forDiagnosis,
                              hostInfo.error() == QHostInfo::NoError
                                  ? QString() : hostInfo.errorString());
    });
}

void NetworkToolController::completeRouteAnalysis(const QString &originalTarget,
                                                  const QList<QHostAddress> &addresses,
                                                  bool forDiagnosis,
                                                  const QString &resolutionError)
{
    RouteAnalysisResult result;
    result.target = originalTarget;
    QString resolvedTarget;
    for (const QHostAddress &address : addresses) {
        if (address.protocol() != QAbstractSocket::IPv4Protocol) continue;
        if (resolvedTarget.isEmpty()) resolvedTarget = address.toString();
        RouteAnalysisResult candidate = analyzeRouteFromTable(address.toString(), m_routes, m_interfaces);
        candidate.target = originalTarget;
        if (candidate.valid) {
            result = candidate;
            resolvedTarget = address.toString();
            break;
        }
    }

    if (forDiagnosis) {
        continueDiagnosisAfterRoute(result, resolvedTarget);
        return;
    }

    m_routeLookupActive = false;
    emit taskRunningChanged(TaskType::RouteAnalysis, false);
    emit routeAnalysisReady(result);
    if (result.valid) {
        appendLog(LogLevel::Success, QStringLiteral("目标路由分析完成：%1").arg(result.interfaceName));
    } else {
        appendLog(LogLevel::Error,
                  resolutionError.isEmpty()
                      ? QStringLiteral("无法分析到目标 %1 的路由").arg(originalTarget)
                      : QStringLiteral("域名解析失败：%1").arg(resolutionError));
        m_errorState = true;
    }
    updateOverallState();
}

void NetworkToolController::continueDiagnosisAfterRoute(const RouteAnalysisResult &route,
                                                        const QString &resolvedTarget)
{
    if (!m_diagnosisActive || m_diagnosisExpectedTask != TaskType::RouteAnalysis) return;
    DiagnosisStep step;
    step.name = QStringLiteral("路由");
    step.passed = route.valid;
    step.description = formatRouteAnalysis(route);
    if (!route.valid) step.suggestion = QStringLiteral("请检查域名解析、本机路由配置和默认网关。");
    m_diagnosisReport.steps.append(step);
    m_diagnosisRoute = route;
    m_diagnosisResolvedTarget = resolvedTarget;
    m_diagnosisExpectedTask = TaskType::Ping;
    const QString probeTarget = resolvedTarget.isEmpty()
        ? m_diagnosisRequest.target : resolvedTarget;
    startPingProcess({probeTarget, m_diagnosisRequest.pingCount,
                      m_diagnosisRequest.pingTimeoutMs, QString()},
                     TaskType::Ping);
}

void NetworkToolController::updateCapturePacketCount()
{
    const quint64 previous = m_capturePacketCounter.count();
    const quint64 current = m_capturePacketCounter.update(m_capturePath);
    if (current != previous) emit packetCountChanged(current);
}

void NetworkToolController::advanceDiagnosis(TaskType task, bool success,
                                             const QString &summary, const QString &detail)
{
    if (!m_diagnosisActive || task != m_diagnosisExpectedTask) return;

    DiagnosisStep step;
    step.passed = success;
    step.description = detail.isEmpty() ? summary : detail;
    if (task == TaskType::RouteAnalysis) {
        if (!success) {
            RouteAnalysisResult route;
            route.target = m_diagnosisRequest.target;
            continueDiagnosisAfterRoute(route, QString());
        } else {
            resolveRouteAnalysis(m_diagnosisRequest.target, true);
        }
        return;
    }
    if (task == TaskType::Ping) {
        step.name = QStringLiteral("Ping");
        if (!success) step.suggestion = QStringLiteral("请检查目标地址、链路、网关和 ICMP 防火墙策略。");
        m_diagnosisReport.steps.append(step);
        m_diagnosisExpectedTask = TaskType::ArpLookup;
        refreshArpTable();
        return;
    }
    if (task == TaskType::ArpLookup) {
        step.name = QStringLiteral("ARP");
        QString expectedAddress = m_diagnosisRoute.isOnLink
            ? m_diagnosisResolvedTarget : m_diagnosisRoute.nextHop;
        bool localTarget = false;
        for (const NetworkInterfaceInfo &iface : m_interfaces) {
            if (iface.ipv4Address == m_diagnosisResolvedTarget) {
                localTarget = true;
                break;
            }
        }
        const ArpEntry *matchedEntry = nullptr;
        for (const ArpEntry &entry : m_arpEntries) {
            if (entry.ipAddress == expectedAddress) {
                matchedEntry = &entry;
                break;
            }
        }
        if (localTarget) {
            step.passed = success;
            step.description = QStringLiteral("目标为本机地址，无需 ARP 邻居解析");
        } else if (success && matchedEntry) {
            step.passed = true;
            step.description = QStringLiteral("%1 对应 MAC：%2（%3）")
                .arg(expectedAddress, matchedEntry->macAddress, matchedEntry->type);
        } else {
            step.passed = false;
            step.description = success
                ? QStringLiteral("ARP 缓存中未找到 %1").arg(
                      expectedAddress.isEmpty() ? QStringLiteral("目标或下一跳") : expectedAddress)
                : (detail.isEmpty() ? summary : detail);
            step.suggestion = QStringLiteral("请检查同网段邻居、下一跳网关和网卡配置。");
        }
        m_diagnosisReport.steps.append(step);
        m_diagnosisExpectedTask = TaskType::TcpProbe;
        const quint16 port = m_diagnosisRequest.scenario == Scenario::Iec61850 ? 102 : 2404;
        const QString probeTarget = m_diagnosisResolvedTarget.isEmpty()
            ? m_diagnosisRequest.target : m_diagnosisResolvedTarget;
        startTcpProbe({probeTarget, port, m_settings.tcpTimeoutMs, QString()});
        return;
    }
    if (task == TaskType::TcpProbe) {
        step.name = m_diagnosisRequest.scenario == Scenario::Iec61850
            ? QStringLiteral("TCP 102") : QStringLiteral("TCP 2404");
        if (!success) step.suggestion = QStringLiteral("请检查对端服务、监听地址、端口和防火墙规则。");
        m_diagnosisReport.steps.append(step);
        int passed = 0;
        for (const DiagnosisStep &item : m_diagnosisReport.steps) {
            if (item.passed) ++passed;
            if (!item.suggestion.isEmpty()) m_diagnosisReport.suggestions.append(item.suggestion);
        }
        m_diagnosisReport.conclusion = passed == m_diagnosisReport.steps.size()
            ? QStringLiteral("基础网络与目标 TCP 端口均可达；如业务仍异常，请进入协议层继续排查。")
            : (passed == m_diagnosisReport.steps.size() - 1 && !step.passed
                ? QStringLiteral("目标网络层可达，但 TCP %1 未成功建立连接。")
                      .arg(m_diagnosisRequest.scenario == Scenario::Iec61850 ? 102 : 2404)
                : QStringLiteral("基础网络诊断发现异常，请按建议逐项排查。"));
        m_diagnosisActive = false;
        m_errorState = passed != m_diagnosisReport.steps.size();
        emit taskRunningChanged(TaskType::Diagnosis, false);
        emit diagnosisReady(m_diagnosisReport);
        appendLog(LogLevel::Info, QStringLiteral("一键诊断完成：%1").arg(m_diagnosisReport.conclusion));
    }
}

void NetworkToolController::saveSettings() const
{
    QSettings store;
    store.beginGroup(QStringLiteral("networktool"));
    store.setValue(QStringLiteral("pingCount"), m_settings.pingCount);
    store.setValue(QStringLiteral("pingTimeoutMs"), m_settings.pingTimeoutMs);
    store.setValue(QStringLiteral("tcpTimeoutMs"), m_settings.tcpTimeoutMs);
    store.setValue(QStringLiteral("captureSaveDir"), m_settings.captureSaveDir);
    store.setValue(QStringLiteral("logMaxEntries"), m_settings.logMaxEntries);
    store.setValue(QStringLiteral("autoScrollResults"), m_settings.autoScrollResults);
    store.setValue(QStringLiteral("rememberLastTarget"), m_settings.rememberLastTarget);
    store.setValue(QStringLiteral("lastTarget"),
                   m_settings.rememberLastTarget ? m_settings.lastTarget : QString());
    store.endGroup();
}

void NetworkToolController::loadSettings()
{
    QSettings store;
    store.beginGroup(QStringLiteral("networktool"));
    m_settings.pingCount = store.value(QStringLiteral("pingCount"), 4).toInt();
    m_settings.pingTimeoutMs = store.value(QStringLiteral("pingTimeoutMs"), 1000).toInt();
    m_settings.tcpTimeoutMs = store.value(QStringLiteral("tcpTimeoutMs"), 3000).toInt();
    m_settings.captureSaveDir = store.value(QStringLiteral("captureSaveDir")).toString();
    m_settings.logMaxEntries = store.value(QStringLiteral("logMaxEntries"), 2000).toInt();
    m_settings.autoScrollResults = store.value(QStringLiteral("autoScrollResults"), true).toBool();
    m_settings.rememberLastTarget = store.value(QStringLiteral("rememberLastTarget"), false).toBool();
    m_settings.lastTarget = store.value(QStringLiteral("lastTarget")).toString();
    store.endGroup();
    m_settings = normalizedSettings(m_settings);
}

} // namespace NetworkTool
