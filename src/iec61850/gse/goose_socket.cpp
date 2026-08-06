#include "goose_socket.h"

#include "goose_codec.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileDevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QRandomGenerator>
#include <QSocketNotifier>
#include <QStandardPaths>

#ifdef Q_OS_WIN
// Windows：无 AF_PACKET，GOOSE 仅 Linux 支持
GooseSocket::GooseSocket(QObject *parent)
    : QObject(parent)
{
}

GooseSocket::~GooseSocket()
{
    close();
}

void GooseSocket::close()
{
    // Windows 下无套接字，幂等空实现
}

bool GooseSocket::open(const QString &, const QStringList &, QString *errMsg)
{
    if (errMsg) *errMsg = QStringLiteral("GOOSE 需要 Linux 以太网原始套接字（AF_PACKET），当前平台不支持。");
    return false;
}
qint64 GooseSocket::sendFrame(const QByteArray &) { return -1; }
void GooseSocket::onReadyRead() {}
QString gooseInterfaceMac(const QString &) { return QString(); }

#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/uio.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <unistd.h>
#include <cstring>

static constexpr quint16 kGooseEtherType = 0x88B8;

namespace {

// 以 root 身份直接创建并绑定 AF_PACKET 原始套接字（已在 root 权限下运行时的快速路径）
bool createPacketSocket(const QString &ifname, const QStringList &macs,
                        int *fd, int *ifindex, QString *errMsg)
{
    const int s = socket(AF_PACKET, SOCK_RAW, htons(kGooseEtherType));
    if (s < 0) {
        if (errMsg) *errMsg = QStringLiteral("创建 AF_PACKET 原始套接字失败：%1").arg(strerror(errno));
        return false;
    }

    const int idx = static_cast<int>(if_nametoindex(ifname.toLocal8Bit().constData()));
    if (idx <= 0) {
        if (errMsg) *errMsg = QStringLiteral("未找到网卡 %1").arg(ifname);
        close(s);
        return false;
    }

    sockaddr_ll sll{};
    sll.sll_family = AF_PACKET;
    sll.sll_protocol = htons(kGooseEtherType);
    sll.sll_ifindex = idx;
    if (bind(s, reinterpret_cast<sockaddr *>(&sll), sizeof(sll)) < 0) {
        if (errMsg) *errMsg = QStringLiteral("绑定网卡失败：%1").arg(strerror(errno));
        close(s);
        return false;
    }

    int one = 1;
    setsockopt(s, SOL_PACKET, PACKET_IGNORE_OUTGOING, &one, sizeof(one));

    for (const QString &macStr : macs) {
        const QByteArray mac = GooseCodec::parseMac(macStr);
        if (mac.size() != 6)
            continue;
        packet_mreq mr{};
        mr.mr_ifindex = idx;
        mr.mr_type = PACKET_MR_MULTICAST;
        memcpy(mr.mr_address, mac.constData(), 6);
        setsockopt(s, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &mr, sizeof(mr));
    }

    *fd = s;
    *ifindex = idx;
    return true;
}

} // namespace

QString gooseInterfaceMac(const QString &ifname)
{
    if (ifname.isEmpty())
        return QString();
    QFile f(QStringLiteral("/sys/class/net/%1/address").arg(ifname));
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(f.readAll()).trimmed();
}

GooseSocket::GooseSocket(QObject *parent)
    : QObject(parent)
{
}

GooseSocket::~GooseSocket()
{
    close();
}

bool GooseSocket::open(const QString &ifname, const QStringList &subscribeMacs, QString *errMsg)
{
    if (isOpen())
        close();

    m_ifname = ifname;
    int fd = -1;
    int ifindex = 0;

    // root 快速路径：直接创建
    if (geteuid() == 0) {
        if (!openPacketSocket(ifname, subscribeMacs, &fd, &ifindex, errMsg))
            return false;
    } else {
        // 经 pkexec 提权子进程创建并传回 fd（复用 61850 特权端口模式）
        const QString tmpDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
        const QString token = QString::number(QRandomGenerator::global()->generate64(), 16);
        const QString jsonPath = tmpDir + "/pmg_goose_" + token + ".json";
        const QString sockPath = tmpDir + "/pmg_goose_" + token + ".sock";
        auto cleanup = [&]() {
            QFile::remove(jsonPath);
            QFile::remove(sockPath);
        };

        QJsonObject obj;
        obj["ifname"] = ifname;
        obj["unixSocket"] = sockPath;
        QJsonArray macArr;
        for (const QString &m : subscribeMacs)
            macArr.append(m);
        obj["macs"] = macArr;

        QFile f(jsonPath);
        if (!f.open(QIODevice::WriteOnly)) {
            if (errMsg) *errMsg = QStringLiteral("无法写入临时配置文件。");
            cleanup();
            return false;
        }
        f.write(QJsonDocument(obj).toJson());
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        f.close();

        // 建立 Unix 域监听套接字
        const int lfd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (lfd < 0) {
            if (errMsg) *errMsg = QStringLiteral("无法创建临时通信套接字。");
            cleanup();
            return false;
        }
        sockaddr_un la{};
        la.sun_family = AF_UNIX;
        strncpy(la.sun_path, sockPath.toLocal8Bit().constData(), sizeof(la.sun_path) - 1);
        if (bind(lfd, reinterpret_cast<sockaddr *>(&la), sizeof(la)) < 0
            || listen(lfd, 1) < 0) {
            ::close(lfd);
            if (errMsg) *errMsg = QStringLiteral("无法创建临时通信套接字。");
            cleanup();
            return false;
        }

        QProcess proc;
        const QString appPath = QCoreApplication::applicationFilePath();
        proc.start("pkexec", {appPath, "--goose-open", jsonPath});
        if (!proc.waitForStarted(5000)) {
            ::close(lfd);
            if (errMsg) *errMsg = QStringLiteral("无法通过 pkexec 启动提权，请确认已安装 polkit。");
            cleanup();
            return false;
        }
        if (!proc.waitForFinished(60000)) {
            proc.kill();
            ::close(lfd);
            if (errMsg) *errMsg = QStringLiteral("GOOSE 提权打开原始套接字超时。");
            cleanup();
            return false;
        }

        const bool ok = proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
        if (!ok) {
            ::close(lfd);
            if (errMsg) *errMsg = QStringLiteral("GOOSE 提权未完成，请检查授权窗口是否成功。");
            cleanup();
            return false;
        }

        const int cfd = accept(lfd, nullptr, nullptr);
        ::close(lfd);
        if (cfd < 0) {
            if (errMsg) *errMsg = QStringLiteral("未收到提权进程的连接。");
            cleanup();
            return false;
        }

        char data = 0;
        iovec iov{&data, 1};
        char cbuf[CMSG_SPACE(sizeof(int))] = {0};
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = cbuf;
        msg.msg_controllen = sizeof(cbuf);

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
        ::close(cfd);
        cleanup();

        if (fd <= 0) {
            if (errMsg) *errMsg = QStringLiteral("提权进程未返回有效的套接字句柄。");
            return false;
        }

        const int idx = static_cast<int>(if_nametoindex(ifname.toLocal8Bit().constData()));
        if (idx <= 0) {
            if (errMsg) *errMsg = QStringLiteral("未找到网卡 %1").arg(ifname);
            ::close(fd);
            return false;
        }
        ifindex = idx;
    }

    m_fd = fd;
    m_ifindex = ifindex;

    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &GooseSocket::onReadyRead);
    return true;
}

bool GooseSocket::openPacketSocket(const QString &ifname, const QStringList &subscribeMacs,
                                   int *fd, int *ifindex, QString *errMsg)
{
    return createPacketSocket(ifname, subscribeMacs, fd, ifindex, errMsg);
}

void GooseSocket::close()
{
    if (m_notifier) {
        delete m_notifier;
        m_notifier = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
    m_ifindex = 0;
}

qint64 GooseSocket::sendFrame(const QByteArray &frame)
{
    if (m_fd < 0 || m_ifindex <= 0 || frame.size() < 6)
        return -1;

    sockaddr_ll sll{};
    sll.sll_family = AF_PACKET;
    sll.sll_ifindex = m_ifindex;
    sll.sll_halen = 6;
    memcpy(sll.sll_addr, frame.constData(), 6);   // 目标 MAC 取帧头
    return ::sendto(m_fd, frame.constData(), frame.size(), 0,
                    reinterpret_cast<sockaddr *>(&sll), sizeof(sll));
}

void GooseSocket::onReadyRead()
{
    char buf[2048];
    while (true) {
        const ssize_t n = ::recv(m_fd, buf, sizeof(buf), 0);
        if (n <= 0)
            break;
        emit frameReceived(QByteArray(buf, static_cast<int>(n)));
    }
}
#endif // Q_OS_WIN
