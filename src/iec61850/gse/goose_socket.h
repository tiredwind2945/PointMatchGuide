#pragma once

#include <QObject>
#include <QByteArray>
#include <QStringList>

class QSocketNotifier;

/// GOOSE 二层套接字（Linux AF_PACKET 原始套接字）
///
/// 负责：
///   - 打开绑定到指定网卡的 AF_PACKET 原始套接字（非 root 时经 pkexec 提权子进程创建后接管 fd）；
///   - 加入 GOOSE 组播订阅，接收并分发帧（frameReceived）；
///   - 发送完整以太网帧（sendFrame）。
/// Windows 下 AF_PACKET 不存在，open() 失败（GOOSE 仅 Linux 支持）。
class GooseSocket : public QObject
{
    Q_OBJECT
public:
    explicit GooseSocket(QObject *parent = nullptr);
    ~GooseSocket() override;

    /// 打开并绑定网卡，加入指定组播 MAC 订阅。
    /// 成功返回 true；失败返回 false 并填充 errMsg。
    bool open(const QString &ifname, const QStringList &subscribeMacs,
              QString *errMsg = nullptr);

    /// 关闭套接字（幂等）
    void close();

    bool isOpen() const { return m_fd >= 0; }
    QString interfaceName() const { return m_ifname; }

    /// 发送一帧（完整以太网帧），返回发送字节数；失败返回 -1
    qint64 sendFrame(const QByteArray &frame);

signals:
    void frameReceived(const QByteArray &frame);
    void errorOccurred(const QString &err);

private slots:
    void onReadyRead();

private:
    bool openPacketSocket(const QString &ifname, const QStringList &subscribeMacs,
                          int *fd, int *ifindex, QString *errMsg);

    int m_fd = -1;
    int m_ifindex = 0;
    QSocketNotifier *m_notifier = nullptr;
    QString m_ifname;
};

/// 读取网卡 MAC 地址（Linux /sys/class/net/<if>/address；失败返回空串）
QString gooseInterfaceMac(const QString &ifname);
