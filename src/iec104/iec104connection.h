#pragma once

#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include "iec104defs.h"

class Simu104Model;

/// IEC 104 服务端单连接处理
class Iec104Connection : public QObject
{
    Q_OBJECT
public:
    explicit Iec104Connection(QTcpSocket *socket, QObject *parent = nullptr);

    /// 设置点表模型，总召时从模型读取数据
    void setPointModel(Simu104Model *model);

signals:
    void disconnected();

private slots:
    void onReadyRead();
    void onSocketDisconnected();

    void onT1Timeout();
    void onT2Timeout();
    void onT3Timeout();

private:
    // APCI / ASDU
    void processApdu(const QByteArray &data);
    void handleAsdu(const QByteArray &asdu);

    // Frame send
    void sendIFrame(const QByteArray &asdu);
    void sendSFrame();
    void sendUStartDTCon();
    void sendTestFR();

    // 总召
    void sendTotalCallConfirm();
    void sendTotalCallData();
    void sendMeasuredValues();
    void sendTotalCallEnd();

    // 遥控
    void handleRemoteControl(const QByteArray &asdu);
    void sendControlConfirm(quint16 ioa, bool select);

    // 对时
    void handleTimeSync(const QByteArray &asdu);

    // 发送单点遥信帧
    void sendSingleYX(quint16 ioa, bool spi, quint8 asduAddr);
    // 发送归一化遥测帧
    void sendNormalizedYC(quint16 ioa, qint16 nva, quint8 asduAddr);

private:
    QTcpSocket *m_socket = nullptr;
    Simu104Model *m_pointModel = nullptr;

    QTimer m_t1;
    QTimer m_t2;
    QTimer m_t3;

    quint16 m_sendSeq = 0;
    quint16 m_recvSeq = 0;

    QByteArray m_recvBuffer;
};
