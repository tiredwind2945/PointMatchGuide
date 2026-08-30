#include "receivernetworkapplycontroller.h"
#include "app/privilegedsockettransfer.h"
#include "include/networkhelper.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUuid>

ReceiverNetworkApplyController::ReceiverNetworkApplyController(QWidget *window)
    : QObject(window), m_window(window)
{
}

ReceiverNetworkApplyController::~ReceiverNetworkApplyController()
{
    if (m_receiver >= 0)
        PrivilegedSocketTransfer::closeReceiver(m_receiver, m_socketPath);
}

void ReceiverNetworkApplyController::apply(const ReceiverNetworkPlan &plan, quint16 port,
    bool reservePort, bool restoreOnly, Completion completion, const QString &context)
{
    if (m_busy) {
        if (completion)
            completion(false, -1, QStringLiteral("网络操作正在执行。"));
        return;
    }
#if !defined(Q_OS_LINUX) && !defined(Q_OS_WIN)
    Q_UNUSED(plan);
    Q_UNUSED(port);
    Q_UNUSED(reservePort);
    Q_UNUSED(restoreOnly);
    Q_UNUSED(context);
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
    const bool confirm = m_confirmation.required(plan, port, context, restoreOnly);
    // 任何取消/执行失败都要求下次重新确认；只有完整应用成功才恢复此快照。
    m_confirmation.clear();
    const QString message = restoreOnly
        ? QStringLiteral("恢复本工具管理的地址、路由及网卡收发状态，不删除原有配置。\n请确认 61850 服务已停止。")
        : ReceiverNetworkPlanPolicy::preview(plan);
    if (confirm && QMessageBox::question(m_window, "应用接收方网络", message,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        finish(false, QStringLiteral("已保存，未应用：用户取消操作。"));
        return;
    }
    QJsonObject request{{"restore", restoreOnly}, {"plan", ReceiverNetworkPlanPolicy::encode(plan)}};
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
    m_progress = std::make_unique<QProgressDialog>("正在检查并应用网络，请等待……", QString(), 0, 0, m_window);
    m_progress->setCancelButton(nullptr);
    m_progress->setWindowModality(Qt::ApplicationModal);
    m_progress->setMinimumDuration(0);
    m_progress->show();
    emit stateChanged(QStringLiteral("应用中：正在申请权限或检查网络"));
    m_process = std::make_unique<QProcess>();
    connect(m_process.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
        [this, restoreOnly, plan, port, context](int code, QProcess::ExitStatus status) {
            const QString detail = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
            const bool success = status == QProcess::NormalExit && code == 0;
            if (success && !restoreOnly)
                m_confirmation.applied(plan, port, context);
            finish(success, success ? (restoreOnly ? QStringLiteral("已恢复本工具的网络改动")
                : QStringLiteral("已应用并回读验证；重启系统后需重新应用"))
                : (code == 126 ? QStringLiteral("管理员认证已取消，未应用")
                    : (detail.isEmpty() ? QStringLiteral("网络应用失败或进程异常退出；下次操作将检查恢复记录") : detail)));
        });
    connect(m_process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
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
    if (WISCOM::NETWORK::isRoot())
        m_process->start(app, {"--apply-receiver-network", m_requestFile->fileName()});
    else
        m_process->start("pkexec", WISCOM::NETWORK::buildPkexecHelperArgs(
            app, "--apply-receiver-network", m_requestFile->fileName()));
#endif
#endif
}

void ReceiverNetworkApplyController::finish(bool success, const QString &detail)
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
            }
        } else {
            PrivilegedSocketTransfer::closeReceiver(m_receiver, m_socketPath);
        }
        m_receiver = -1;
        m_socketPath.clear();
    }
    m_progress.reset();
    m_requestFile.reset();
    m_busy = false;
    if (!success)
        m_confirmation.clear();
    emit stateChanged(success ? message : QStringLiteral("未就绪：") + message);
    auto completion = std::move(m_completion);
    if (completion)
        completion(success, listenSocket, message);
    // QProcess 的信号栈中不销毁 sender；下次 apply 或控制器销毁时释放。
}
