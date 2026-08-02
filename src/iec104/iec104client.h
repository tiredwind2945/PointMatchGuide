#pragma once

#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QDateTime>

/// IEC 60870-5-104 客户端（模拟调度主站）
class Iec104Client : public QObject
{
    Q_OBJECT
public:
    enum ConnState { Disconnected, Connecting, Connected };
    Q_ENUM(ConnState)

    explicit Iec104Client(QObject *parent = nullptr);

    // 连接管理
    void connectTo(const QString &ip, int port);
    void disconnect();
    void reconnect();

    // 104 操作命令
    void sendGeneralInterrogation(quint8 asdu = 1);
    void sendClockSync(quint8 asdu = 1);
    void sendTestFrame();
    void sendLinkReset();

    // 遥信遥测手动发送
    void sendYX(quint16 ioa, bool on, quint8 asdu = 1);
    void sendYC(quint16 ioa, float value, quint8 asdu = 1);

    // 遥控（close=true 表示控合，false 表示控分）
    void sendRemoteSelect(quint16 ioa, bool close = false, quint8 asdu = 1);
    void sendRemoteExecute(quint16 ioa, bool close = false, quint8 asdu = 1);
    void sendRemoteCancel(quint16 ioa, quint8 asdu = 1);

    // 遥调（短浮点设定命令，select=true 表示预置/选择，false 表示执行）
    void sendSetpointCommand(quint16 ioa, float value, bool select, quint8 asdu = 1);

    // 状态查询
    ConnState state() const { return m_state; }
    bool isConnected() const { return m_state == Connected; }
    quint32 txCount() const { return m_txCount; }
    quint32 rxCount() const { return m_rxCount; }
    qint64 onlineSeconds() const;
    QString lastError() const { return m_lastError; }

signals:
    void stateChanged(Iec104Client::ConnState state);
    void errorOccurred(const QString &errorString);
    void frameSent(const QByteArray &raw);
    void frameReceived(const QByteArray &raw);

    // 遥信遥测接收（总召或自发；ts 为帧内 CP56Time2a 时标，无时标类型时无效）
    void yxDataReceived(quint32 ioa, bool value, quint8 quality,
                        const QDateTime &ts = {});

    void ycDataReceived(quint32 ioa, float value, quint8 quality,
                        const QDateTime &ts = {});
    // 总召流程
    void generalInterrogationStarted();
    void generalInterrogationComplete();

    // 日志
    void eventOccurred(const QString &event);

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void onSocketError(QAbstractSocket::SocketError error);

    void onT1Timeout();
    void onT3Timeout();
    void onReconnectTimeout();
    void onGITimeout();

private:
    // APCI / ASDU 处理
    void processApdu(const QByteArray &data);
    void handleUFrame(quint8 ctrl1);
    void handleIFrame(const QByteArray &asdu);
    void handleSFrame(quint16 recvSeq);

    // 帧发送
    void sendStartDTAct();
    void sendStartDTCon();
    void sendUFrame(quint8 ctrl1);
    void sendIFrame(const QByteArray &asdu);
    void sendSFrame();
    QByteArray buildApdu(const QByteArray &asdu);

    void setState(ConnState s);
    void reset();

    QTcpSocket *m_socket = nullptr;

    // 协议定时器
    QTimer m_t1;  // I帧确认超时
    QTimer m_t3;  // 链路空闲测试
    QTimer m_reconnectTimer;
    QTimer m_giTimer; // 总召超时

    // 序列号
    quint16 m_sendSeq = 0;
    quint16 m_recvSeq = 0;

    // 状态
    ConnState m_state = Disconnected;
    bool m_startdtConfirmed = false;
    bool m_linkResetPending = false;
    bool m_userDisconnect = false;   // 用户主动断开（不触发自动重连）

    // 统计
    quint32 m_txCount = 0;
    quint32 m_rxCount = 0;
    QDateTime m_connectTime;

    // 连接参数
    QString m_remoteIp;
    int m_remotePort = 2404;
    QString m_lastError;

    // TCP 接收缓冲（处理粘包/拆包）
    QByteArray m_recvBuffer;
};
