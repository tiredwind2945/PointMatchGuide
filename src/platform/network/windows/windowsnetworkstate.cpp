#include "platform/network/windows/windowsnetworkstate.h"
#include "platform/network/common/managednetworkrecovery.h"
#include <QJsonDocument>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <sddl.h>
#include <aclapi.h>
#include <memory>

namespace {
struct RegistryCloser { void operator()(HKEY key) const { if (key) RegCloseKey(key); } };
struct HandleCloser { void operator()(void *value) const { if (value) CloseHandle(value); } };
struct LocalCloser { void operator()(void *value) const { if (value) LocalFree(value); } };
using Registry = std::unique_ptr<std::remove_pointer<HKEY>::type, RegistryCloser>;

// 拒绝别人预建的可写注册表键；不先改 ACL 再信任其中的归属记录。
bool privateKey(HKEY key)
{
    PACL acl = nullptr;
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetSecurityInfo(key, SE_REGISTRY_KEY, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
            &owner, nullptr, &acl, nullptr, &descriptor) != ERROR_SUCCESS)
        return false;
    const std::unique_ptr<void, LocalCloser> guard(descriptor);
    if (!acl || !owner || (!IsWellKnownSid(owner, WinBuiltinAdministratorsSid) && !IsWellKnownSid(owner, WinLocalSystemSid)))
        return false;
    for (DWORD i = 0; i < acl->AceCount; ++i) {
        void *raw = nullptr;
        if (!GetAce(acl, i, &raw))
            return false;
        const auto *ace = static_cast<ACCESS_ALLOWED_ACE *>(raw);
        if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE)
            return false;
        const auto sid = const_cast<DWORD *>(&ace->SidStart);
        if (!IsWellKnownSid(sid, WinBuiltinAdministratorsSid) && !IsWellKnownSid(sid, WinLocalSystemSid))
            return false;
    }
    return acl->AceCount > 0;
}
}
#endif

QString WindowsNetworkState::transact(const QVector<ManagedNetworkResource> &desired,
                                     ManagedNetworkTransaction::Backend backend, ManagedNetworkFeedback *feedback)
{
#ifndef Q_OS_WIN
    Q_UNUSED(desired);
    Q_UNUSED(backend);
    Q_UNUSED(feedback);
    return QStringLiteral("Windows 网络助手不适用于当前系统。");
#else
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"O:BAG:BAD:P(A;;GA;;;SY)(A;;GA;;;BA)", SDDL_REVISION_1, &descriptor, nullptr))
        return QStringLiteral("无法创建网络记录访问控制。");
    const std::unique_ptr<void, LocalCloser> guard(descriptor);
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    const std::unique_ptr<void, HandleCloser> mutex(CreateMutexW(&security, FALSE,
        L"Global\\PointMatchGuideReceiverNetworkTransaction"));
    const DWORD wait = mutex ? WaitForSingleObject(mutex.get(), 0) : WAIT_FAILED;
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
        return QStringLiteral("其他网络操作正在执行或网络锁不可访问。");
    // WAIT_ABANDONED 表示前一进程被终止：持锁后交给事务恢复 pending 记录。
    struct Unlock { HANDLE handle; ~Unlock() { ReleaseMutex(handle); } } unlock{mutex.get()};
    HKEY rawKey = nullptr;
    DWORD disposition = 0;
    const auto opened = RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\PointMatchGuideReceiverNetwork",
        0, nullptr, REG_OPTION_VOLATILE, KEY_READ | KEY_WRITE | READ_CONTROL | KEY_WOW64_64KEY,
        &security, &rawKey, &disposition);
    if (opened != ERROR_SUCCESS)
        return QStringLiteral("无法打开管理员网络恢复记录（%1）。").arg(opened);
    const Registry key(rawKey);
    if (!privateKey(key.get()))
        return QStringLiteral("网络恢复记录权限不安全，拒绝执行。");
    DWORD type = 0, size = 0;
    auto status = RegQueryValueExW(key.get(), L"State", nullptr, &type, nullptr, &size);
    QJsonObject state;
    if (status != ERROR_FILE_NOT_FOUND) {
        if (status != ERROR_SUCCESS || type != REG_BINARY || size > 16u * 1024u * 1024u)
            return QStringLiteral("网络恢复记录无效，未修改网络。");
        QByteArray bytes(int(size), Qt::Uninitialized);
        status = RegQueryValueExW(key.get(), L"State", nullptr, &type,
            reinterpret_cast<BYTE *>(bytes.data()), &size);
        const auto document = QJsonDocument::fromJson(bytes);
        if (status != ERROR_SUCCESS || !document.isObject())
            return QStringLiteral("网络恢复记录损坏，禁止覆盖。");
        state = document.object();
    }
    backend.persist = [handle = key.get()](const QJsonObject &object) {
        const auto data = QJsonDocument(object).toJson(QJsonDocument::Compact);
        const auto result = RegSetValueExW(handle, L"State", 0, REG_BINARY,
            reinterpret_cast<const BYTE *>(data.constData()), DWORD(data.size()));
        return result == ERROR_SUCCESS ? ManagedNetworkRecovery::publish(object) : QStringLiteral("无法写入网络恢复记录（%1）。").arg(result);
    };
    return ManagedNetworkTransaction::apply(desired, state, backend, feedback);
#endif
}
