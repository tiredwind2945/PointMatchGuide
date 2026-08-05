#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QByteArray>
#include <QVector>
#include <QMap>
#include <QSet>
#include <QRecursiveMutex>
#include "models/simu61850_model.h"
#include "ported61850server.h"

class Simu61850Model;

/// IEC 61850 MMS Server（模拟 IED 装置）
/// 提供 TCP 接口，响应远动装置的 MMS 连接请求
/// 当数据模型变化时主动发送 Report
class Iec61850Server : public QObject
{
    Q_OBJECT
public:
    enum ServerState { Stopped, Starting, Running };
    Q_ENUM(ServerState)

    /// 服务器后端：手写最小实现（Legacy）/ 移植 simu61850 内核（Ported，默认）
    enum Backend { BackendLegacy, BackendPorted };
    Q_ENUM(Backend)

    explicit Iec61850Server(QObject *parent = nullptr);
    ~Iec61850Server() override;

    /// 切换服务器后端（默认 Ported；切换前需 stopServer）
    void setBackend(Backend backend) { m_backend = backend; }
    Backend backend() const { return m_backend; }

    /// 设置点表模型
    void setPointModel(Simu61850Model *model);

    /// 设置 SCD 文件路径（仅 Ported 后端启动时加载 P6 模型）
    void setScdFile(const QString &path);

    /// 设置 IP → IED 名称映射（用于私有 GetNameList 按连接地址过滤域列表）
    void setIedByIpMap(const QMap<QString, QString> &map) { m_iedByIp = map; }

    /// 启动服务；失败时通过 errMsg（若非空）返回详细原因。
    /// 绑定特权端口(<1024)因权限失败时，内部自动触发 pkexec 提权绑定并接管监听 fd
    bool startServer(const QString &ip, int port, QString *errMsg = nullptr);
    void stopServer();

    /// 接管提权子进程通过 SCM_RIGHTS 传来的监听 fd（仅 Linux 使用）
    bool adoptListeningFd(qintptr socketDescriptor);

    /// 状态查询
    ServerState state() const
    { return m_backend == BackendPorted
          ? static_cast<ServerState>(m_ported->state()) : m_state; }
    bool isRunning() const
    { return m_backend == BackendPorted ? m_ported->isRunning() : (m_state == Running); }
    int clientCount() const
    { return m_backend == BackendPorted ? m_ported->clientCount() : m_clients.size(); }
    quint32 reportCount() const
    { return m_backend == BackendPorted ? m_ported->reportCount() : m_reportCount; }
    quint32 gooseCount() const { return m_gooseCount; }

signals:
    void stateChanged(Iec61850Server::ServerState state);
    void clientConnected(const QString &ip);
    void clientDisconnected(const QString &ip);
    void eventOccurred(const QString &event);
    void errorOccurred(const QString &errorString);
    void reportSent(const QString &ied, const QString &ref);
    void gooseSent(const QString &ied, const QString &ref);
    /// 远动 MMS Write 成功落地（遥信/遥控 bool、遥测/遥调 double），供对点引擎下行验证
    void mmsWriteReceived(const QString &ref, const QVariant &value);

public slots:
    /// 当模型数据变化时，发送 Report 给所有在线 Client；
    /// 无客户端时缓存最新值，客户端接入后补发
    void onDataChanged(const QString &ied, const QString &ref,
                       const QVariant &value, quint8 quality);

private slots:
    void onNewConnection();
    void onClientReadyRead();
    void onClientDisconnected();

private:
    /// 统一写出口：写 socket 并记录 MMS 报文日志（TX）
    void writeRaw(QTcpSocket *client, const QByteArray &raw);

    // 待补发的数据变化（客户端离线期间发生）
    struct PendingChange {
        QString ied;
        QString ref;
        QVariant value;
        quint8 quality;
    };

    void processPdu(QTcpSocket *client, const QByteArray &pdu, quint8 pduType);
    void handleMmsAssociate(QTcpSocket *client, const QByteArray &pdu);
    void handleMmsRead(QTcpSocket *client, const QByteArray &pdu, int invokeId);
    void handleMmsWrite(QTcpSocket *client, const QByteArray &pdu, int invokeId);
    void handleGetNameList(QTcpSocket *client, const QByteArray &pdu, int invokeId);
    void handleMmsReadStandard(QTcpSocket *client, const QByteArray &pdu, int invokeId);
    void handleMmsWriteStandard(QTcpSocket *client, const QByteArray &pdu, int invokeId);
    void sendResponse(QTcpSocket *client, const QByteArray &pdu);
    void sendReport(const QString &ied, const QString &ref,
                    const QVariant &value, quint8 quality);

    // 标准 MMS over TCP 传输（TPKT + COTP）
    void processTpkt(QTcpSocket *client, const QByteArray &tpkt);
    /// 根据 COTP 连接请求(CR，含 LI，不含 TPKT 头)构造 Connect Confirm(CC)
    QByteArray buildCotpConnectConfirm(const QByteArray &cotpCr) const;
    void handleAARQ(QTcpSocket *client, const QByteArray &aarq);
    void handleMmsInitiate(QTcpSocket *client, const QByteArray &pdu);
    /// 厂商私有 0D 封装帧：整段关联报文嵌套在 0D <len> 头内，按同构镜像应答
    void handlePrivateFramedAssociate(QTcpSocket *client, const QByteArray &pdu);
    /// 厂商私有 19 封装帧：数据请求嵌套在 19 <len> 头内（私有 GetNameList 等）
    void handlePrivateFramedData(QTcpSocket *client, const QByteArray &pdu);
    /// 构建私有 GetNameList 应答的域名称列表（当前连接 IED 的所有 LD）
    QByteArray buildPrivateDomainList(QTcpSocket *client) const;
    quint8 pduType(const QByteArray &pdu) const;
    QByteArray buildAARE(const QByteArray &appContextOid,
                         const QByteArray &userInfo = QByteArray()) const;
    QByteArray buildMmsInitiateResponse(const QByteArray &request) const;
    QByteArray wrapTpkt(const QByteArray &cotpPdu) const;
    QByteArray wrapTpktData(const QByteArray &payload) const;

    // 客户端接入时补发缓存的数据变化
    void flushPendingTo(QTcpSocket *client);

    /// 在线客户端的数据变化上报队列：避免同一事件循环内逐点发送
    /// 造成 N 次独立写、阻塞 UI；队列经 0ms 单次定时器合并后统一发送
    void flushReportQueue();

    /// 构建单个 InformationReport PDU（seq 为该报告的 invokeID 序号）
    QByteArray buildReport(const QString &ied, const QString &ref,
                           const QVariant &value, quint8 quality, quint32 seq);

    QTcpServer *m_server = nullptr;
    Simu61850Model *m_pointModel = nullptr;
    QMap<QString, QString> m_iedByIp;              // IP → IED 名称（私有 GetNameList 域过滤）
    QVector<QTcpSocket *> m_clients;
    QMap<QTcpSocket *, QByteArray> m_recvBuffers;  // 每客户端TCP接收缓冲区
    QSet<QTcpSocket *> m_tpktClients;              // 走 TPKT/COTP 传输的客户端
    QVector<PendingChange> m_pendingChanges;       // 离线期间缓存的数据变化
    QVector<PendingChange> m_reportQueue;          // 在线客户端待发送的上报队列
    QTimer m_reportFlushTimer;                     // 上报队列 0ms 合并定时器
    ServerState m_state = Stopped;
    quint32 m_reportCount = 0;
    quint32 m_gooseCount = 0;
    QRecursiveMutex m_mutex;
    Ported61850Server *m_ported = nullptr;         // 移植内核后端
    Backend m_backend = BackendPorted;             // 默认使用移植内核

    void setState(ServerState s);
};
