#include "iec104connection.h"
#include <QDebug>

/* ================= 构造 ================= */

Iec104Connection::Iec104Connection(QTcpSocket *socket, QObject *parent)
    : QObject(parent), m_socket(socket)
{
    connect(m_socket, &QTcpSocket::readyRead,
            this, &Iec104Connection::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected,
            this, &Iec104Connection::onSocketDisconnected);

    // T1：I帧确认超时
    m_t1.setInterval(15000);
    m_t1.setSingleShot(true);
    connect(&m_t1, &QTimer::timeout,
            this, &Iec104Connection::onT1Timeout);

    // T2：延迟发送 S 帧（此处简化）
    m_t2.setInterval(10000);
    m_t2.setSingleShot(true);
    connect(&m_t2, &QTimer::timeout,
            this, &Iec104Connection::onT2Timeout);

    // T3：链路空闲测试
    m_t3.setInterval(20000);
    connect(&m_t3, &QTimer::timeout,
            this, &Iec104Connection::onT3Timeout);
    m_t3.start();
}

/* ================= Socket ================= */

void Iec104Connection::onReadyRead()
{
    QByteArray data = m_socket->readAll();
    m_t3.start();
    processApdu(data);
}

void Iec104Connection::onSocketDisconnected()
{
    emit disconnected();
}

/* ================= APCI ================= */

void Iec104Connection::processApdu(const QByteArray &data)
{
    if (data.size() < 6)
        return;

    quint8 ctrl = static_cast<quint8>(data.at(2));

    // U-frame
    if (ctrl == 0x07) {          // STARTDT act
        sendUStartDTCon();
        return;
    }
    if (ctrl == 0x43) {          // TESTFR act
        sendTestFR();
        return;
    }

    // I-frame
    if ((ctrl & 0x01) == 0x00) {
        QByteArray asdu = data.mid(6);
        handleAsdu(asdu);
        m_t2.start();
    }
}

/* ================= ASDU ================= */

void Iec104Connection::handleAsdu(const QByteArray &asdu)
{
    if (asdu.size() < 6)
        return;

    quint8 type = static_cast<quint8>(asdu.at(0));
    quint8 cot  = static_cast<quint8>(asdu.at(2)) & 0x3F;

    if (type == C_IC_NA_1 && cot == COT_ACT) {
        qDebug() << "RX Total Call";
        sendTotalCallConfirm();
        sendTotalCallData();
        sendMeasuredValues();
        sendTotalCallEnd();
    }
    else if (type == C_SC_NA_1) {
        handleRemoteControl(asdu);
    }
    else if (type == C_CS_NA_1) {
        handleTimeSync(asdu);
    }
}

/* ================= I 帧发送 ================= */

void Iec104Connection::sendIFrame(const QByteArray &asdu)
{
    QByteArray apdu;
    apdu.append(char(0x68));
    apdu.append(char(asdu.size() + 4));

    quint16 send = m_sendSeq << 1;
    quint16 recv = m_recvSeq << 1;

    apdu.append(char(send & 0xFF));
    apdu.append(char((send >> 8) & 0xFF));
    apdu.append(char(recv & 0xFF));
    apdu.append(char((recv >> 8) & 0xFF));

    apdu.append(asdu);

    m_socket->write(apdu);
    m_sendSeq++;
    m_t1.start();
}

/* ================= 总召 ================= */

void Iec104Connection::sendTotalCallConfirm()
{
    QByteArray a;
    a.append(char(C_IC_NA_1));
    a.append(char(1));
    a.append(char(COT_ACT_CON));
    a.append(char(0));
    a.append(char(1));
    a.append(char(0));
    a.append(char(0x14)); // QOI = 20

    sendIFrame(a);
}

void Iec104Connection::sendTotalCallData()
{
    for (int i = 1; i <= 5; ++i) {
        QByteArray a;
        a.append(char(M_SP_NA_1));
        a.append(char(1));
        a.append(char(COT_INTROGEN));
        a.append(char(0));
        a.append(char(1));
        a.append(char(0));

        a.append(char(i & 0xFF));
        a.append(char(0));
        a.append(char(0));

        a.append(char(i % 2)); // SPI

        sendIFrame(a);
    }
}

void Iec104Connection::sendMeasuredValues()
{
    for (int i = 1; i <= 3; ++i) {
        QByteArray a;
        a.append(char(M_ME_NA_1));
        a.append(char(1));
        a.append(char(COT_INTROGEN));
        a.append(char(0));
        a.append(char(1));
        a.append(char(0));

        a.append(char(i & 0xFF));
        a.append(char(0));
        a.append(char(0));

        qint16 value = 100 * i;
        a.append(char(value & 0xFF));
        a.append(char((value >> 8) & 0xFF));
        a.append(char(0)); // QDS

        sendIFrame(a);
    }
}

void Iec104Connection::sendTotalCallEnd()
{
    QByteArray a;
    a.append(char(C_IC_NA_1));
    a.append(char(1));
    a.append(char(COT_ACT_TERM));
    a.append(char(0));
    a.append(char(1));
    a.append(char(0));
    a.append(char(0x14));

    sendIFrame(a);
}

/* ================= 遥控 ================= */

void Iec104Connection::handleRemoteControl(const QByteArray &asdu)
{
    if (asdu.size() < 10)
        return;

    quint16 ioa =
        static_cast<quint8>(asdu.at(6)) |
        (static_cast<quint8>(asdu.at(7)) << 8);

    quint8 sco = static_cast<quint8>(asdu.at(9));
    bool select = sco & 0x80;

    sendControlConfirm(ioa, select);
}

void Iec104Connection::sendControlConfirm(quint16 ioa, bool select)
{
    QByteArray a;
    a.append(char(C_SC_NA_1));
    a.append(char(1));
    a.append(char(select ? COT_ACT_CON : COT_ACT_TERM));
    a.append(char(0));
    a.append(char(1));
    a.append(char(0));

    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char(0));

    a.append(char(select ? 0x80 : 0x00));

    sendIFrame(a);
}

/* ================= 对时 ================= */

void Iec104Connection::handleTimeSync(const QByteArray &)
{
    qDebug() << "RX Time Sync";
}

/* ================= U 帧 ================= */

void Iec104Connection::sendUStartDTCon()
{
    QByteArray a;
    a.append(char(0x68));
    a.append(char(0x04));
    a.append(char(0x0B));
    a.append(char(0x00));
    a.append(char(0x00));
    a.append(char(0x00));
    m_socket->write(a);
}

void Iec104Connection::sendTestFR()
{
    QByteArray a;
    a.append(char(0x68));
    a.append(char(0x04));
    a.append(char(0x83));
    a.append(char(0x00));
    a.append(char(0x00));
    a.append(char(0x00));
    m_socket->write(a);
}

/* ================= 定时器 ================= */

void Iec104Connection::onT1Timeout()
{
    qDebug() << "T1 timeout, disconnect";
    m_socket->disconnectFromHost();
}

void Iec104Connection::onT2Timeout()
{
}

void Iec104Connection::onT3Timeout()
{
    sendTestFR();
}
