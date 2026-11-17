#include "qmlnetworkoperation.h"
#include "platform/privilege/privilegedprocesslauncher.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include "platform/timesync/continuoussntprunner.h"
#include "networkinterfacerebuild.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QUuid>

QmlNetworkOperation::QmlNetworkOperation(QObject *parent, Launcher launcher)
    : QObject(parent), m_launcher(std::move(launcher)) {}
QmlNetworkOperation::~QmlNetworkOperation()
{
    stopTimeSync();
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->closeWriteChannel();
        m_process->waitForFinished(-1); // Never kill an in-flight system network transaction.
    }
    if (m_receiver >= 0) PrivilegedSocketTransfer::closeReceiver(m_receiver, m_socketPath);
}
void QmlNetworkOperation::stopTimeSync()
{
    if (!m_process || !m_continuous) return;
    m_stopping = true;
    m_process->write("stop\n"); m_process->closeWriteChannel();
    m_process->waitForFinished(5000);
    if (m_process->state() != QProcess::NotRunning) {
        emit timeSyncStatus(QStringLiteral("正在等待持续对时助手退出"));
        return;
    }
    m_continuous = false; m_stopping = false;
    emit timeSyncStatus(QStringLiteral("持续对时已停止"));
}
void QmlNetworkOperation::updateTimeSync(const ManagedNetworkFeedback &feedback)
{
    if (feedback.timeSync.isEmpty()) return;
    const auto sync = feedback.timeSync;
    emit timeSyncStatus(sync.value("success").toBool()
        ? QStringLiteral("对时成功 · 偏差 %1 ms · 时延 %2 ms").arg(sync.value("offsetMs").toDouble()).arg(sync.value("delayMs").toDouble())
        : QStringLiteral("对时失败：") + sync.value("error").toString());
}
void QmlNetworkOperation::complete(bool ok, const QString &message, const ManagedNetworkFeedback &feedback)
{
    if (!m_busy) return;
    qintptr socket = -1;
    QString detail = message;
    if (ok && m_combinedProtocol && (m_pending104 || m_pendingSync || m_protocolError)) {
        ok = false; detail = QStringLiteral("网络权限助手未完成所需阶段。");
    }
    if (m_receiver >= 0) {
        if (ok) {
            socket = PrivilegedSocketTransfer::receiveSocket(m_receiver, m_socketPath, &detail);
            ok = socket >= 0;
        } else PrivilegedSocketTransfer::closeReceiver(m_receiver, m_socketPath);
        m_receiver = -1;
    }
    if (!ok && m_continuous) stopTimeSync();
    updateTimeSync(feedback);
    if (!feedback.confirmations.isEmpty()) detail += QStringLiteral("\n存在其他网卡上的非托管地址；未授权迁移，请检查系统网络配置。");
    if (!feedback.warnings.isEmpty()) detail += '\n' + feedback.warnings.join('\n');
    m_busy = false;
    m_combinedProtocol = false;
    m_request.reset();
    emit finished(ok, socket, detail);
}
void QmlNetworkOperation::start(const ReceiverNetworkPlan &plan, const Iec61850TimeSyncConfig &sync,
                                quint16 port, bool restore)
{
    if (m_busy) return;
    const QString error = restore ? QString() : ReceiverNetworkPlanPolicy::validate(plan);
    if (!error.isEmpty()) { emit finished(false, -1, error); return; }
    stopTimeSync();
    if (m_process && m_process->state() != QProcess::NotRunning) {
        emit finished(false, -1, QStringLiteral("上次网络助手尚未退出，请稍后重试。"));
        return;
    }
    m_stopping = false;
    m_busy = true; m_output.clear(); m_error.clear();
    QJsonObject request{{"restore", restore}, {"plan", ReceiverNetworkPlanPolicy::encode(plan)},
                        {"timeSync", Iec61850TimeSyncConfigPolicy::encode(sync)},
                        {"rollbackOnPostApplyFailure", true}};
    if (!restore && port < 1024) {
        m_socketPath = QDir::tempPath() + "/pmg-qml-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QString error;
        m_receiver = PrivilegedSocketTransfer::createReceiver(m_socketPath, &error);
        if (m_receiver < 0) { complete(false, error); return; }
        request.insert("socket", m_socketPath); request.insert("port", port);
    }
    launchRequest(request, restore, false);
}
void QmlNetworkOperation::startStatic104(const NetworkStaticConfiguration::Settings &settings)
{
    if (m_busy) return;
    const auto error = NetworkStaticConfiguration::validate(settings);
    if (!error.isEmpty()) { emit finished(false, -1, error); return; }
    if (m_process && m_process->state() != QProcess::NotRunning) {
        emit finished(false, -1, QStringLiteral("上次网络助手尚未退出，请稍后重试。"));
        return;
    }
    m_busy = true; m_output.clear(); m_error.clear();
    launchRequest({{"static104", NetworkStaticConfiguration::encode(settings)}}, false, true);
}
void QmlNetworkOperation::startStatic104Batch(const QVector<NetworkStaticConfiguration::Settings> &settings)
{
    if (m_busy) return;
    QVector<NetworkInterfaceRebuild::Target> targets;
    const auto error = NetworkInterfaceRebuild::targetsForStatic104(settings, &targets);
    if (!error.isEmpty()) { emit finished(false, -1, error); return; }
    if (m_process && m_process->state() != QProcess::NotRunning) {
        emit finished(false, -1, QStringLiteral("上次网络助手尚未退出，请稍后重试。"));
        return;
    }
    QJsonArray rows;
    for (const auto &item : settings) rows.append(NetworkStaticConfiguration::encode(item));
    m_busy = true; m_output.clear(); m_error.clear();
    launchRequest({{"static104Batch", rows}}, false, true);
}
void QmlNetworkOperation::startCombined(const QVector<NetworkStaticConfiguration::Settings> &settings,
                                        const ReceiverNetworkPlan &plan, const Iec61850TimeSyncConfig &sync,
                                        const Iec61850TimeSyncConfig &independentSync, quint16 port)
{
    if (m_busy) return;
    QVector<NetworkInterfaceRebuild::Target> targets;
    const auto error = settings.isEmpty() ? QString() : NetworkInterfaceRebuild::targetsForStatic104(settings, &targets);
    const auto planError = ReceiverNetworkPlanPolicy::validate(plan);
    const auto syncError = Iec61850TimeSyncConfigPolicy::validateInput(independentSync, true, {});
    if (!error.isEmpty() || !planError.isEmpty() || !syncError.isEmpty() || (sync.enabled && independentSync.enabled)
        || (settings.isEmpty() && !independentSync.enabled)) {
        emit finished(false, -1, !error.isEmpty() ? error : !planError.isEmpty() ? planError
            : !syncError.isEmpty() ? syncError : QStringLiteral("不能同时使用两组对时配置。"));
        return;
    }
    stopTimeSync();
    if (m_process && m_process->state() != QProcess::NotRunning) {
        emit finished(false, -1, QStringLiteral("上次网络助手尚未退出，请稍后重试。")); return;
    }
    QJsonArray rows;
    for (const auto &item : settings) rows.append(NetworkStaticConfiguration::encode(item));
    m_stopping = false; m_busy = true; m_output.clear(); m_error.clear();
    m_combinedProtocol = true; m_pending104 = !settings.isEmpty(); m_pendingSync = independentSync.enabled; m_protocolError = false;
    QJsonObject request{{"static104Batch", rows}, {"combined", true}, {"restore", false},
                        {"plan", ReceiverNetworkPlanPolicy::encode(plan)},
                        {"timeSync", Iec61850TimeSyncConfigPolicy::encode(sync)},
                        {"independentTimeSync", Iec61850TimeSyncConfigPolicy::encode(independentSync)},
                        {"rollbackOnPostApplyFailure", true}};
    if (port < 1024) {
        m_socketPath = QDir::tempPath() + "/pmg-qml-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QString socketError;
        m_receiver = PrivilegedSocketTransfer::createReceiver(m_socketPath, &socketError);
        if (m_receiver < 0) { complete(false, socketError); return; }
        request.insert("socket", m_socketPath); request.insert("port", port);
    }
    launchRequest(request, false, false);
}
void QmlNetworkOperation::continueCombined(bool proceed)
{
    if (m_busy && m_process && m_process->state() == QProcess::Running)
        m_process->write(proceed ? "continue\n" : "cancel\n");
}
void QmlNetworkOperation::startCombined104(const QVector<NetworkStaticConfiguration::Settings> &settings,
                                           const Iec61850TimeSyncConfig &sync)
{
    if (m_busy) return;
    QVector<NetworkInterfaceRebuild::Target> targets;
    const auto error = NetworkInterfaceRebuild::targetsForStatic104(settings, &targets);
    const auto syncError = Iec61850TimeSyncConfigPolicy::validateInput(sync, true, {});
    if (!error.isEmpty() || !sync.enabled || !syncError.isEmpty()) {
        emit finished(false, -1, !error.isEmpty() ? error : !syncError.isEmpty() ? syncError : QStringLiteral("未启用 SNTP 对时。")); return;
    }
    stopTimeSync();
    if (m_process && m_process->state() != QProcess::NotRunning) {
        emit finished(false, -1, QStringLiteral("上次网络助手尚未退出，请稍后重试。")); return;
    }
    QJsonArray rows;
    for (const auto &item : settings) rows.append(NetworkStaticConfiguration::encode(item));
    m_stopping = false; m_busy = true; m_output.clear(); m_error.clear();
    m_combinedProtocol = true; m_pending104 = true; m_pendingSync = true; m_protocolError = false;
    launchRequest({{"static104Batch", rows}, {"combined104Only", true},
                   {"standaloneTimeSync", Iec61850TimeSyncConfigPolicy::encode(sync)}}, false, true);
}
void QmlNetworkOperation::startTimeSync(const Iec61850TimeSyncConfig &sync)
{
    if (m_busy) return;
    const auto error = Iec61850TimeSyncConfigPolicy::validateInput(sync, true, {});
    if (!sync.enabled || !error.isEmpty()) {
        emit finished(false, -1, error.isEmpty() ? QStringLiteral("未启用 SNTP 对时。") : error);
        return;
    }
    if (m_process && m_process->state() != QProcess::NotRunning) {
        emit finished(false, -1, QStringLiteral("上次对时助手尚未退出，请稍后重试。"));
        return;
    }
    m_stopping = false;
    m_busy = true; m_output.clear(); m_error.clear();
    launchRequest({{"standaloneTimeSync", Iec61850TimeSyncConfigPolicy::encode(sync)}}, false, false);
}
void QmlNetworkOperation::launchRequest(const QJsonObject &request, bool restore, bool static104)
{
    m_request = std::make_unique<QTemporaryFile>();
    if (!m_request->open()) { complete(false, QStringLiteral("无法创建网络请求文件。")); return; }
    const auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    if (m_request->write(bytes) != bytes.size() || !m_request->flush()) { complete(false, QStringLiteral("网络请求写入失败。")); return; }
    m_process = std::make_unique<QProcess>();
    auto *process = m_process.get();
    connect(process, &QProcess::readyReadStandardError, this, [this] {
        m_error += m_process->readAllStandardError(); m_error = m_error.right(65536);
    });
    connect(process, &QProcess::readyReadStandardOutput, this, [this] {
        m_output += m_process->readAllStandardOutput();
        while (m_output.contains('\n')) {
            const int end = m_output.indexOf('\n'); const auto line = m_output.left(end); m_output.remove(0, end + 1);
            const auto object = QJsonDocument::fromJson(line).object();
            if (m_busy && m_combinedProtocol && object.value("event").toString() == "combinedStage") {
                const auto stage = object.value("stage").toString();
                if (stage == "104" && m_pending104) m_pending104 = false;
                else if (stage == "timesync" && !m_pending104 && m_pendingSync) m_pendingSync = false;
                else { m_protocolError = true; continueCombined(false); continue; }
                emit combinedStageCompleted(stage);
                continue;
            }
            QString event; ManagedNetworkFeedback feedback;
            if (!ContinuousSntpRunner::decodeEvent(line, &event, &feedback)) continue;
            if (event == "ready" && m_busy) { m_continuous = true; complete(true, QStringLiteral("网络已就绪"), feedback); }
            else updateTimeSync(feedback);
        }
        if (m_output.size() > 1024 * 1024) m_output = m_output.right(1024 * 1024);
    });
    connect(process, &QProcess::finished, this, [this, restore, static104](int code, QProcess::ExitStatus status) {
        if (m_continuous) {
            m_continuous = false;
            if (!m_stopping) emit timeSyncStatus(QStringLiteral("持续对时助手已退出，请重新启动服务"));
            emit timeSyncStopped();
            return;
        }
        m_output += m_process->readAllStandardOutput(); m_error += m_process->readAllStandardError();
        const bool ok = code == 0 && status == QProcess::NormalExit;
        complete(ok, ok ? (static104 ? QStringLiteral("104 静态网络配置已应用") : restore ? QStringLiteral("临时网络配置已清理并回读验证") : QStringLiteral("网络已应用并回读验证"))
                 : QString::fromUtf8(m_error).trimmed().isEmpty()
                 ? (restore ? QStringLiteral("网络清理失败或管理员认证取消") : QStringLiteral("网络应用失败或管理员认证取消")) : QString::fromUtf8(m_error).right(8192),
                 ManagedNetworkFeedback::fromJson(QJsonDocument::fromJson(m_output).object()));
    });
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) complete(false, QStringLiteral("无法启动网络权限助手。"));
    });
    if (m_launcher) { m_launcher(process, m_request->fileName()); return; }
    const QString app = QCoreApplication::applicationFilePath();
    if (PrivilegedProcessLauncher::hasElevatedPrivileges()) process->start(app, {"--apply-receiver-network", m_request->fileName()});
    else process->start("pkexec", PrivilegedProcessLauncher::buildPkexecArguments(app, "--apply-receiver-network", m_request->fileName()));
}
