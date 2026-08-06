#include "goose_root.h"

#include "goose_codec.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#ifdef Q_OS_WIN
// Windows：无 AF_PACKET，GOOSE 不支持，空实现
int GooseRoot::openSocketAsRoot(const QString &)
{
    return 1;
}
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/uio.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <unistd.h>
#include <cstring>

// GOOSE 二层协议 EtherType
static constexpr quint16 kGooseEtherType = 0x88B8;

namespace {

// 连接主程序建立的 Unix 域套接字
int connectUnixSocket(const QString &sockPath)
{
    const int sock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0)
        return -1;
    sockaddr_un ua{};
    ua.sun_family = AF_UNIX;
    strncpy(ua.sun_path, sockPath.toLocal8Bit().constData(), sizeof(ua.sun_path) - 1);
    if (connect(sock, reinterpret_cast<sockaddr *>(&ua), sizeof(ua)) < 0) {
        close(sock);
        return -1;
    }
    return sock;
}

// 向主程序发送状态字节（1=失败），随后发送 fd（0=成功）
bool sendFd(int sock, int fd)
{
    char st = (fd >= 0) ? char(0) : char(1);
    iovec iov{&st, 1};
    char cbuf[CMSG_SPACE(sizeof(int))] = {0};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    msg.msg_controllen = sizeof(cbuf);

    if (fd >= 0) {
        cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
        cmsg->cmsg_level = SOL_SOCKET;
        cmsg->cmsg_type = SCM_RIGHTS;
        cmsg->cmsg_len = CMSG_LEN(sizeof(int));
        int copy = fd;
        memcpy(CMSG_DATA(cmsg), &copy, sizeof(int));
        msg.msg_controllen = cmsg->cmsg_len;
    }
    return sendmsg(sock, &msg, 0) >= 0;
}

} // namespace

int GooseRoot::openSocketAsRoot(const QString &jsonPath)
{
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly))
        return 1;
    const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    if (obj.isEmpty())
        return 1;

    const QString ifname = obj.value("ifname").toString();
    const QString sockPath = obj.value("unixSocket").toString();
    const QJsonArray macs = obj.value("macs").toArray();

    // 连接主程序通信套接字
    const int sock = connectUnixSocket(sockPath);
    if (sock < 0)
        return 1;

    int fd = -1;
    const auto fail = [&]() {
        sendFd(sock, -1);
        close(sock);
        if (fd >= 0)
            close(fd);
    };

    // 1. 打开 AF_PACKET 原始套接字（绑定 GOOSE EtherType）
    fd = socket(AF_PACKET, SOCK_RAW, htons(kGooseEtherType));
    if (fd < 0) {
        fail();
        return 1;
    }

    // 2. 解析网卡索引并绑定
    const int ifindex = static_cast<int>(if_nametoindex(ifname.toLocal8Bit().constData()));
    if (ifindex <= 0) {
        fail();
        return 1;
    }
    sockaddr_ll sll{};
    sll.sll_family = AF_PACKET;
    sll.sll_protocol = htons(kGooseEtherType);
    sll.sll_ifindex = ifindex;
    if (bind(fd, reinterpret_cast<sockaddr *>(&sll), sizeof(sll)) < 0) {
        fail();
        return 1;
    }

    // 3. 不回读本机发出的帧，避免发布/订阅自环
    int one = 1;
    setsockopt(fd, SOL_PACKET, PACKET_IGNORE_OUTGOING, &one, sizeof(one));

    // 4. 加入每个订阅的组播 MAC（PACKET_ADD_MEMBERSHIP）
    for (const QJsonValue &v : macs) {
        const QByteArray mac = GooseCodec::parseMac(v.toString());
        if (mac.size() != 6)
            continue;
        packet_mreq mr{};
        mr.mr_ifindex = ifindex;
        mr.mr_type = PACKET_MR_MULTICAST;
        memcpy(mr.mr_address, mac.constData(), 6);
        setsockopt(fd, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &mr, sizeof(mr));
    }

    // 5. 传回 fd 后退出
    const bool ok = sendFd(sock, fd);
    close(sock);
    close(fd);   // 主程序已获得副本
    return ok ? 0 : 1;
}
#endif // Q_OS_WIN
