#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QByteArray>
#include <QVector>
#include <QMap>
#include <QMutex>
#include "models/simu61850_model.h"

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

    explicit Iec61850Server(QObject *parent = nullptr);
    ~Iec61850Server() override;

    /// 设置点表模型
    void setPointModel(Simu61850Model *model);

    /// 启动/停止服务
    bool startServer(const QString &ip, int port);
    void stopServer();

    /// 状态查询
    ServerState state() const { return m_state; }
    bool isRunning() const { return m_state == Running; }
    int clientCount() const { return m_clients.size(); }
    quint32 reportCount() const { return m_reportCount; }
    quint32 gooseCount() const { return m_gooseCount; }

signals:
    void stateChanged(Iec61850Server::ServerState state);
    void clientConnected(const QString &ip);
    void clientDisconnected(const QString &ip);
    void eventOccurred(const QString &event);
    void errorOccurred(const QString &errorString);
    void reportSent(const QString &ied, const QString &ref);
    void gooseSent(const QString &ied, const QString &ref);

public slots:
    /// 当模型数据变化时，发送 Report 给所有在线 Client
    void onDataChanged(const QString &ied, const QString &ref,
                       const QVariant &value, quint8 quality);

private slots:
    void onNewConnection();
    void onClientReadyRead();
    void onClientDisconnected();

private:
    void processPdu(QTcpSocket *client, const QByteArray &pdu, quint8 pduType);
    void handleMmsAssociate(QTcpSocket *client, const QByteArray &pdu);
    void handleMmsRead(QTcpSocket *client, const QByteArray &pdu, int invokeId);
    void handleMmsWrite(QTcpSocket *client, const QByteArray &pdu, int invokeId);
    void sendMmsResponse(QTcpSocket *client, quint32 invokeId, const QByteArray &payload);
    void sendReport(const QString &ied, const QString &ref,
                    const QVariant &value, quint8 quality);

    // 简化的 BER 编解码
    QByteArray berEncodeObjectHandle(const QString &domain, const QString &name);
    QByteArray berEncodeData(const QVariant &value);
    QByteArray berEncodeVisibleString(const QString &s);
    QByteArray berEncodeUnsigned(int val);
    QByteArray berEncodeInteger(int val);
    QByteArray berEncodeBoolean(bool val);

    QTcpServer *m_server = nullptr;
    Simu61850Model *m_pointModel = nullptr;
    QVector<QTcpSocket *> m_clients;
    QMap<QTcpSocket *, QByteArray> m_recvBuffers;  // 每客户端TCP接收缓冲区
    ServerState m_state = Stopped;
    quint32 m_reportCount = 0;
    quint32 m_gooseCount = 0;
    QMutex m_mutex;

    void setState(ServerState s);
};
