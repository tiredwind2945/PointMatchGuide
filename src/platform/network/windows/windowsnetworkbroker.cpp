#include "platform/network/windows/windowsnetworkbroker.h"
#include "platform/network/windows/windowsreceivernetworkexecutor.h"
#include "platform/timesync/iec61850timesyncservice.h"
#include "platform/network/common/networkdhcpconfiguration.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>
#include <cstdio>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#include <sddl.h>

namespace {
struct HandleCloser { void operator()(void *value) const { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); } };
struct LocalCloser { void operator()(void *value) const { if (value) LocalFree(value); } };
using Handle = std::unique_ptr<void, HandleCloser>;
constexpr DWORD maxMessage = 1024 * 1024;

bool decodeTimeSync(const QJsonObject &object, Iec61850TimeSyncConfig *config)
{
    if (!config)
        return false;
    if (!object.contains(QStringLiteral("timeSync"))) {
        *config = {};
        return true;
    }
    return object.value(QStringLiteral("timeSync")).isObject()
        && Iec61850TimeSyncConfigPolicy::decode(
            object.value(QStringLiteral("timeSync")).toObject(), config);
}

int report(const QString &message, int code = 1)
{
    const auto utf8 = (message + '\n').toUtf8();
    std::fwrite(utf8.constData(), 1, size_t(utf8.size()), stderr);
    return code;
}
QString waitIo(HANDLE pipe, OVERLAPPED *overlapped, DWORD timeout, DWORD *count)
{
    if (WaitForSingleObject(overlapped->hEvent, timeout) != WAIT_OBJECT_0) {
        CancelIoEx(pipe, overlapped);
        GetOverlappedResult(pipe, overlapped, count, TRUE); // 收回异步请求后才释放 OVERLAPPED。
        return QStringLiteral("网络助手通信超时；未确认应用成功，请检查恢复记录后重试。");
    }
    return GetOverlappedResult(pipe, overlapped, count, FALSE) ? QString()
        : QStringLiteral("网络助手通信失败（%1）。").arg(GetLastError());
}
QString transfer(HANDLE pipe, QByteArray *bytes, bool write, DWORD timeout = 30000)
{
    const Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) return QStringLiteral("无法创建网络助手通信事件。");
    OVERLAPPED overlapped{};
    overlapped.hEvent = event.get();
    if (!write) bytes->resize(int(maxMessage));
    DWORD count = 0;
    const BOOL done = write ? WriteFile(pipe, bytes->constData(), DWORD(bytes->size()), &count, &overlapped)
        : ReadFile(pipe, bytes->data(), DWORD(bytes->size()), &count, &overlapped);
    if (!done) {
        if (GetLastError() != ERROR_IO_PENDING) return QStringLiteral("网络助手管道已断开或数据过长。");
        const QString error = waitIo(pipe, &overlapped, timeout, &count);
        if (!error.isEmpty()) return error;
    }
    if (write && count != DWORD(bytes->size())) return QStringLiteral("网络助手请求未完整写入。");
    if (!write) bytes->resize(int(count));
    return {};
}
int elevated(const QString &pipeName, const QString &serverPid, const WindowsNetworkBroker::Application &application)
{
    static const QRegularExpression pattern(QStringLiteral("^\\\\\\\\\\.\\\\pipe\\\\pmg_receiver_[a-f0-9]{32}$"));
    bool ok = false;
    const DWORD expected = serverPid.toULong(&ok);
    if (!ok || !expected || !pattern.match(pipeName).hasMatch()) return 1;
    // 不允许普通 broker 借管道冒充管理员；这里只需要识别身份，不授予 impersonation。
    const Handle pipe(CreateFileW(reinterpret_cast<LPCWSTR>(pipeName.utf16()), GENERIC_READ | GENERIC_WRITE,
        0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
    if (pipe.get() == INVALID_HANDLE_VALUE) return 1;
    ULONG actual = 0;
    if (!GetNamedPipeServerProcessId(pipe.get(), &actual) || actual != expected) return 1;
    DWORD mode = PIPE_READMODE_MESSAGE;
    if (!SetNamedPipeHandleState(pipe.get(), &mode, nullptr, nullptr)) return 1;
    QByteArray bytes;
    QString error = transfer(pipe.get(), &bytes, false);
    ManagedNetworkFeedback feedback;
    if (error.isEmpty()) {
        const auto object = QJsonDocument::fromJson(bytes).object();
        ReceiverNetworkPlan plan;
        Iec61850TimeSyncConfig timeSync;
        const bool restore = object.value("restore").toBool();
        const QString dhcpInterface = object.value("dhcpInterface").toString();
        if (!object.value("restore").isBool()
            || (object.contains("dhcpInterface") && !object.value("dhcpInterface").isString())
            || (!dhcpInterface.isEmpty() && (!restore || !NetworkDhcpConfiguration::validateInterface(dhcpInterface).isEmpty()))
            || !decodeTimeSync(object, &timeSync)
            || (!restore && (!ReceiverNetworkPlanPolicy::decode(
                    object.value("plan").toObject(), &plan)
                || !Iec61850TimeSyncConfigPolicy::validatePlanMembership(
                    timeSync, plan).isEmpty())))
            error = QStringLiteral("接收方网络请求不合法。");
        else
            error = application ? application(plan, timeSync, restore, dhcpInterface, &feedback)
                                : QStringLiteral("网络应用后端不可用。");
    }
    bytes = QJsonDocument(QJsonObject{{"success", error.isEmpty()}, {"error", error}, {"feedback", feedback.toJson()}}).toJson(QJsonDocument::Compact);
    const QString delivery = transfer(pipe.get(), &bytes, true);
    return error.isEmpty() && delivery.isEmpty() ? 0 : 1;
}
int launch(const QString &requestPath, const QString &helperFlag, bool requestElevation)
{
    // 请求由非特权 broker 先读入内存；管理员从已认证管道读取，不向用户提供的路径写结果。
    QFile file(requestPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxMessage)
        return report(QStringLiteral("无法读取网络应用请求。"));
    QByteArray request = file.readAll();
    file.close();
    const auto object = QJsonDocument::fromJson(request).object();
    ReceiverNetworkPlan plan;
    Iec61850TimeSyncConfig timeSync;
    const QString dhcpInterface = object.value("dhcpInterface").toString();
    if (!object.value("restore").isBool()
        || (object.contains("dhcpInterface") && !object.value("dhcpInterface").isString())
        || (!dhcpInterface.isEmpty() && (!object.value("restore").toBool()
            || !NetworkDhcpConfiguration::validateInterface(dhcpInterface).isEmpty()))
        || !decodeTimeSync(object, &timeSync)
        || (!object.value("restore").toBool()
            && (!ReceiverNetworkPlanPolicy::decode(object.value("plan").toObject(), &plan)
                || !Iec61850TimeSyncConfigPolicy::validatePlanMembership(
                    timeSync, plan).isEmpty())))
        return report(QStringLiteral("网络方案不合法，未请求提权。"));
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;OW)",
            SDDL_REVISION_1, &descriptor, nullptr))
        return report(QStringLiteral("无法创建网络助手访问控制。"));
    const std::unique_ptr<void, LocalCloser> guard(descriptor);
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    const QString pipeName = "\\\\.\\pipe\\pmg_receiver_" + QUuid::createUuid().toString(QUuid::Id128);
    const Handle pipe(CreateNamedPipeW(reinterpret_cast<LPCWSTR>(pipeName.utf16()),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, maxMessage, maxMessage, 30000, &security));
    if (pipe.get() == INVALID_HANDLE_VALUE) return report(QStringLiteral("无法创建网络助手安全管道。"));
    const Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) return report(QStringLiteral("无法创建网络助手连接事件。"));
    OVERLAPPED connect{};
    connect.hEvent = event.get();
    if (!ConnectNamedPipe(pipe.get(), &connect) && GetLastError() != ERROR_IO_PENDING)
        return report(QStringLiteral("无法等待网络助手连接。"));
    // 等待 UAC 在 broker 内进行，不阻塞主界面；子进程不显示控制台窗口。
    const QString app = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    static const QRegularExpression safeFlag(QStringLiteral("^--[a-z-]+$"));
    if (!safeFlag.match(helperFlag).hasMatch()) {
        CancelIoEx(pipe.get(), &connect);
        DWORD count = 0;
        GetOverlappedResult(pipe.get(), &connect, &count, TRUE);
        return report(QStringLiteral("网络助手入口不合法。"));
    }
    const QString arguments = QStringLiteral("%1 %2 %3").arg(helperFlag, pipeName).arg(GetCurrentProcessId());
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = requestElevation ? L"runas" : L"open";
    info.lpFile = reinterpret_cast<LPCWSTR>(app.utf16());
    info.lpParameters = reinterpret_cast<LPCWSTR>(arguments.utf16());
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) {
        const DWORD code = GetLastError();
        CancelIoEx(pipe.get(), &connect);
        DWORD count = 0;
        GetOverlappedResult(pipe.get(), &connect, &count, TRUE);
        return report(code == ERROR_CANCELLED ? QStringLiteral("管理员认证已取消，未应用。")
            : QStringLiteral("无法启动管理员网络助手（%1）。").arg(code), code == ERROR_CANCELLED ? 126 : 1);
    }
    const Handle process(info.hProcess);
    DWORD count = 0;
    QString error = waitIo(pipe.get(), &connect, 30000, &count);
    ULONG client = 0;
    if (error.isEmpty() && (!process || !GetNamedPipeClientProcessId(pipe.get(), &client)
        || client != GetProcessId(process.get())))
        error = QStringLiteral("网络助手身份校验失败。");
    if (error.isEmpty()) error = transfer(pipe.get(), &request, true);
    QByteArray response;
    if (error.isEmpty()) error = transfer(pipe.get(), &response, false, 600000);
    if (!error.isEmpty()) {
        // 中断助手后只报告失败；pending 记录由下一次应用先恢复，禁止假报成功。
        if (process) { TerminateProcess(process.get(), 1); WaitForSingleObject(process.get(), 5000); }
        return report(error);
    }
    const auto result = QJsonDocument::fromJson(response).object();
    // 非致命警告和待确认操作走 stdout JSON；stderr 继续只承载错误文本。
    const auto feedback = QJsonDocument(result.value("feedback").toObject()).toJson(QJsonDocument::Compact);
    std::fwrite(feedback.constData(), 1, size_t(feedback.size()), stdout);
    DWORD exitCode = 1;
    const bool exited = process && WaitForSingleObject(process.get(), 10000) == WAIT_OBJECT_0
        && GetExitCodeProcess(process.get(), &exitCode);
    if (!exited || !result.value("success").isBool()) return report(QStringLiteral("网络助手未正常完成，未确认应用成功。"));
    if (!result.value("success").toBool() || exitCode != 0)
        return report(result.value("error").toString(QStringLiteral("网络应用失败。")));
    return 0;
}
}
#endif

int WindowsNetworkBroker::serve(const QString &pipeName, const QString &serverPid, const Application &application)
{
#ifdef Q_OS_WIN
    return elevated(pipeName, serverPid, application);
#else
    Q_UNUSED(pipeName);
    Q_UNUSED(serverPid);
    Q_UNUSED(application);
    return 1;
#endif
}

int WindowsNetworkBroker::run(const QString &requestPath, const QString &helperFlag, bool requestElevation)
{
#ifdef Q_OS_WIN
    return launch(requestPath, helperFlag, requestElevation);
#else
    Q_UNUSED(requestPath);
    Q_UNUSED(helperFlag);
    Q_UNUSED(requestElevation);
    return 1;
#endif
}

int WindowsNetworkBroker::dispatch(const QStringList &arguments)
{
#ifdef Q_OS_WIN
    if (arguments.size() >= 2 && arguments.at(1) == "--elevate-receiver-network")
        return arguments.size() == 3 ? run(arguments.at(2), "--apply-windows-receiver-network", true) : 1;
    if (arguments.size() >= 2 && arguments.at(1) == "--apply-windows-receiver-network")
        return arguments.size() == 4 ? serve(arguments.at(2), arguments.at(3),
            [](const ReceiverNetworkPlan &plan,
               const Iec61850TimeSyncConfig &timeSync, bool restore, const QString &dhcpInterface,
               ManagedNetworkFeedback *feedback) {
                const QString networkError = WindowsReceiverNetworkExecutor::apply(
                    plan, restore, feedback);
                if (networkError.isEmpty() && !dhcpInterface.isEmpty()) {
                    if (!feedback->warnings.isEmpty())
                        return QStringLiteral("临时网络资源未完整清理，未恢复 DHCP：") + feedback->warnings.join('\n');
                    return NetworkDhcpConfiguration::apply(dhcpInterface).error;
                }
                if (!networkError.isEmpty() || restore)
                    return networkError;
                const QString syncError = Iec61850TimeSyncService::synchronizeSystemClock(
                    timeSync, plan, feedback);
                return syncError.isEmpty() ? QString()
                    : QStringLiteral("网络已应用，但%1；未启动 61850 服务。")
                          .arg(syncError);
            }) : 1;
#else
    Q_UNUSED(arguments);
#endif
    return -1;
}
