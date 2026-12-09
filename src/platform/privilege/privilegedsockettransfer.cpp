#include "platform/privilege/privilegedsockettransfer.h"

#include <QFile>

#ifdef Q_OS_UNIX
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/uio.h>
#include <unistd.h>
#endif

namespace PrivilegedSocketTransfer {

#ifdef Q_OS_UNIX
namespace {
bool fillUnixAddress(const QString &path, sockaddr_un *address, QString *errorMsg)
{
    const QByteArray encoded = QFile::encodeName(path);
    if (encoded.isEmpty() || encoded.size() >= int(sizeof(address->sun_path))) {
        if (errorMsg) *errorMsg = QStringLiteral("提权通信路径过长");
        return false;
    }
    *address = {};
    address->sun_family = AF_UNIX;
    std::memcpy(address->sun_path, encoded.constData(), size_t(encoded.size() + 1));
    return true;
}

void setSystemError(QString *errorMsg, const QString &operation)
{
    if (errorMsg)
        *errorMsg = QStringLiteral("%1失败: %2").arg(operation, QString::fromLocal8Bit(std::strerror(errno)));
}
} // namespace
#endif

qintptr createReceiver(const QString &socketPath, QString *errorMsg)
{
#ifdef Q_OS_UNIX
    QFile::remove(socketPath);
    const int receiver = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (receiver < 0) { setSystemError(errorMsg, QStringLiteral("创建提权通信套接字")); return -1; }
    sockaddr_un address{};
    if (!fillUnixAddress(socketPath, &address, errorMsg)
        || ::bind(receiver, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0
        || ::listen(receiver, 1) < 0) {
        if (errorMsg && errorMsg->isEmpty()) setSystemError(errorMsg, QStringLiteral("监听提权通信套接字"));
        ::close(receiver);
        QFile::remove(socketPath);
        return -1;
    }
    // 临时目录通常是全局可写的；端点仅允许当前用户和 root 访问。
    if (!QFile::setPermissions(socketPath,
                               QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        if (errorMsg) *errorMsg = QStringLiteral("无法限制提权通信端点权限");
        ::close(receiver);
        QFile::remove(socketPath);
        return -1;
    }
    return receiver;
#else
    Q_UNUSED(socketPath); Q_UNUSED(errorMsg); return -1;
#endif
}

qintptr receiveSocket(qintptr receiver, const QString &socketPath, QString *errorMsg)
{
#ifdef Q_OS_UNIX
    const int connection = ::accept(int(receiver), nullptr, nullptr);
    ::close(int(receiver));
    QFile::remove(socketPath);
    if (connection < 0) { setSystemError(errorMsg, QStringLiteral("接收提权通信连接")); return -1; }
    char status = 1;
    iovec io{&status, 1};
    char control[CMSG_SPACE(sizeof(int))]{};
    msghdr message{};
    message.msg_iov = &io; message.msg_iovlen = 1;
    message.msg_control = control; message.msg_controllen = sizeof(control);
    qintptr result = -1;
    if (::recvmsg(connection, &message, 0) >= 0 && status == 0) {
        for (cmsghdr *header = CMSG_FIRSTHDR(&message); header; header = CMSG_NXTHDR(&message, header)) {
            if (header->cmsg_level == SOL_SOCKET && header->cmsg_type == SCM_RIGHTS) {
                int descriptor = -1;
                std::memcpy(&descriptor, CMSG_DATA(header), sizeof(descriptor));
                result = descriptor;
                break;
            }
        }
    }
    ::close(connection);
    if (result < 0 && errorMsg) *errorMsg = QStringLiteral("提权助手未返回有效的102端口监听句柄");
    return result;
#else
    Q_UNUSED(receiver); Q_UNUSED(socketPath); Q_UNUSED(errorMsg); return -1;
#endif
}

bool bindAndSend(const QString &ip, quint16 port, const QString &socketPath, QString *errorMsg)
{
#ifdef Q_OS_UNIX
    const int transfer = ::socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un target{};
    if (transfer < 0 || !fillUnixAddress(socketPath, &target, errorMsg)
        || ::connect(transfer, reinterpret_cast<sockaddr *>(&target), sizeof(target)) < 0) {
        if (transfer >= 0) ::close(transfer);
        if (errorMsg && errorMsg->isEmpty()) setSystemError(errorMsg, QStringLiteral("连接主进程"));
        return false;
    }
    const int listener = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET; address.sin_port = htons(port);
    if (::inet_pton(AF_INET, ip.toLatin1().constData(), &address.sin_addr) != 1)
        address.sin_addr.s_addr = htonl(INADDR_ANY);
    int reuse = 1;
    if (listener >= 0)
        ::setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    if (listener < 0
        || ::bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0
        || ::listen(listener, 64) < 0) {
        // Preserve the socket failure before notifying the parent and closing handles.
        setSystemError(errorMsg, QStringLiteral("绑定 61850 监听地址 %1:%2").arg(ip).arg(port));
        const char failed = 1; ::send(transfer, &failed, 1, 0);
        if (listener >= 0) ::close(listener);
        ::close(transfer); return false;
    }
    char status = 0; iovec io{&status, 1};
    char control[CMSG_SPACE(sizeof(int))]{}; msghdr message{};
    message.msg_iov = &io; message.msg_iovlen = 1;
    message.msg_control = control; message.msg_controllen = sizeof(control);
    cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET; header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(header), &listener, sizeof(listener));
    const bool sent = ::sendmsg(transfer, &message, 0) >= 0;
    ::close(listener); ::close(transfer);
    if (!sent) setSystemError(errorMsg, QStringLiteral("传递61850监听句柄"));
    return sent;
#else
    Q_UNUSED(ip); Q_UNUSED(port); Q_UNUSED(socketPath); Q_UNUSED(errorMsg); return false;
#endif
}

void closeReceiver(qintptr receiver, const QString &socketPath)
{
#ifdef Q_OS_UNIX
    if (receiver >= 0) ::close(int(receiver));
#else
    Q_UNUSED(receiver);
#endif
    QFile::remove(socketPath);
}

} // namespace PrivilegedSocketTransfer
