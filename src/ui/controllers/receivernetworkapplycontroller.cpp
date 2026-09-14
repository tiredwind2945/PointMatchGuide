#include "receivernetworkapplycontroller.h"
#include "platform/timesync/continuoussntprunner.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include "platform/timesync/iec61850timesyncservice.h"
#include "platform/privilege/privilegedprocesslauncher.h"
#include "platform/network/common/managednetworktransaction.h"
#include "logging/logcategories.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUuid>
#include <QTimer>
#include <QNetworkInterface>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {
QString displayCard(const QString &name)
{
    for (const auto &card : QNetworkInterface::allInterfaces())
        if (card.name().compare(name, Qt::CaseInsensitive) == 0) return card.humanReadableName();
    return name;
}

/// 把提权助手返回的有界 SNTP 诊断写入独立通信日志，供现场直接对比报文。
void writeTimeSyncTrace(const QJsonObject &timeSync)
{
    const QJsonArray trace = timeSync.value(QStringLiteral("trace")).toArray();
    for (const auto &value : trace) {
        const QJsonObject event = value.toObject();
        const QString line = QStringLiteral(
            "%1 #%2 %3 local=%4:%5 remote=%6:%7 len=%8 VN=%9 Mode=%10 "
            "Stratum=%11 result=%12 detail=%13 hex=%14")
            .arg(event.value(QStringLiteral("timestampUtc")).toString())
            .arg(event.value(QStringLiteral("sequence")).toInt())
            .arg(event.value(QStringLiteral("direction")).toString())
            .arg(event.value(QStringLiteral("localAddress")).toString())
            .arg(event.value(QStringLiteral("localPort")).toInt())
            .arg(event.value(QStringLiteral("remoteAddress")).toString())
            .arg(event.value(QStringLiteral("remotePort")).toInt())
            .arg(event.value(QStringLiteral("datagramSize")).toInt())
            .arg(event.value(QStringLiteral("version")).toInt())
            .arg(event.value(QStringLiteral("mode")).toInt())
            .arg(event.value(QStringLiteral("stratum")).toInt())
            .arg(event.value(QStringLiteral("disposition")).toString())
            .arg(event.value(QStringLiteral("detail")).toString())
            .arg(event.value(QStringLiteral("capturedHex")).toString());
        qCInfo(PointMatchGuide::Logging::ntpPacketCategory).noquote() << line;
    }
    const int omitted = timeSync.value(QStringLiteral("omittedTraceEvents")).toInt();
    if (omitted > 0) {
        qCWarning(PointMatchGuide::Logging::ntpPacketCategory).noquote()
            << QStringLiteral("SNTP 诊断达到上限，省略 %1 条事件").arg(omitted);
    }
    const QString diagnosis =
        Iec61850TimeSyncService::noResponseDiagnosis(timeSync);
    if (!diagnosis.isEmpty()) {
        qCWarning(PointMatchGuide::Logging::ntpPacketCategory).noquote()
            << QStringLiteral("DIAG code=NO_RESPONSE_AFTER_TX %1").arg(diagnosis);
    }
    qCInfo(PointMatchGuide::Logging::ntpPacketCategory).noquote()
        << QStringLiteral("RESULT leg=%1 server=%2 local=%3 success=%4 offsetMs=%5 delayMs=%6 error=%7")
               .arg(timeSync.value(QStringLiteral("networkLeg")).toString(QStringLiteral("A")),
                    timeSync.value(QStringLiteral("server")).toString(),
                    timeSync.value(QStringLiteral("localAddress")).toString(),
                    timeSync.value(QStringLiteral("success")).toBool()
                        ? QStringLiteral("true") : QStringLiteral("false"))
               .arg(qRound64(timeSync.value(QStringLiteral("offsetMs")).toDouble()))
               .arg(qRound64(timeSync.value(QStringLiteral("delayMs")).toDouble()))
               .arg(timeSync.value(QStringLiteral("error")).toString());
}
}

ReceiverNetworkApplyController::ReceiverNetworkApplyController(QWidget *window)
    : QObject(window), m_window(window)
{
}

ReceiverNetworkApplyController::~ReceiverNetworkApplyController()
{
    stopContinuousHelper();
    if (m_receiver >= 0)
        PrivilegedSocketTransfer::closeReceiver(m_receiver, m_socketPath);
}

void ReceiverNetworkApplyController::apply(
    const ReceiverNetworkPlan &plan, const Iec61850TimeSyncConfig &timeSync,
    quint16 port, bool reservePort, bool restoreOnly, Completion completion,
    const QString &context, bool rollbackOnPostApplyFailure, const QString &dhcpInterface)
{
    applyRequest(plan, timeSync, port, reservePort, restoreOnly,
                 std::move(completion), context, true,
                 rollbackOnPostApplyFailure, dhcpInterface);
}

void ReceiverNetworkApplyController::applyRequest(
    const ReceiverNetworkPlan &plan, const Iec61850TimeSyncConfig &timeSync,
    quint16 port, bool reservePort, bool restoreOnly, Completion completion,
    const QString &context, bool allowPreview, bool rollbackOnPostApplyFailure, const QString &dhcpInterface)
{
    if (m_busy) {
        if (completion)
            completion(false, -1, QStringLiteral("网络操作正在执行。"));
        return;
    }
#if !defined(Q_OS_LINUX) && !defined(Q_OS_WIN)
    Q_UNUSED(plan);
    Q_UNUSED(timeSync);
    Q_UNUSED(port);
    Q_UNUSED(reservePort);
    Q_UNUSED(restoreOnly);
    Q_UNUSED(context);
    Q_UNUSED(allowPreview);
    if (completion)
        completion(false, -1, QStringLiteral("接收方网络应用和恢复仅支持 Windows/Linux。"));
    return;
#else
    const QString error = restoreOnly ? QString() : ReceiverNetworkPlanPolicy::validate(plan);
    if (!error.isEmpty()) {
        if (completion)
            completion(false, -1, error);
        return;
    }
    m_busy = true;
    m_completion = std::move(completion);
    const bool confirm = allowPreview && m_confirmation.required(plan, port, context, restoreOnly);
    // 任何取消/执行失败都要求下次重新确认；只有完整应用成功才恢复此快照。
    m_confirmation.clear();
    const QString message = !dhcpInterface.isEmpty()
        ? QStringLiteral("确定恢复网卡“%1”的 DHCP 吗？\n\n先清理本工具管理的临时地址和路由（包括 A/B 网），再将所选网卡的 IPv4 地址改为自动获取；DNS 设置保留。\n静态连接可能中断，请先停止通信服务。").arg(dhcpInterface)
        : restoreOnly
        ? QStringLiteral("恢复本工具管理的地址、路由及网卡收发状态，不删除原有配置。\n请确认 61850 服务已停止。")
        : ReceiverNetworkPlanPolicy::preview(plan);
    if ((confirm || !dhcpInterface.isEmpty()) && QMessageBox::question(m_window,
            dhcpInterface.isEmpty() ? QStringLiteral("应用接收方网络") : QStringLiteral("恢复 DHCP"), message,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        finish(false, dhcpInterface.isEmpty() ? QStringLiteral("已保存，未应用：用户取消操作。")
                                            : QStringLiteral("已取消恢复 DHCP，未修改网卡。"));
        return;
    }
    // 只有新方案已通过校验且用户确认执行，才结束旧的持续校时；取消或非法输入
    // 不应破坏当前已经工作的对时会话。
    stopContinuousHelper();
    QJsonObject request{{"restore", restoreOnly}, {"dhcpInterface", dhcpInterface},
                        {"plan", ReceiverNetworkPlanPolicy::encode(plan)},
                        {"rollbackOnPostApplyFailure", rollbackOnPostApplyFailure},
                        {"timeSync", Iec61850TimeSyncConfigPolicy::encode(
                            restoreOnly ? Iec61850TimeSyncConfig{} : timeSync)}};
#ifdef Q_OS_LINUX
    if (!restoreOnly && reservePort && port < 1024) {
        m_socketPath = QDir::tempPath() + "/pmg_receiver_socket_" + QUuid::createUuid().toString(QUuid::Id128);
        QString socketError;
        m_receiver = PrivilegedSocketTransfer::createReceiver(m_socketPath, &socketError);
        if (m_receiver < 0) {
            finish(false, socketError);
            return;
        }
        request.insert("socket", m_socketPath);
        request.insert("port", port);
    }
#else
    Q_UNUSED(port);
    Q_UNUSED(reservePort); // Windows 102 端口无需特权句柄交接，由 Server 正常绑定。
#endif
    m_requestFile = std::make_unique<QTemporaryFile>(QDir::tempPath() + "/pmg_receiver_network_XXXXXX.json");
    if (!m_requestFile->open()) {
        finish(false, QStringLiteral("无法创建网络请求文件。"));
        return;
    }
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact);
    if (m_requestFile->write(data) != data.size() || !m_requestFile->flush()) {
        finish(false, QStringLiteral("无法写入网络请求文件。"));
        return;
    }
    m_requestFile->close();
    m_progress = std::make_unique<QProgressDialog>(
        !dhcpInterface.isEmpty()
            ? QStringLiteral("正在清理临时网络配置并恢复 DHCP，请等待……")
            : timeSync.enabled && !restoreOnly
            ? QStringLiteral("正在应用网络并执行 SNTP 对时，请等待……")
            : QStringLiteral("正在检查并应用网络，请等待……"),
        QString(), 0, 0, m_window);
    m_progress->setCancelButton(nullptr);
    m_progress->setWindowModality(Qt::ApplicationModal);
    m_progress->setMinimumDuration(0);
    m_progress->show();
    if (timeSync.enabled && !restoreOnly)
        emit timeSyncStatusChanged(QStringLiteral("对时中……"), false);
    emit stateChanged(QStringLiteral("应用中：正在申请权限或检查网络"));
    m_process = std::make_unique<QProcess>();
    m_processOutput.clear();
    m_processError.clear();
    m_continuousHelperReady = false;
    QProcess *process = m_process.get();
    connect(process, &QProcess::readyReadStandardOutput, this,
        [this, process, restoreOnly, plan, port, context] {
            if (process != m_process.get())
                return;
            m_processOutput.append(process->readAllStandardOutput());
            int newline = -1;
            while ((newline = m_processOutput.indexOf('\n')) >= 0) {
                const QByteArray line = m_processOutput.left(newline);
                m_processOutput.remove(0, newline + 1);
                QString event;
                ManagedNetworkFeedback feedback;
                if (!ContinuousSntpRunner::decodeEvent(line, &event, &feedback))
                    continue;
                const bool ready = event == QStringLiteral("ready");
                updateTimeSyncFeedback(feedback, true);
                if (!ready || !m_busy)
                    continue;
                m_continuousHelperReady = true;
                if (!restoreOnly)
                    m_confirmation.applied(plan, port, context);
                finish(true,
                       QStringLiteral("已应用并回读验证；持续 SNTP 对时已启动；重启系统后需重新应用"),
                       feedback.warnings);
            }
        });
    connect(process, &QProcess::readyReadStandardError, this, [this, process] {
        if (process == m_process.get())
            m_processError.append(process->readAllStandardError());
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, process, restoreOnly, reservePort, plan, timeSync, port, context,
         rollbackOnPostApplyFailure](int code, QProcess::ExitStatus status) {
            if (process != m_process.get())
                return;
            m_processOutput.append(process->readAllStandardOutput());
            m_processError.append(process->readAllStandardError());
            if (m_continuousHelperReady) {
                m_continuousHelperReady = false;
                if (!m_stoppingContinuousHelper) {
                    qCWarning(PointMatchGuide::Logging::communicationCategory).noquote()
                        << QStringLiteral("持续 SNTP 对时助手已退出：code=%1 status=%2 %3")
                               .arg(code).arg(int(status))
                               .arg(QString::fromUtf8(m_processError).trimmed());
                    emit timeSyncStatusChanged(
                        QStringLiteral("对时失败：持续对时助手已停止，请重新保存并启动"), true);
                }
                return;
            }
            if (!m_busy)
                return;
            const QString detail = QString::fromUtf8(m_processError).trimmed();
            const auto feedback = ManagedNetworkFeedback::fromJson(
                QJsonDocument::fromJson(m_processOutput).object());
            const bool success = status == QProcess::NormalExit && code == 0;
            if (!feedback.timeSync.isEmpty()) {
                updateTimeSyncFeedback(feedback, false);
            } else if (timeSync.enabled && !restoreOnly && !success) {
                emit timeSyncStatusChanged(QStringLiteral("未对时：网络应用或提权失败"), true);
            }
            if (!success && status == QProcess::NormalExit && !restoreOnly && !feedback.confirmations.isEmpty()) {
                m_progress.reset();
                QStringList moves;
                for (const auto &value : feedback.confirmations) {
                    const auto move = value.toObject();
                    moves.append(QStringLiteral("%1：%2 → %3").arg(move.value("key").toString(),
                        displayCard(move.value("before").toObject().value("dev").toString()),
                        displayCard(move.value("after").toObject().value("dev").toString())));
                }
                const auto answer = QMessageBox::question(m_window, QStringLiteral("确认迁移辅助 IP"),
                    QStringLiteral("以下静态 /32 辅助地址无法确认为本工具管理，当前位于其他网卡：\n%1\n\n"
                                   "迁移会从原网卡移除这些地址，可能影响其他程序的通信。是否迁移到界面选择的网卡？")
                        .arg(moves.join('\n')), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (answer != QMessageBox::Yes) {
                    finish(false, QStringLiteral("已取消地址迁移；未启动服务。"));
                    return;
                }
                auto approved = plan;
                for (const auto &move : feedback.confirmations)
                    if (!approved.approvedMoves.contains(move)) approved.approvedMoves.append(move);
                if (m_receiver >= 0) PrivilegedSocketTransfer::closeReceiver(m_receiver, m_socketPath);
                m_receiver = -1;
                m_socketPath.clear();
                m_requestFile.reset();
                auto completion = std::move(m_completion);
                // 离开 finished 信号栈后再销毁旧 QProcess；助手重读精确快照，确认不等于强制覆盖。
                QTimer::singleShot(0, this,
                    [this, approved, timeSync, port, reservePort, completion, context,
                     rollbackOnPostApplyFailure] {
                    m_busy = false;
                    applyRequest(approved, timeSync, port, reservePort, false,
                                 completion, context, false,
                                 rollbackOnPostApplyFailure);
                });
                return;
            }
            if (success && !restoreOnly)
                m_confirmation.applied(plan, port, context);
            finish(success, success ? (restoreOnly ? QStringLiteral("已恢复本工具的网络改动")
                : QStringLiteral("已应用并回读验证；重启系统后需重新应用"))
                : (code == 126 ? QStringLiteral("管理员认证已取消，未应用")
                    : (detail.isEmpty() ? QStringLiteral("网络应用失败或进程异常退出；下次操作将检查恢复记录") : detail)), feedback.warnings);
        });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (process == m_process.get() && error == QProcess::FailedToStart)
            finish(false, QStringLiteral("无法启动网络提权助手。"));
    });
    const QString app = QCoreApplication::applicationFilePath();
#ifdef Q_OS_WIN
    // broker 内等待 UAC/进程结果，UI 只处理 QProcess 事件，不做定时猜测。
    m_process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });
    m_process->start(app, {"--elevate-receiver-network", m_requestFile->fileName()});
#else
    if (PrivilegedProcessLauncher::hasElevatedPrivileges())
        m_process->start(app, {"--apply-receiver-network", m_requestFile->fileName()});
    else
        m_process->start("pkexec", PrivilegedProcessLauncher::buildPkexecArguments(
            app, "--apply-receiver-network", m_requestFile->fileName()));
#endif
#endif
}

void ReceiverNetworkApplyController::updateTimeSyncFeedback(
    const ManagedNetworkFeedback &feedback, bool continuous)
{
    if (feedback.timeSync.isEmpty())
        return;
    writeTimeSyncTrace(feedback.timeSync);
    const bool success = feedback.timeSync.value(QStringLiteral("success")).toBool();
    const qint64 offset = qRound64(
        feedback.timeSync.value(QStringLiteral("offsetMs")).toDouble());
    const qint64 delay = qRound64(
        feedback.timeSync.value(QStringLiteral("delayMs")).toDouble());
    QString status;
    if (success) {
        status = continuous
            ? QStringLiteral("对时成功（持续运行）：偏差 %1 ms，时延 %2 ms")
                  .arg(offset).arg(delay)
            : QStringLiteral("对时成功：偏差 %1 ms，时延 %2 ms")
                  .arg(offset).arg(delay);
    } else {
        const QString error = feedback.timeSync.value(QStringLiteral("error"))
                                  .toString(QStringLiteral("未知错误"));
        status = continuous
            ? QStringLiteral("对时失败（将自动重试）：%1").arg(error)
            : QStringLiteral("对时失败：%1").arg(error);
    }
    emit timeSyncStatusChanged(status, !success);
}

void ReceiverNetworkApplyController::stopContinuousHelper()
{
#ifdef Q_OS_LINUX
    if (!m_process || !m_continuousHelperReady
        || m_process->state() == QProcess::NotRunning) {
        return;
    }
    // 私有 stdin 是普通用户进程持有的能力边界；不缓存口令，也不安装常驻服务。
    // 单次 SNTP 最长等待 3 秒，因此给当前轮次留出完成和退出事件循环的时间。
    m_stoppingContinuousHelper = true;
    m_process->write("stop\n");
    m_process->closeWriteChannel();
    if (!m_process->waitForFinished(5000)) {
        qCWarning(PointMatchGuide::Logging::communicationCategory)
            << QStringLiteral("持续 SNTP 对时助手未在程序退出期限内结束");
    }
    m_continuousHelperReady = false;
    m_stoppingContinuousHelper = false;
#endif
}

void ReceiverNetworkApplyController::finish(bool success, const QString &detail, const QStringList &warnings)
{
    if (!m_busy)
        return;
    qintptr listenSocket = -1;
    QString message = detail;
    if (m_receiver >= 0) {
        if (success) {
            QString error;
            listenSocket = PrivilegedSocketTransfer::receiveSocket(m_receiver, m_socketPath, &error);
            if (listenSocket < 0) {
                success = false;
                message = QStringLiteral("网络已应用，但端口交接失败：") + error;
                stopContinuousHelper();
            }
        } else {
            PrivilegedSocketTransfer::closeReceiver(m_receiver, m_socketPath);
        }
        m_receiver = -1;
        m_socketPath.clear();
    }
    m_progress.reset();
    m_requestFile.reset();
    if (success && !warnings.isEmpty()) {
        message += QStringLiteral("\n注意：\n") + warnings.join('\n');
        QMessageBox::warning(m_window, QStringLiteral("当前网络已应用，旧资源待清理"), warnings.join('\n'));
    }
    m_busy = false;
    if (!success)
        m_confirmation.clear();
    emit stateChanged(success ? message : QStringLiteral("未就绪：") + message);
    auto completion = std::move(m_completion);
    if (completion)
        completion(success, listenSocket, message);
    // QProcess 的信号栈中不销毁 sender；下次 apply 或控制器销毁时释放。
}
