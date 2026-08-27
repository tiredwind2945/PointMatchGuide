#include "networktoolcontroller.h"
#include "core/networktool/networktoolvalidation.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTextStream>
#include <QTimer>

namespace NetworkTool {

NetworkToolController::NetworkToolController(QObject *parent)
    : QObject(parent)
    , m_pingProcess(std::make_unique<QProcess>())
    , m_queryProcess(std::make_unique<QProcess>())
    , m_captureProcess(std::make_unique<QProcess>())
    , m_tcpSocket(std::make_unique<QTcpSocket>())
    , m_tcpTimer(std::make_unique<QTimer>())
{
    qRegisterMetaType<OperationResult>();
    qRegisterMetaType<LogEntry>();
    qRegisterMetaType<ToolState>();
    m_tcpTimer->setSingleShot(true);

    connect(m_pingProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        const QString output = QString::fromLocal8Bit(m_pingProcess->readAllStandardOutput())
            + QString::fromLocal8Bit(m_pingProcess->readAllStandardError());
        const bool success = status == QProcess::NormalExit && exitCode == 0;
        finishOperation(TaskType::Ping, success,
                        success ? QStringLiteral("Ping 成功") : QStringLiteral("Ping 失败"), output.trimmed());
    });
    connect(m_pingProcess.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishOperation(TaskType::Ping, false, QStringLiteral("无法启动系统 Ping 工具"));
    });
    connect(m_queryProcess.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus) { handleSystemQueryFinished(exitCode); });
    connect(m_tcpSocket.get(), &QTcpSocket::connected, this, [this]() {
        m_tcpTimer->stop();
        const QString detail = QStringLiteral("%1:%2 已建立 TCP 连接")
            .arg(m_tcpSocket->peerName()).arg(m_tcpSocket->peerPort());
        m_tcpSocket->disconnectFromHost();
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
}

void NetworkToolController::refreshNetworkInformation()
{
    QList<NetworkInterfaceInfo> results;
    for (const QNetworkInterface &item : QNetworkInterface::allInterfaces()) {
        if (!(item.flags() & QNetworkInterface::IsUp) || (item.flags() & QNetworkInterface::IsLoopBack)) continue;
        for (const QNetworkAddressEntry &address : item.addressEntries()) {
            if (address.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;
            NetworkInterfaceInfo info;
            info.id = item.name();
            info.name = item.humanReadableName();
            info.description = item.name();
            info.ipv4Address = address.ip().toString();
            info.netmask = address.netmask().toString();
            info.macAddress = item.hardwareAddress();
            info.state = QStringLiteral("已启用");
            info.interfaceIndex = item.index();
            results.append(info);
        }
    }
    emit interfacesChanged(results);
    appendLog(LogLevel::Success, QStringLiteral("已刷新 %1 个有效 IPv4 网卡地址。").arg(results.size()));
    emit stateChanged(ToolState::Ready);
}

void NetworkToolController::startPing(const PingRequest &request)
{
    if (!validateTarget(request.target, TaskType::Ping) || m_pingProcess->state() != QProcess::NotRunning) return;
    QStringList arguments;
#ifdef Q_OS_WIN
    arguments << QStringLiteral("-n") << QString::number(request.count)
              << QStringLiteral("-w") << QString::number(request.timeoutMs);
    if (!request.localAddress.isEmpty()) arguments << QStringLiteral("-S") << request.localAddress;
#else
    arguments << QStringLiteral("-c") << QString::number(request.count)
              << QStringLiteral("-W") << QString::number(qMax(1, (request.timeoutMs + 999) / 1000));
    if (!request.localAddress.isEmpty()) arguments << QStringLiteral("-I") << request.localAddress;
#endif
    arguments << request.target.trimmed();
    emit stateChanged(ToolState::Probing);
    appendLog(LogLevel::Info, QStringLiteral("正在 Ping %1（%2 次）…").arg(request.target).arg(request.count));
    m_pingProcess->start(QStringLiteral("ping"), arguments);
}

void NetworkToolController::startTcpProbe(const TcpProbeRequest &request)
{ startTcpSocketProbe(request, TaskType::TcpProbe); }

void NetworkToolController::startQuickIec104Probe(const QString &target)
{ TcpProbeRequest request{target, 2404, 3000, QString()}; startTcpSocketProbe(request, TaskType::TcpProbe); }

void NetworkToolController::startQuickIec61850Probe(const QString &target)
{ TcpProbeRequest request{target, 102, 3000, QString()}; startTcpSocketProbe(request, TaskType::TcpProbe); }

void NetworkToolController::queryLocalPort(const PortLookupRequest &request)
{
    m_queryTask = TaskType::LocalPortLookup;
    m_queryProcess->setProperty("port", request.port);
#ifdef Q_OS_WIN
    runSystemQuery(m_queryTask, QStringLiteral("netstat"), {QStringLiteral("-ano"), QStringLiteral("-p"), QStringLiteral("tcp")});
#else
    runSystemQuery(m_queryTask, QStringLiteral("ss"), {QStringLiteral("-ltnp")});
#endif
    appendLog(LogLevel::Info, QStringLiteral("正在查询本机 TCP %1 端口占用…").arg(request.port));
}

void NetworkToolController::startInterfaceProbe(const InterfaceProbeRequest &request)
{
    if (request.type == InterfaceProbeType::Ping) {
        startPing({request.target, 4, 1000, request.localAddress});
    } else {
        startTcpSocketProbe({request.target, request.port, 3000, request.localAddress}, TaskType::InterfaceProbe);
    }
}

void NetworkToolController::refreshArpTable()
{
#ifdef Q_OS_WIN
    runSystemQuery(TaskType::ArpLookup, QStringLiteral("arp"), {QStringLiteral("-a")});
#else
    runSystemQuery(TaskType::ArpLookup, QStringLiteral("ip"), {QStringLiteral("neigh"), QStringLiteral("show")});
#endif
}

void NetworkToolController::startPacketCapture(const PacketCaptureRequest &request)
{
    if (request.interfaceId.isEmpty()) { finishOperation(TaskType::PacketCapture, false, QStringLiteral("请选择网卡")); return; }
    if (m_captureProcess->state() != QProcess::NotRunning) return;
    m_capturePath = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                        .filePath(QStringLiteral("pointmatchguide_network_capture.pcap"));
    QFile::remove(m_capturePath);
#ifdef Q_OS_WIN
    QStringList args{QStringLiteral("-i"), request.interfaceId, QStringLiteral("-w"), m_capturePath};
    if (!request.filter.isEmpty()) args << QStringLiteral("-f") << request.filter;
    m_captureProcess->start(QStringLiteral("dumpcap"), args);
#else
    QStringList args{QStringLiteral("-i"), request.interfaceId, QStringLiteral("-w"), m_capturePath};
    if (!request.filter.isEmpty()) args << request.filter;
    m_captureProcess->start(QStringLiteral("tcpdump"), args);
#endif
    if (!m_captureProcess->waitForStarted(100)) {
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("无法启动抓包工具"),
                        QStringLiteral("Windows 请安装 Wireshark/dumpcap；Linux 请安装 tcpdump 并授予权限。"));
        return;
    }
    emit stateChanged(ToolState::Capturing);
    appendLog(LogLevel::Info, QStringLiteral("抓包已开始：%1").arg(m_capturePath));
}

void NetworkToolController::stopPacketCapture()
{
    if (m_captureProcess->state() == QProcess::NotRunning) return;
    m_captureProcess->terminate();
    finishOperation(TaskType::PacketCapture, true, QStringLiteral("抓包已停止"), m_capturePath);
}

void NetworkToolController::savePacketCapture(const QString &path)
{
    if (m_capturePath.isEmpty() || !QFile::exists(m_capturePath)) {
        finishOperation(TaskType::PacketCapture, false, QStringLiteral("没有可保存的抓包文件")); return;
    }
    QFile::remove(path);
    const bool copied = QFile::copy(m_capturePath, path);
    finishOperation(TaskType::PacketCapture, copied,
                    copied ? QStringLiteral("抓包文件已保存") : QStringLiteral("抓包文件保存失败"), path);
}

void NetworkToolController::startDiagnosis(const DiagnosisRequest &request)
{
    appendLog(LogLevel::Info, QStringLiteral("开始 %1 基础网络诊断。")
        .arg(request.scenario == Scenario::Iec61850 ? QStringLiteral("IEC 61850") : QStringLiteral("IEC 104")));
    refreshNetworkInformation();
    startPing({request.target, request.pingCount, request.pingTimeoutMs, QString()});
    startTcpProbe({request.target, request.scenario == Scenario::Iec61850 ? quint16(102) : quint16(2404), 3000, QString()});
    refreshArpTable();
}

void NetworkToolController::exportReport(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        finishOperation(TaskType::Diagnosis, false, QStringLiteral("报告导出失败"), file.errorString()); return;
    }
    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    stream << "# 网络排障报告\n\n";
    for (const LogEntry &entry : m_reportLogs)
        stream << '[' << entry.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) << "] " << entry.message << '\n';
    finishOperation(TaskType::Diagnosis, true, QStringLiteral("报告已导出"), path);
}

void NetworkToolController::shutdown()
{
    if (m_pingProcess->state() != QProcess::NotRunning) m_pingProcess->kill();
    if (m_queryProcess->state() != QProcess::NotRunning) m_queryProcess->kill();
    if (m_captureProcess->state() != QProcess::NotRunning) m_captureProcess->kill();
    m_tcpTimer->stop();
    m_tcpSocket->abort();
}

void NetworkToolController::appendLog(LogLevel level, const QString &message)
{
    const LogEntry entry{QDateTime::currentDateTime(), level, message};
    m_reportLogs.append(entry);
    emit logAdded(entry);
}

void NetworkToolController::finishOperation(TaskType task, bool success, const QString &summary, const QString &detail)
{
    appendLog(success ? LogLevel::Success : LogLevel::Error,
              detail.isEmpty() ? summary : QStringLiteral("%1：%2").arg(summary, detail));
    emit operationFinished({task, success, summary, detail});
    emit stateChanged(success ? ToolState::Ready : ToolState::Error);
}

bool NetworkToolController::validateTarget(const QString &target, TaskType task)
{
    if (isValidTarget(target)) return true;
    finishOperation(task, false, QStringLiteral("请输入有效的 IPv4 地址或域名"));
    return false;
}

void NetworkToolController::startTcpSocketProbe(const TcpProbeRequest &request, TaskType resultTask)
{
    if (!validateTarget(request.target, resultTask) || m_tcpSocket->state() != QAbstractSocket::UnconnectedState) return;
    m_tcpTask = resultTask;
    if (!request.localAddress.isEmpty() && !m_tcpSocket->bind(QHostAddress(request.localAddress))) {
        finishOperation(resultTask, false, QStringLiteral("绑定指定网卡失败"), m_tcpSocket->errorString()); return;
    }
    emit stateChanged(ToolState::Probing);
    appendLog(LogLevel::Info, QStringLiteral("正在检测 %1:%2…").arg(request.target).arg(request.port));
    m_tcpTimer->start(request.timeoutMs);
    m_tcpSocket->connectToHost(request.target.trimmed(), request.port);
}

void NetworkToolController::runSystemQuery(TaskType task, const QString &program, const QStringList &arguments)
{
    if (m_queryProcess->state() != QProcess::NotRunning) {
        finishOperation(task, false, QStringLiteral("已有系统信息查询正在执行")); return;
    }
    m_queryTask = task;
    emit stateChanged(ToolState::Probing);
    m_queryProcess->start(program, arguments);
}

void NetworkToolController::handleSystemQueryFinished(int exitCode)
{
    const QString output = QString::fromLocal8Bit(m_queryProcess->readAllStandardOutput())
        + QString::fromLocal8Bit(m_queryProcess->readAllStandardError());
    if (m_queryTask == TaskType::ArpLookup) {
        QList<ArpEntry> entries;
        const QRegularExpression pattern(QStringLiteral(R"((\d{1,3}(?:\.\d{1,3}){3})\s+([0-9A-Fa-f:-]{11,17})\s+(\S+))"));
        auto matches = pattern.globalMatch(output);
        while (matches.hasNext()) { const auto match = matches.next(); entries.append({match.captured(1), match.captured(2), match.captured(3)}); }
        emit arpTableChanged(entries);
    }
    QString detail = output.trimmed();
    if (m_queryTask == TaskType::LocalPortLookup && exitCode == 0) {
        const quint16 port = static_cast<quint16>(m_queryProcess->property("port").toUInt());
        const QStringList lines = detail.split('\n');
        QStringList matched;
        const QRegularExpression portPattern(QStringLiteral(R"((?:\]|:)%1\s)").arg(port));
        for (const QString &line : lines) if (portPattern.match(line).hasMatch()) matched << line.trimmed();
        detail = matched.isEmpty() ? QStringLiteral("TCP %1 当前未发现监听进程").arg(port) : matched.join('\n');
    }
    finishOperation(m_queryTask, exitCode == 0,
                    exitCode == 0 ? QStringLiteral("系统信息查询完成") : QStringLiteral("系统信息查询失败"), detail);
}

} // namespace NetworkTool
