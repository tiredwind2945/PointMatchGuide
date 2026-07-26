#include "iec104connection.h"
#include "iec104defs.h"
#include "models/simu104_model.h"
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

    // T2：延迟发送 S 帧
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

void Iec104Connection::setPointModel(Simu104Model *model)
{
    m_pointModel = model;
}

/* ================= Socket ================= */

void Iec104Connection::onReadyRead()
{
    // 追加到缓冲区，循环提取完整 APDU（处理粘包）
    m_recvBuffer.append(m_socket->readAll());
    m_t3.start();

    while (m_recvBuffer.size() >= 6) {
        if (static_cast<quint8>(m_recvBuffer.at(0)) != 0x68) {
            m_recvBuffer.clear();
            return;
        }

        quint8 apduLen = static_cast<quint8>(m_recvBuffer.at(1));
        if (apduLen < 4)
            return;

        int totalLen = apduLen + 2;
        if (m_recvBuffer.size() < totalLen)
            return; // 数据不足，等下次

        QByteArray frame = m_recvBuffer.left(totalLen);
        m_recvBuffer.remove(0, totalLen);

        processApdu(frame);
    }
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

    quint8 ctrl1 = static_cast<quint8>(data.at(2));

    // U-frame: bit0=1, bit1=1
    if ((ctrl1 & 0x03) == 0x03) {
        if (ctrl1 == 0x07) {          // STARTDT act
            sendUStartDTCon();
        } else if (ctrl1 == 0x43) {   // TESTFR act
            sendTestFR();
        }
        return;
    }

    // S-frame: bit0=1, bit1=0
    if ((ctrl1 & 0x03) == 0x01) {
        m_t1.stop();
        return;
    }

    // I-frame: bit0=0
    if ((ctrl1 & 0x01) == 0x00) {
        // 更新接收序列号
        quint16 recvSeq = static_cast<quint16>(
            static_cast<quint8>(data.at(4))
            | (static_cast<quint8>(data.at(5)) << 8)) >> 1;
        m_recvSeq = recvSeq + 1;

        quint8 apduLen = static_cast<quint8>(data.at(1));
        QByteArray asdu = data.mid(6, apduLen - 4);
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

void Iec104Connection::sendSFrame()
{
    QByteArray a;
    a.append(char(0x68));
    a.append(char(0x04));
    a.append(char(0x01));
    a.append(char(0x00));

    quint16 recv = m_recvSeq << 1;
    a.append(char(recv & 0xFF));
    a.append(char((recv >> 8) & 0xFF));

    m_socket->write(a);
}

/* ================= 遥信/遥测帧 ================= */

void Iec104Connection::sendSingleYX(quint16 ioa, bool spi, quint8 asduAddr)
{
    QByteArray a;
    a.append(char(M_SP_NA_1));       // TI
    a.append(char(1));               // VSQ
    a.append(char(COT_INTROGEN));    // COT: 总召响应
    a.append(char(0));
    a.append(char(asduAddr));        // ASDU 公共地址
    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char(0));
    a.append(char(spi ? 1 : 0));    // SPI
    a.append(char(0));              // QDS: 品质描述符

    sendIFrame(a);
}

void Iec104Connection::sendNormalizedYC(quint16 ioa, qint16 nva, quint8 asduAddr)
{
    QByteArray a;
    a.append(char(M_ME_NA_1));       // TI: 归一化遥测
    a.append(char(1));               // VSQ
    a.append(char(COT_INTROGEN));    // COT: 总召响应
    a.append(char(0));
    a.append(char(asduAddr));        // ASDU 公共地址
    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char(0));
    a.append(char(nva & 0xFF));
    a.append(char((nva >> 8) & 0xFF));
    a.append(char(0));              // QDS: 品质

    sendIFrame(a);
}

/* ================= 总召 ================= */

void Iec104Connection::sendTotalCallConfirm()
{
    QByteArray a;
    a.append(char(C_IC_NA_1));         // TI
    a.append(char(1));                  // VSQ
    a.append(char(COT_ACT_CON));       // COT: 激活确认
    a.append(char(0));
    a.append(char(1));                  // ASDU 公共地址
    a.append(char(0));                  // IOA byte 0
    a.append(char(0));                  // IOA byte 1
    a.append(char(0));                  // IOA byte 2
    a.append(char(0x14));               // QOI = 20

    sendIFrame(a);
}

void Iec104Connection::sendTotalCallData()
{
    if (!m_pointModel) {
        // 无模型时发送占位数据
        for (int i = 1; i <= 5; ++i)
            sendSingleYX(static_cast<quint16>(i), i % 2, 1);
        return;
    }

    for (int i = 0; i < m_pointModel->pointCount(); ++i) {
        const auto &pt = m_pointModel->pointAt(i);
        if (pt.pointType == 1) {
            bool spi = (pt.currentValue == "合");
            sendSingleYX(static_cast<quint16>(pt.ioa), spi, 1);
        }
    }
}

void Iec104Connection::sendMeasuredValues()
{
    if (!m_pointModel) {
        // 无模型时发送占位数据
        for (int i = 1; i <= 3; ++i)
            sendNormalizedYC(static_cast<quint16>(i), static_cast<qint16>(100 * i), 1);
        return;
    }

    for (int i = 0; i < m_pointModel->pointCount(); ++i) {
        const auto &pt = m_pointModel->pointAt(i);
        if (pt.pointType == 2) {
            qint16 nva = static_cast<qint16>(pt.currentValue.toFloat());
            sendNormalizedYC(static_cast<quint16>(pt.ioa), nva, 1);
        }
    }
}

void Iec104Connection::sendTotalCallEnd()
{
    QByteArray a;
    a.append(char(C_IC_NA_1));         // TI
    a.append(char(1));                  // VSQ
    a.append(char(COT_ACT_TERM));      // COT: 激活终止
    a.append(char(0));
    a.append(char(1));                  // ASDU 公共地址
    a.append(char(0));                  // IOA byte 0
    a.append(char(0));                  // IOA byte 1
    a.append(char(0));                  // IOA byte 2
    a.append(char(0x14));               // QOI = 20

    sendIFrame(a);
}

/* ================= 遥控 ================= */

void Iec104Connection::handleRemoteControl(const QByteArray &asdu)
{
    // C_SC_NA_1 ASDU: [0]TI [1]VSQ [2]COT [3]AddrH [4]AddrL [5]IOA0 [6]IOA1 [7]IOA2 [8]SCO
    if (asdu.size() < 9)
        return;

    quint16 ioa =
        static_cast<quint8>(asdu.at(5)) |
        (static_cast<quint8>(asdu.at(6)) << 8);

    quint8 sco = static_cast<quint8>(asdu.at(8));
    bool select = sco & 0x80;

    sendControlConfirm(ioa, select);
}

void Iec104Connection::sendControlConfirm(quint16 ioa, bool select)
{
    QByteArray a;
    a.append(char(C_SC_NA_1));
    a.append(char(1));
    a.append(char(COT_ACT_CON));   // 选择和执行均回复激活确认
    a.append(char(0));
    a.append(char(1));

    a.append(char(ioa & 0xFF));          // IOA byte 0
    a.append(char((ioa >> 8) & 0xFF));   // IOA byte 1
    a.append(char(0));                   // IOA byte 2

    a.append(char(select ? 0x80 : 0x00)); // SCO

    sendIFrame(a);
}

/* ================= 对时 ================= */

void Iec104Connection::handleTimeSync(const QByteArray &asdu)
{
    qDebug() << "RX Time Sync";

    // 回复对时确认：原帧原样返回，COT 改为 ACT_CON
    if (asdu.size() < 15)
        return;

    QByteArray a = asdu;
    a[2] = char(COT_ACT_CON);

    sendIFrame(a);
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
    sendSFrame();
}

void Iec104Connection::onT3Timeout()
{
    sendTestFR();
}
