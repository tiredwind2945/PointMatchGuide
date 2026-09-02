#include "networktoolcontroller.h"
#include "tools/networktool/core/networktoolvalidation.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTextStream>
#include <QTimer>
#include <QSettings>
#include <QSaveFile>

namespace NetworkTool {

NetworkToolController::NetworkToolController(QObject *parent)
    : QObject(parent)
    , m_pingProcess(std::make_unique<QProcess>())
    , m_queryProcess(std::make_unique<QProcess>())
    , m_captureProcess(std::make_unique<QProcess>())
    , m_tcpSocket(std::make_unique<QTcpSocket>())
    , m_tcpTimer(std::make_unique<QTimer>())
    , m_statusTimer(std::make_unique<QTimer>())
{
    qRegisterMetaType<OperationResult>();
    qRegisterMetaType<LogEntry>();
    qRegisterMetaType<ToolState>();
    qRegisterMetaType<TaskType>();
    qRegisterMetaType<PingStatistics>();
    qRegisterMetaType<RouteAnalysisResult>();
    qRegisterMetaType<DiagnosisReport>();
    m_tcpTimer->setSingleShot(true);
    m_statusTimer->setInterval(1000);
    loadSettings();

    connect(m_pingProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &NetworkToolController::handlePingFinished);
    connect(m_pingProcess.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishOperation(TaskType::Ping, false, QStringLiteral("无法启动系统 Ping 工具"));
    });
    connect(m_queryProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus) { handleSystemQueryFinished(exitCode); });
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
        const QString detail = QStringLiteral("%1:%2 已建立 TCP 连接").arg(peerName).arg(peerPort);
        finishOperation(m_tcpTask, true, QStringLiteral("TCP 端口可达"), detail);
    });
    connect(m_tcpSocket.get(), QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::errorOccurred),
            this, [this](QAbstractSocket::SocketError error) {
        if (error == QAbstractSocket::RemoteHostClosedError || !m_tcpTimer->isActive()) return;
        m_tcpTimer->stop();
        finishOperation(m_tcpTask, false, QStringLiteral("TCP 连接失败"), m_tcpSocket->errorString());
    });
    connect(m_tcpTimer.get(), &QTimer::timeout, this, [this]() {
        m_tcpSocket->abort();
        finishOperation(m_tcpTask, false, QStringLiteral("TCP 连接超时"),
                        QStringLiteral("请检查路由、防火墙和对端服务。"));
    });
    connect(m_captureProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        if (!m_captureActive) return;
        m_captureActive = false;
        emit taskRunningChanged(TaskType::PacketCapture, false);
        const QString error = QString::fromLocal8Bit(m_captureProcess->readAllStandardError()).trimmed();
        finishOperation(TaskType::PacketCapture,
                        status == QProcess::NormalExit && (exitCode == 0 || exitCode == 1),
                        QStringLiteral("抓包已停止"), error.isEmpty() ? m_capturePath : error);
    });
    connect(m_captureProcess.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_captureActive) return;
        m_captureActive = false;
        emit taskRunningChanged(TaskType::PacketCapture, false);
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("无法启动抓包工具"),
                        QStringLiteral("Windows 请安装 Wireshark/dumpcap；Linux 请安装 tcpdump 并授予权限。"));
    });
}

NetworkToolController::~NetworkToolController() = default;

void NetworkToolController::refreshNetworkInformation()
{
    m_interfaces.clear();
    m_routes.clear();

    // 枚举所有有效 IPv4 网卡
    for (const QNetworkInterface &item : QNetworkInterface::allInterfaces()) {
        if (!(item.flags() & QNetworkInterface::IsUp) || (item.flags() & QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry &address : item.addressEntries()) {
            if (address.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            NetworkInterfaceInfo info;
            info.id = item.name();
            info.name = item.humanReadableName();
            info.description = item.name();
            info.ipv4Address = address.ip().toString();
            info.netmask = address.netmask().toString();
            info.macAddress = item.hardwareAddress();
            // Qt5 不提供逐网卡 DNS；留空，平台服务扩展时再填充真实值。
            info.dns.clear();
            info.state = QStringLiteral("已启用");
            info.interfaceIndex = item.index();
            m_interfaces.append(info);
        }
    }

    emit interfacesChanged(m_interfaces);
    appendLog(LogLevel::Success, QStringLiteral("已刷新 %1 个有效 IPv4 网卡地址。").arg(m_interfaces.size()));

    // 读取路由表
#ifdef Q_OS_WIN
    runSystemQuery(TaskType::RouteAnalysis, QStringLiteral("route"), {QStringLiteral("print")});
#else
    runSystemQuery(TaskType::RouteAnalysis, QStringLiteral("ip"),
                   {QStringLiteral("route"), QStringLiteral("show")});
#endif
}

void NetworkToolController::startPing(const PingRequest &request)
{
    if (m_pingProcess->state() != QProcess::NotRunning) {
        rejectOperation(TaskType::Ping, QStringLiteral("已有 Ping 任务正在执行"));
        return;
    }
    if (!validateTarget(request.target, TaskType::Ping)) return;
    QStringList arguments;
#ifdef Q_OS_WIN
    arguments << QStringLiteral("-n") << QString::number(request.count)
              << QStringLiteral("-w") << QString::number(request.timeoutMs);
    if (!request.localAddress.isEmpty())
        arguments << QStringLiteral("-S") << request.localAddress;
#else
    arguments << QStringLiteral("-c") << QString::number(request.count)
              << QStringLiteral("-W") << QString::number(qMax(1, (request.timeoutMs + 999) / 1000));
    if (!request.localAddress.isEmpty())
        arguments << QStringLiteral("-I") << request.localAddress;
#endif
    arguments << request.target.trimmed();
    m_pingActive = true;
    emit taskRunningChanged(TaskType::Ping, true);
    updateOverallState();
    appendLog(LogLevel::Info, QStringLiteral("正在 Ping %1（%2 次）…").arg(request.target).arg(request.count));
    m_pingProcess->start(QStringLiteral("ping"), arguments);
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
#ifdef Q_OS_WIN
    runSystemQuery(TaskType::LocalPortLookup, QStringLiteral("netstat"),
                   {QStringLiteral("-ano"), QStringLiteral("-p"), QStringLiteral("tcp")});
#else
    runSystemQuery(TaskType::LocalPortLookup, QStringLiteral("ss"), {QStringLiteral("-ltnp")});
#endif
    appendLog(LogLevel::Info, QStringLiteral("正在查询本机 TCP %1 端口占用…").arg(request.port));
}

void NetworkToolController::startInterfaceProbe(const InterfaceProbeRequest &request)
{
    if (request.type == InterfaceProbeType::Ping) {
        startPing({request.target, 4, 1000, request.localAddress});
    } else {
        startTcpSocketProbe({request.target, request.port, m_settings.tcpTimeoutMs, request.localAddress},
                            TaskType::InterfaceProbe);
    }
}

void NetworkToolController::refreshArpTable()
{
#ifdef Q_OS_WIN
    runSystemQuery(TaskType::ArpLookup, QStringLiteral("arp"), {QStringLiteral("-a")});
#else
    runSystemQuery(TaskType::ArpLookup, QStringLiteral("ip"),
                   {QStringLiteral("neigh"), QStringLiteral("show")});
#endif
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

    const QString saveDir = m_settings.captureSaveDir.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::TempLocation)
        : m_settings.captureSaveDir;
    QDir().mkpath(saveDir);
    m_capturePath = QDir(saveDir).filePath(QStringLiteral("pointmatchguide_network_capture.pcap"));
    QFile::remove(m_capturePath);

#ifdef Q_OS_WIN
    QStringList args{QStringLiteral("-i"), request.interfaceId, QStringLiteral("-w"), m_capturePath};
    if (!request.filter.isEmpty())
        args << QStringLiteral("-f") << request.filter;
    m_captureProcess->start(QStringLiteral("dumpcap"), args);
#else
    QStringList args{QStringLiteral("-i"), request.interfaceId, QStringLiteral("-w"), m_capturePath};
    if (!request.filter.isEmpty())
        args << request.filter;
    m_captureProcess->start(QStringLiteral("tcpdump"), args);
#endif
    m_captureActive = true;
    emit taskRunningChanged(TaskType::PacketCapture, true);
    updateOverallState();
    appendLog(LogLevel::Info, QStringLiteral("正在启动抓包：%1").arg(m_capturePath));
}

void NetworkToolController::stopPacketCapture()
{
    if (m_captureProcess->state() == QProcess::NotRunning) return;
    m_captureProcess->terminate();
    QTimer::singleShot(3000, m_captureProcess.get(), [this]() {
        if (m_captureProcess->state() != QProcess::NotRunning) m_captureProcess->kill();
    });
}

void NetworkToolController::savePacketCapture(const QString &path)
{
    if (m_captureActive) {
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("请先停止抓包再保存文件"));
        return;
    }
    if (m_capturePath.isEmpty() || !QFile::exists(m_capturePath)) {
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("没有可保存的抓包文件"));
        return;
    }
    QFile source(m_capturePath);
    QSaveFile destination(path);
    bool copied = source.open(QIODevice::ReadOnly) && destination.open(QIODevice::WriteOnly);
    if (copied) copied = destination.write(source.readAll()) >= 0 && destination.commit();
    finishOperation(TaskType::PacketCapture, copied,
                    copied ? QStringLiteral("抓包文件已保存") : QStringLiteral("抓包文件保存失败"), path);
}

void NetworkToolController::startDiagnosis(const DiagnosisRequest &request)
{
    if (!validateTarget(request.target, TaskType::Diagnosis)) return;
    if (m_diagnosisActive) {
        rejectOperation(TaskType::Diagnosis, QStringLiteral("一键诊断正在执行"));
        return;
    }
    if (m_pingActive || m_tcpActive || m_queryActive) {
        rejectOperation(TaskType::Diagnosis, QStringLiteral("请等待当前检测任务结束后再执行一键诊断"));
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
        stepNic.description = QStringLiteral("%1 个有效网卡").arg(m_interfaces.size());
    }
    m_diagnosisReport.steps.append(stepNic);
}

void NetworkToolController::exportReport(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        finishOperation(TaskType::Diagnosis, false, QStringLiteral("报告导出失败"), file.errorString());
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

    // 日志
    stream << QStringLiteral("## 操作日志\n\n");
    static const char *levelNames[] = {"INFO", "SUCCESS", "WARNING", "ERROR"};
    for (const LogEntry &entry : m_reportLogs) {
        stream << QStringLiteral("- [%1] [%2] %3\n")
            .arg(entry.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                 QString::fromLatin1(levelNames[static_cast<int>(entry.level)]),
                 entry.message);
    }

    finishOperation(TaskType::Diagnosis, true, QStringLiteral("报告已导出"), path);
}

NetworkToolSettings NetworkToolController::settings() const
{
    return m_settings;
}

void NetworkToolController::setSettings(const NetworkToolSettings &settings)
{
    m_settings = settings;
    saveSettings();
}

QString NetworkToolController::hostName() const
{
#ifdef Q_OS_WIN
    return QProcessEnvironment::systemEnvironment().value(QStringLiteral("COMPUTERNAME"),
                                                          QStringLiteral("未知"));
#else
    return QProcessEnvironment::systemEnvironment().value(QStringLiteral("HOSTNAME"),
                                                          QStringLiteral("未知"));
#endif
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

void NetworkToolController::shutdown()
{
    if (m_pingProcess->state() != QProcess::NotRunning) m_pingProcess->kill();
    if (m_queryProcess->state() != QProcess::NotRunning) m_queryProcess->kill();
    if (m_captureProcess->state() != QProcess::NotRunning) m_captureProcess->kill();
    m_tcpTimer->stop();
    m_tcpSocket->abort();
    m_statusTimer->stop();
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

void NetworkToolController::appendReportLog(LogLevel level, const QString &message)
{
    const LogEntry entry{QDateTime::currentDateTime(), level, message};
    m_reportLogs.append(entry);
}

void NetworkToolController::finishOperation(TaskType task, bool success, const QString &summary,
                                            const QString &detail)
{
    if (task == TaskType::Ping) m_pingActive = false;
    if (task == TaskType::TcpProbe || task == TaskType::InterfaceProbe) m_tcpActive = false;
    if (task == TaskType::RouteAnalysis || task == TaskType::ArpLookup
        || task == TaskType::LocalPortLookup) m_queryActive = false;
    emit taskRunningChanged(task, false);
    appendLog(success ? LogLevel::Success : LogLevel::Error,
              detail.isEmpty() ? summary : QStringLiteral("%1：%2").arg(summary, detail));
    emit operationFinished({task, success, summary, detail});
    advanceDiagnosis(task, success, summary, detail);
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

void NetworkToolController::startTcpSocketProbe(const TcpProbeRequest &request, TaskType resultTask)
{
    if (m_tcpSocket->state() != QAbstractSocket::UnconnectedState) {
        rejectOperation(resultTask, QStringLiteral("已有 TCP 检测任务正在执行"));
        return;
    }
    if (!validateTarget(request.target, resultTask) || !validatePort(request.port, resultTask)) return;

    m_tcpTask = resultTask;
    if (!request.localAddress.isEmpty() && !m_tcpSocket->bind(QHostAddress(request.localAddress))) {
        finishOperation(resultTask, false, QStringLiteral("绑定指定网卡失败"), m_tcpSocket->errorString());
        return;
    }
    m_tcpActive = true;
    emit taskRunningChanged(resultTask, true);
    updateOverallState();
    appendLog(LogLevel::Info, QStringLiteral("正在检测 %1:%2…").arg(request.target).arg(request.port));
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
    emit taskRunningChanged(task, true);
    updateOverallState();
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
        finishOperation(TaskType::Ping, success,
                        success ? QStringLiteral("Ping 成功") : QStringLiteral("Ping 失败"),
                        formatPingStatistics(stats));
    } else {
        finishOperation(TaskType::Ping, success,
                        success ? QStringLiteral("Ping 完成") : QStringLiteral("Ping 失败"),
                        output.trimmed());
    }
}

void NetworkToolController::handleSystemQueryFinished(int exitCode)
{
    const QString output = QString::fromLocal8Bit(m_queryProcess->readAllStandardOutput())
        + QString::fromLocal8Bit(m_queryProcess->readAllStandardError());

    if (m_queryTask == TaskType::ArpLookup) {
        const QList<ArpEntry> entries = parseArpOutput(output);
        emit arpTableChanged(entries);
    }

    if (m_queryTask == TaskType::RouteAnalysis) {
        parseRoutes(output);
        updateDefaultGateway();
        emit interfacesChanged(m_interfaces);
        emit routesChanged(m_routes);
        finishOperation(TaskType::RouteAnalysis, exitCode == 0,
                        exitCode == 0 ? QStringLiteral("路由表读取完成") : QStringLiteral("路由表读取失败"),
                        exitCode == 0 ? QString() : output.trimmed());
        return;
    }

    QString detail = output.trimmed();
    if (m_queryTask == TaskType::LocalPortLookup && exitCode == 0) {
        const quint16 port = static_cast<quint16>(m_queryProcess->property("port").toUInt());
        const QStringList matched = filterListeningPort(detail, port);
        detail = matched.isEmpty()
            ? QStringLiteral("TCP %1 当前未发现监听进程").arg(port)
            : matched.join('\n');
    }

    finishOperation(m_queryTask, exitCode == 0,
                    exitCode == 0 ? QStringLiteral("系统信息查询完成") : QStringLiteral("系统信息查询失败"),
                    detail);
}

void NetworkToolController::parseRoutes(const QString &output)
{
    m_routes.clear();
#ifdef Q_OS_WIN
    // Windows route print 输出格式:
    // Network Destination    Netmask          Gateway       Interface     Metric
    //        0.0.0.0          0.0.0.0      192.168.1.1   192.168.1.100       25
    const QRegularExpression pattern(
        QStringLiteral(R"((\d{1,3}(?:\.\d{1,3}){3})\s+(\d{1,3}(?:\.\d{1,3}){3})\s+(\S+)\s+(\S+)\s+(\d+))"));
    auto matches = pattern.globalMatch(output);
    while (matches.hasNext()) {
        const auto match = matches.next();
        RouteInfo route;
        route.destination = match.captured(1);
        route.netmask = match.captured(2);
        route.gateway = match.captured(3);
        route.interfaceName = match.captured(4);
        route.metric = match.captured(5).toInt();
        m_routes.append(route);
    }
#else
    // Linux ip route show 输出格式:
    // default via 192.168.1.1 dev eth0 proto dhcp metric 100
    // 192.168.1.0/24 dev eth0 proto kernel scope link src 192.168.1.100
    const QRegularExpression defaultPattern(
        QStringLiteral(R"(default\s+via\s+(\S+)\s+dev\s+(\S+)(?:.*metric\s+(\d+))?)"));
    auto defaultMatch = defaultPattern.match(output);
    if (defaultMatch.hasMatch()) {
        RouteInfo route;
        route.destination = QStringLiteral("0.0.0.0");
        route.netmask = QStringLiteral("0.0.0.0");
        route.gateway = defaultMatch.captured(1);
        route.interfaceName = defaultMatch.captured(2);
        route.metric = defaultMatch.captured(3).toInt();
        m_routes.append(route);
    }

    const QRegularExpression cidrPattern(
        QStringLiteral(R"((\d{1,3}(?:\.\d{1,3}){3})/(\d+)\s+dev\s+(\S+)(?:.*via\s+(\S+))?(?:.*metric\s+(\d+))?)"));
    auto cidrMatches = cidrPattern.globalMatch(output);
    while (cidrMatches.hasNext()) {
        const auto match = cidrMatches.next();
        RouteInfo route;
        route.destination = match.captured(1);
        const int prefixLen = match.captured(2).toInt();
        // 前缀长度转子网掩码
        quint32 mask = prefixLen == 0 ? 0 : (~0u << (32 - prefixLen));
        route.netmask = QStringLiteral("%1.%2.%3.%4")
            .arg((mask >> 24) & 0xFF).arg((mask >> 16) & 0xFF)
            .arg((mask >> 8) & 0xFF).arg(mask & 0xFF);
        route.gateway = match.captured(4).isEmpty() ? QStringLiteral("On-link") : match.captured(4);
        route.interfaceName = match.captured(3);
        route.metric = match.captured(5).toInt();
        m_routes.append(route);
    }
#endif
}

void NetworkToolController::updateDefaultGateway()
{
    m_defaultGatewayIface = {};
    for (const RouteInfo &route : m_routes) {
        if (route.destination == QStringLiteral("0.0.0.0")) {
            for (NetworkInterfaceInfo &iface : m_interfaces) {
                if (iface.name == route.interfaceName || iface.id == route.interfaceName
                    || iface.ipv4Address == route.interfaceName) {
                    iface.gateway = route.gateway;
                    m_defaultGatewayIface = iface;
                    return;
                }
            }
        }
    }
}

void NetworkToolController::updateOverallState()
{
    if (m_captureActive) {
        emit stateChanged(ToolState::Capturing);
    } else if (m_pingActive || m_tcpActive || m_queryActive) {
        emit stateChanged(ToolState::Probing);
    } else {
        emit stateChanged(ToolState::Ready);
    }
}

void NetworkToolController::advanceDiagnosis(TaskType task, bool success,
                                             const QString &summary, const QString &detail)
{
    if (!m_diagnosisActive || task != m_diagnosisExpectedTask) return;

    DiagnosisStep step;
    step.passed = success;
    step.description = detail.isEmpty() ? summary : detail;
    if (task == TaskType::RouteAnalysis) {
        step.name = QStringLiteral("路由");
        const RouteAnalysisResult route = analyzeTargetRoute(m_diagnosisRequest.target);
        step.passed = route.valid;
        step.description = formatRouteAnalysis(route);
        if (!route.valid) step.suggestion = QStringLiteral("请检查本机路由配置和默认网关。");
        m_diagnosisReport.steps.append(step);
        m_diagnosisExpectedTask = TaskType::Ping;
        startPing({m_diagnosisRequest.target, m_diagnosisRequest.pingCount,
                   m_diagnosisRequest.pingTimeoutMs, QString()});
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
        if (!success) step.suggestion = QStringLiteral("请检查同网段邻居发现和网卡配置。");
        m_diagnosisReport.steps.append(step);
        m_diagnosisExpectedTask = TaskType::TcpProbe;
        const quint16 port = m_diagnosisRequest.scenario == Scenario::Iec61850 ? 102 : 2404;
        startTcpProbe({m_diagnosisRequest.target, port, m_settings.tcpTimeoutMs, QString()});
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
            : QStringLiteral("基础网络诊断发现异常，请按建议逐项排查。");
        m_diagnosisActive = false;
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
}

} // namespace NetworkTool
