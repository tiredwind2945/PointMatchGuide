#pragma once

#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QtGlobal>

// ================= IEC104 常量 =================

// Type Identification
constexpr quint8 M_SP_NA_1 = 1;    // 单点遥信
constexpr quint8 M_ME_NA_1 = 9;    // 归一化遥测
constexpr quint8 C_SC_NA_1 = 45;   // 单点遥控
constexpr quint8 C_IC_NA_1 = 100;  // 总召
constexpr quint8 C_CS_NA_1 = 103;  // 对时

// Cause of Transmission
constexpr quint8 COT_SPONT    = 3;
constexpr quint8 COT_ACT      = 6;
constexpr quint8 COT_ACT_CON  = 7;
constexpr quint8 COT_ACT_TERM = 10;
constexpr quint8 COT_INTROGEN = 20;

// ================= 类定义 =================

class Iec104Connection : public QObject
{
    Q_OBJECT
public:
    explicit Iec104Connection(QTcpSocket *socket, QObject *parent = nullptr);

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

private:
    QTcpSocket *m_socket = nullptr;

    QTimer m_t1;
    QTimer m_t2;
    QTimer m_t3;

    quint16 m_sendSeq = 0;
    quint16 m_recvSeq = 0;
};
