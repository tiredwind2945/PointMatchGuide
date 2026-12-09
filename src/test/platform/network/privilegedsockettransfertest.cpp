#include "platform/privilege/privilegedsockettransfer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QtDebug>

#ifdef Q_OS_UNIX
#include <sys/socket.h>
#include <netinet/in.h>
#include <cerrno>
#include <cstring>
#include <unistd.h>
#endif

namespace {
bool check(bool condition, const char *message)
{
    if (!condition) qCritical() << message;
    return condition;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
#ifndef Q_OS_UNIX
    Q_UNUSED(app);
    return 0;
#else
    const QString path = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
        + "/pmg_socket_test_"
        + QString::number(QRandomGenerator::global()->generate64(), 16) + ".sock";
    QString error;
    const qintptr receiver = PrivilegedSocketTransfer::createReceiver(path, &error);
    if (!check(receiver >= 0 && error.isEmpty(), "receiver must be created")) return 1;
    if (!check(PrivilegedSocketTransfer::bindAndSend(
                   QStringLiteral("127.0.0.1"), 0, path, &error),
               "listener must be transferred")) return 1;
    const qintptr listener = PrivilegedSocketTransfer::receiveSocket(receiver, path, &error);
    if (!check(listener >= 0 && error.isEmpty(), "valid descriptor must be received")) return 1;
    int accepting = 0;
    socklen_t length = sizeof(accepting);
    const bool isListening = ::getsockopt(int(listener), SOL_SOCKET, SO_ACCEPTCONN,
                                          &accepting, &length) == 0 && accepting == 1;
    sockaddr_in address{};
    socklen_t addressSize = sizeof(address);
    if (!check(::getsockname(int(listener), reinterpret_cast<sockaddr *>(&address), &addressSize) == 0,
               "loopback listener must have an endpoint")) return 1;
    const auto port = ntohs(address.sin_port);
    const auto secondReceiver = PrivilegedSocketTransfer::createReceiver(path, &error);
    if (!check(secondReceiver >= 0, "second receiver must be created")) return 1;
    const bool bound = PrivilegedSocketTransfer::bindAndSend("127.0.0.1", port, path, &error);
    PrivilegedSocketTransfer::closeReceiver(secondReceiver, path);
    if (!check(!bound && error.contains(QStringLiteral("127.0.0.1:%1").arg(port))
                   && error.contains(QString::fromLocal8Bit(std::strerror(EADDRINUSE))),
               "busy loopback port must report its address, port and real bind error")) return 1;
    ::close(int(listener));
    if (!check(isListening, "transferred descriptor must be a listening socket")) return 1;
    if (!check(!QFile::exists(path), "socket path must be cleaned")) return 1;

    const QString tooLong = QDir::tempPath() + "/" + QString(160, QLatin1Char('x'));
    error.clear();
    if (!check(PrivilegedSocketTransfer::createReceiver(tooLong, &error) < 0
                   && !error.isEmpty(),
               "overlong Unix socket path must fail with detail")) return 1;
    return 0;
#endif
}
