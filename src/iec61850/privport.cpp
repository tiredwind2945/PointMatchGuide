#include "privport.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileDevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>

#ifdef Q_OS_WIN
// Windows：程序以管理员(UAC)运行，端口 102 无需提权，空实现
qintptr PrivPort::bindPrivilegedPort(const QString &, quint16, QString *errMsg)
{
    if (errMsg) *errMsg = "Windows 下特权端口无需提权，不应触发此流程。";
    return -1;
}
int PrivPort::bindPortAsRoot(const QString &)
{
    return 1;
}
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/uio.h>
#include <unistd.h>
#include <cstring>

// root 提权子进程侧：绑定并监听特权端口，将监听 fd 经 SCM_RIGHTS 传给主程序
int PrivPort::bindPortAsRoot(const QString &jsonPath)
{
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly))
        return 1;
    const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    if (obj.isEmpty())
        return 1;

    const QString ip     = obj.value("ip").toString();
    const int     port   = obj.value("port").toInt();
    const QString sockPath = obj.value("unixSocket").toString();

    // 连接主程序建立的 Unix 域套接字
    const int sock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0)
        return 1;
    sockaddr_un ua{};
    ua.sun_family = AF_UNIX;
    strncpy(ua.sun_path, sockPath.toLocal8Bit().constData(), sizeof(ua.sun_path) - 1);
    if (connect(sock, reinterpret_cast<sockaddr *>(&ua), sizeof(ua)) < 0) {
        close(sock);
        return 1;
    }
    auto sendStatus = [sock](char st) {
        ::send(sock, &st, 1, 0);
    };

    // 建立并监听 TCP 监听套接字
    const int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) {
        sendStatus(1);
        close(sock);
        return 1;
    }
    int on = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    if (inet_pton(AF_INET, ip.toLatin1().constData(), &sa.sin_addr) != 1)
        sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons(static_cast<quint16>(port));

    if (bind(ls, reinterpret_cast<sockaddr *>(&sa), sizeof(sa)) < 0) {
        sendStatus(1);
        close(sock);
        close(ls);
        return 1;
    }
    if (listen(ls, 64) < 0) {
        sendStatus(1);
        close(sock);
        close(ls);
        return 1;
    }

    // SCM_RIGHTS 发送监听 fd：首字节状态(0=成功)
    char st = 0;
    iovec iov{&st, 1};
    char cbuf[CMSG_SPACE(sizeof(int))] = {0};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    msg.msg_controllen = sizeof(cbuf);
    cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    int lsCopy = ls;
    memcpy(CMSG_DATA(cmsg), &lsCopy, sizeof(int));
    msg.msg_controllen = cmsg->cmsg_len;

    const ssize_t sent = sendmsg(sock, &msg, 0);
    close(sock);
    close(ls);   // 主程序已获得副本
    return (sent >= 0) ? 0 : 1;
}

// 主程序侧：发起 pkexec 提权绑定并接收监听 fd
qintptr PrivPort::bindPrivilegedPort(const QString &ip, quint16 port, QString *errMsg)
{
    const QString tmpDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString token = QString::number(QRandomGenerator::global()->generate64(), 16);
    const QString jsonPath = tmpDir + "/pmg_bind61850_" + token + ".json";
    const QString sockPath = tmpDir + "/pmg_bind61850_" + token + ".sock";
    auto cleanup = [&]() {
        QFile::remove(jsonPath);
        QFile::remove(sockPath);
    };

    // 写入绑定参数 JSON
    QJsonObject obj;
    obj["ip"] = ip;
    obj["port"] = port;
    obj["unixSocket"] = sockPath;
    QFile f(jsonPath);
    if (!f.open(QIODevice::WriteOnly)) {
        if (errMsg) *errMsg = "无法写入临时配置文件。";
        cleanup();
        return -1;
    }
    f.write(QJsonDocument(obj).toJson());
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.close();

    // 建立 Unix 域监听套接字
    const int lfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lfd < 0) {
        if (errMsg) *errMsg = "无法创建临时通信套接字。";
        cleanup();
        return -1;
    }
    sockaddr_un la{};
    la.sun_family = AF_UNIX;
    strncpy(la.sun_path, sockPath.toLocal8Bit().constData(), sizeof(la.sun_path) - 1);
    if (bind(lfd, reinterpret_cast<sockaddr *>(&la), sizeof(la)) < 0
        || listen(lfd, 1) < 0) {
        close(lfd);
        if (errMsg) *errMsg = "无法创建临时通信套接字。";
        cleanup();
        return -1;
    }

    // 经 pkexec 以 root 重新启动本程序执行绑定
    QProcess proc;
    const QString appPath = QCoreApplication::applicationFilePath();
    proc.start("pkexec", {appPath, "--bind-61850", jsonPath});
    if (!proc.waitForStarted(5000)) {
        close(lfd);
        if (errMsg) *errMsg = "无法通过 pkexec 启动提权，请确认已安装 polkit。";
        cleanup();
        return -1;
    }
    if (!proc.waitForFinished(60000)) {
        proc.kill();
        close(lfd);
        if (errMsg) *errMsg = "提权绑定超时。";
        cleanup();
        return -1;
    }

    const bool ok = proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
    if (!ok) {
        close(lfd);
        if (errMsg) *errMsg = "提权绑定未完成，请检查授权窗口是否成功。";
        cleanup();
        return -1;
    }

    // 接收携带 fd 的连接
    const int cfd = accept(lfd, nullptr, nullptr);
    close(lfd);
    if (cfd < 0) {
        if (errMsg) *errMsg = "未收到提权进程的连接。";
        cleanup();
        return -1;
    }

    char data = 0;
    iovec iov{&data, 1};
    char cbuf[CMSG_SPACE(sizeof(int))] = {0};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    msg.msg_controllen = sizeof(cbuf);

    qintptr fd = -1;
    if (recvmsg(cfd, &msg, 0) >= 0) {
        for (cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                int received = -1;
                memcpy(&received, CMSG_DATA(c), sizeof(int));
                fd = received;
                break;
            }
        }
    }
    close(cfd);
    cleanup();

    if (fd <= 0) {
        if (errMsg) *errMsg = "提权进程未返回有效的监听句柄。";
        return -1;
    }
    return fd;
}
#endif // Q_OS_WIN
