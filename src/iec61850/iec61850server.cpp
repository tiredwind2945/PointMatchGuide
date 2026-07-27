#include "iec61850server.h"
#include <QDebug>

// MMS PDU 类型常量 (ISO 9506-1)
// mms-confirmed-requestPDU  [0] => 0xA0
// mms-confirmed-responsePDU [1] => 0xA1
// mms-errorPDU             [2] => 0xA2
// mms-rejectPDU            [3] => 0xA3
// mms-unconfirmedPDU       [4] => 0xA4
static const quint8 MMS_CONFIRMED_REQUEST  = 0xA0;
static const quint8 MMS_CONFIRMED_RESPONSE = 0xA1;
static const quint8 MMS_ERROR              = 0xA2;
static const quint8 MMS_REJECT             = 0xA3;
static const quint8 MMS_UNCONFIRMED        = 0xA4;

// MMS 服务 ID
static const quint8 MMS_ASSOCIATE           = 0x01;
static const quint8 MMS_READ               = 0x05;
static const quint8 MMS_WRITE              = 0x06;
static const quint8 MMS_GET_VARIABLE_ACCESS = 0x0A;

Iec61850Server::Iec61850Server(QObject *parent)
    : QObject(parent)
{
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection,
            this, &Iec61850Server::onNewConnection);
}

Iec61850Server::~Iec61850Server()
{
    stopServer();
}

void Iec61850Server::setPointModel(Simu61850Model *model)
{
    m_pointModel = model;
}

// ================= 启动/停止 =================
bool Iec61850Server::startServer(const QString &ip, int port)
{
    if (m_state == Running) return true;

    setState(Starting);
    emit eventOccurred(QString("启动 61850 Server %1:%2 ...").arg(ip).arg(port));

    // 先关闭旧连接
    if (m_server->isListening())
        m_server->close();

    QHostAddress addr(ip);
    if (!m_server->listen(addr, port)) {
        setState(Stopped);
        QString err = QString("61850 Server 启动失败: %1").arg(m_server->errorString());
        emit eventOccurred(err);
        emit errorOccurred(err);
        return false;
    }

    setState(Running);
    emit eventOccurred("61850 Server 已启动，等待 Client 连接...");
    return true;
}

void Iec61850Server::stopServer()
{
    if (m_state == Stopped) return;

    // 关闭所有客户端连接
    for (auto *client : qAsConst(m_clients)) {
        client->disconnectFromHost();
        client->deleteLater();
    }
    m_clients.clear();
    m_recvBuffers.clear();

    m_server->close();
    setState(Stopped);
    emit eventOccurred("61850 Server 已停止");
}

// ================= BER 编解码辅助 =================

/// BER 长度编码，自动处理短格式(≤127)和长格式(>127)
static QByteArray berLengthEncode(int length)
{
    QByteArray result;
    if (length <= 127) {
        result.append(static_cast<char>(length));
    } else if (length <= 0xFF) {
        result.append(static_cast<char>(0x81));
        result.append(static_cast<char>(length));
    } else if (length <= 0xFFFF) {
        result.append(static_cast<char>(0x82));
        result.append(static_cast<char>((length >> 8) & 0xFF));
        result.append(static_cast<char>(length & 0xFF));
    } else {
        result.append(static_cast<char>(0x83));
        result.append(static_cast<char>((length >> 16) & 0xFF));
        result.append(static_cast<char>((length >> 8) & 0xFF));
        result.append(static_cast<char>(length & 0xFF));
    }
    return result;
}

/// BER 长度解码，返回 { consumedBytes, contentLength }
static QPair<int, int> berDecodeLength(const QByteArray &data, int offset)
{
    if (offset >= data.size()) return {0, -1};
    quint8 first = static_cast<quint8>(data.at(offset));
    if (first <= 127) {
        return {1, first};
    }
    int numOctets = first & 0x7F;
    if (numOctets <= 0 || numOctets > 4 || offset + 1 + numOctets > data.size())
        return {0, -1};
    int length = 0;
    for (int i = 0; i < numOctets; ++i)
        length = (length << 8) | static_cast<quint8>(data.at(offset + 1 + i));
    return {1 + numOctets, length};
}

/// 从 BER INTEGER TLV 中提取值，返回 { consumedBytes, intValue }
static QPair<int, int> extractBerInteger(const QByteArray &data, int offset)
{
    if (offset >= data.size()) return {0, 0};
    auto [lenConsumed, contentLen] = berDecodeLength(data, offset);
    if (lenConsumed <= 0 || contentLen <= 0) return {0, 0};
    int valueStart = offset + lenConsumed;
    if (valueStart + contentLen > data.size()) return {0, 0};
    int val = 0;
    for (int i = 0; i < contentLen; ++i)
        val = (val << 8) | static_cast<quint8>(data.at(valueStart + i));
    // 有符号扩展
    if (contentLen < 4 && contentLen > 0 &&
        (static_cast<quint8>(data.at(valueStart)) & 0x80))
        val |= (~0) << (contentLen * 8);
    return {lenConsumed + contentLen, val};
}

// ================= 连接处理 =================
void Iec61850Server::onNewConnection()
{
    while (m_server->hasPendingConnections()) {
        QTcpSocket *client = m_server->nextPendingConnection();
        {
            QMutexLocker lock(&m_mutex);
            m_clients.append(client);
            m_recvBuffers[client].reserve(4096);
        }

        connect(client, &QTcpSocket::readyRead,
                this, &Iec61850Server::onClientReadyRead);
        connect(client, &QTcpSocket::disconnected,
                this, &Iec61850Server::onClientDisconnected);

        QString ip = client->peerAddress().toString();
        emit clientConnected(ip);
        emit eventOccurred(QString("Client 连接: %1").arg(ip));
        qDebug() << "61850 Client connected:" << ip;
    }
}

void Iec61850Server::onClientReadyRead()
{
    auto *client = qobject_cast<QTcpSocket *>(sender());
    if (!client) return;

    // 追加到该客户端的接收缓冲区（处理 TCP 粘包/拆包）
    m_recvBuffers[client].append(client->readAll());

    // 循环解析：每次尝试解析一个完整 PDU
    QByteArray &buf = m_recvBuffers[client];
    while (!buf.isEmpty()) {
        quint8 pduType = static_cast<quint8>(buf.at(0));

        // 确定当前 PDU 的最小长度需求
        int minLen = 3;  // type + length(至少1字节) + 至少1字节内容
        if (buf.size() < minLen) break;  // 数据不足，等待更多

        // 解析 BER 长度
        int contentLen = 0;
        int lenBytes = 0;
        quint8 firstLenByte = static_cast<quint8>(buf.at(1));
        if (firstLenByte <= 127) {
            contentLen = firstLenByte;
            lenBytes = 1;
        } else {
            int numLenOctets = firstLenByte & 0x7F;
            if (numLenOctets == 0 || numLenOctets > 4) {
                qDebug() << "61850 Invalid BER length encoding";
                buf.clear();
                break;
            }
            if (buf.size() < 2 + numLenOctets) break;  // 长度字节不完整
            for (int i = 0; i < numLenOctets; ++i) {
                contentLen = (contentLen << 8) | static_cast<quint8>(buf.at(2 + i));
            }
            lenBytes = numLenOctets;
        }

        int totalPduLen = 1 + lenBytes + contentLen;  // type + length field + content
        if (buf.size() < totalPduLen) break;  // PDU 不完整，等待更多

        // 提取完整 PDU
        QByteArray pdu = buf.left(totalPduLen);
        buf.remove(0, totalPduLen);

        qDebug() << "61850 RX:" << pdu.size() << "bytes type:" << QString::number(pduType, 16);

        processPdu(client, pdu, pduType);
    }
}

void Iec61850Server::processPdu(QTcpSocket *client, const QByteArray &pdu, quint8 pduType)
{
    if (pduType == MMS_CONFIRMED_REQUEST) {
        // pdu: [type(1)] [BER-length] [invokeId-TLV] [serviceId(1)] [payload...]
        // invokeId 紧跟在 BER 长度字段之后，是 BER INTEGER
        if (pdu.size() < 3) return;
        auto [lenBytes, contentLen] = berDecodeLength(pdu, 1);
        if (lenBytes <= 0) return;

        int invokeIdOffset = 1 + lenBytes;
        auto [idConsumed, invokeId] = extractBerInteger(pdu, invokeIdOffset);
        if (idConsumed <= 0) return;

        int serviceOffset = invokeIdOffset + idConsumed;
        if (serviceOffset >= pdu.size()) return;
        quint8 serviceId = static_cast<quint8>(pdu.at(serviceOffset));

        switch (serviceId) {
        case MMS_ASSOCIATE:
            handleMmsAssociate(client, pdu);
            break;
        case MMS_READ:
            handleMmsRead(client, pdu, invokeId);
            break;
        case MMS_WRITE:
            handleMmsWrite(client, pdu, invokeId);
            break;
        default:
            qDebug() << "61850 Unknown MMS service:" << serviceId;
            break;
        }
    }
    // ACSE Associate Request
    else if (pduType == 0x61 || pduType == 0x62) {
        handleMmsAssociate(client, pdu);
    }
    else {
        qDebug() << "61850 Unknown PDU type:" << QString::number(pduType, 16);
    }
}

void Iec61850Server::onClientDisconnected()
{
    auto *client = qobject_cast<QTcpSocket *>(sender());
    if (!client) return;

    QString ip = client->peerAddress().toString();
    {
        QMutexLocker lock(&m_mutex);
        m_clients.removeOne(client);
        m_recvBuffers.remove(client);
    }
    client->deleteLater();

    emit clientDisconnected(ip);
    emit eventOccurred(QString("Client 断开: %1").arg(ip));
}

// ================= MMS 服务处理 =================
void Iec61850Server::handleMmsAssociate(QTcpSocket *client, const QByteArray &pdu)
{
    Q_UNUSED(pdu);
    // MMS Association Response (简化版)
    // [0xA1] [length] [result(0)] [presentation-context-ID(1)]
    QByteArray payload;
    payload.append(char(0x00));  // associate-result: accepted
    payload.append(char(0x01));  // presentation-context-ID

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));  // 0xA1
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    client->write(resp);

    emit eventOccurred("MMS Association 建立");
}

void Iec61850Server::handleMmsRead(QTcpSocket *client, const QByteArray &pdu, int invokeId)
{
    Q_UNUSED(pdu);
    // MMS Read Response:
    // [0xA1] [length] [invokeId-TLV] [service(0x05)] [success(0)] [list-of-data...]
    QByteArray payload;

    // invokeId (BER INTEGER)
    if (invokeId >= 0 && invokeId <= 127)
        payload.append(static_cast<char>(0x02));
    else
        payload.append(static_cast<char>(0x02));  // 2 bytes if needed
    if (invokeId <= 127 && invokeId >= 0) {
        payload.append(char(0x01));
        payload.append(static_cast<char>(invokeId));
    } else {
        payload.append(char(0x02));
        payload.append(static_cast<char>((invokeId >> 8) & 0xFF));
        payload.append(static_cast<char>(invokeId & 0xFF));
    }

    // service response: read (0x05) + success (0x00)
    payload.append(char(MMS_READ));
    payload.append(char(0x00));  // success

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    client->write(resp);
}

void Iec61850Server::handleMmsWrite(QTcpSocket *client, const QByteArray &pdu, int invokeId)
{
    Q_UNUSED(pdu);
    // MMS Write Response: [0xA1] [length] [invokeId-TLV] [service(0x06)] [success(0)]
    QByteArray payload;

    // invokeId
    if (invokeId <= 127 && invokeId >= 0) {
        payload.append(char(0x02));
        payload.append(char(0x01));
        payload.append(static_cast<char>(invokeId));
    } else {
        payload.append(char(0x02));
        payload.append(char(0x02));
        payload.append(static_cast<char>((invokeId >> 8) & 0xFF));
        payload.append(static_cast<char>(invokeId & 0xFF));
    }

    // service response: write (0x06) + success (0x00)
    payload.append(char(MMS_WRITE));
    payload.append(char(0x00));  // success

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    client->write(resp);
}

// ================= Report 发送 =================
void Iec61850Server::onDataChanged(const QString &ied, const QString &ref,
                                   const QVariant &value, quint8 quality)
{
    if (m_state != Running || m_clients.isEmpty()) return;

    sendReport(ied, ref, value, quality);
}

void Iec61850Server::sendReport(const QString &ied, const QString &ref,
                                const QVariant &value, quint8 quality)
{
    Q_UNUSED(quality);

    // 构造简化版 Report PDU
    // 实际 IEC 61850 Report 使用 MMS Unconfirmed PDU + Report 类型
    QByteArray report;

    // MMS Unconfirmed PDU
    report.append(char(MMS_UNCONFIRMED));

    // unconfirmed-service (Report-TypeID + payload)
    QByteArray payload;

    // Report-TypeID
    payload.append(char(0x00));

    // IED 名称 (VisibleString)
    QByteArray iedBytes = ied.toUtf8();
    payload.append(char(0x1A));
    payload.append(berLengthEncode(iedBytes.size()));
    payload.append(iedBytes);

    // Reference (VisibleString)
    QByteArray refBytes = ref.toUtf8();
    payload.append(char(0x1A));
    payload.append(berLengthEncode(refBytes.size()));
    payload.append(refBytes);

    // 数据值
    int typeId = value.userType();
    if (typeId == QMetaType::Bool) {
        payload.append(char(0x83));  // MMS Boolean
        payload.append(char(0x01));
        payload.append(value.toBool() ? char(0x01) : char(0x00));
    } else if (typeId == QMetaType::Double || typeId == QMetaType::Int
               || typeId == QMetaType::Float || typeId == QMetaType::LongLong) {
        payload.append(char(0x84));  // MMS Integer
        qint32 intVal = static_cast<qint32>(value.toDouble());
        // BER Integer: 带符号编码，至少1字节
        QByteArray intBuf;
        if (intVal >= -128 && intVal <= 127) {
            intBuf.append(static_cast<char>(intVal & 0xFF));
        } else if (intVal >= -32768 && intVal <= 32767) {
            intBuf.append(static_cast<char>((intVal >> 8) & 0xFF));
            intBuf.append(static_cast<char>(intVal & 0xFF));
        } else {
            intBuf.append(static_cast<char>((intVal >> 24) & 0xFF));
            intBuf.append(static_cast<char>((intVal >> 16) & 0xFF));
            intBuf.append(static_cast<char>((intVal >> 8) & 0xFF));
            intBuf.append(static_cast<char>(intVal & 0xFF));
        }
        payload.append(berLengthEncode(intBuf.size()));
        payload.append(intBuf);
    } else if (typeId == QMetaType::QString) {
        // 字符串类型走 VisibleString
        QByteArray strBytes = value.toString().toUtf8();
        payload.append(char(0x1A));
        payload.append(berLengthEncode(strBytes.size()));
        payload.append(strBytes);
    }

    // 编码 PDU 长度 + 组装完整 PDU
    report.append(berLengthEncode(payload.size()));
    report.append(payload);

    // 发送给所有在线客户端
    QMutexLocker lock(&m_mutex);
    for (auto *client : qAsConst(m_clients)) {
        if (client->state() == QAbstractSocket::ConnectedState) {
            client->write(report);
        }
    }

    m_reportCount++;
    emit reportSent(ied, ref);
}

QByteArray Iec61850Server::berEncodeVisibleString(const QString &s)
{
    QByteArray bytes = s.toUtf8();
    QByteArray result;
    result.append(char(0x1A));
    result.append(berLengthEncode(bytes.size()));
    result.append(bytes);
    return result;
}

QByteArray Iec61850Server::berEncodeUnsigned(int val)
{
    QByteArray result;
    result.append(char(0x84));
    QByteArray valBuf;
    if (val <= 0xFF) {
        valBuf.append(static_cast<char>(val & 0xFF));
    } else if (val <= 0xFFFF) {
        valBuf.append(static_cast<char>((val >> 8) & 0xFF));
        valBuf.append(static_cast<char>(val & 0xFF));
    } else {
        valBuf.append(static_cast<char>((val >> 24) & 0xFF));
        valBuf.append(static_cast<char>((val >> 16) & 0xFF));
        valBuf.append(static_cast<char>((val >> 8) & 0xFF));
        valBuf.append(static_cast<char>(val & 0xFF));
    }
    result.append(berLengthEncode(valBuf.size()));
    result.append(valBuf);
    return result;
}

QByteArray Iec61850Server::berEncodeInteger(int val)
{
    QByteArray result;
    result.append(char(0x85));
    QByteArray valBuf;
    if (val >= -128 && val <= 127) {
        valBuf.append(static_cast<char>(val & 0xFF));
    } else if (val >= -32768 && val <= 32767) {
        valBuf.append(static_cast<char>((val >> 8) & 0xFF));
        valBuf.append(static_cast<char>(val & 0xFF));
    } else {
        valBuf.append(static_cast<char>((val >> 24) & 0xFF));
        valBuf.append(static_cast<char>((val >> 16) & 0xFF));
        valBuf.append(static_cast<char>((val >> 8) & 0xFF));
        valBuf.append(static_cast<char>(val & 0xFF));
    }
    result.append(berLengthEncode(valBuf.size()));
    result.append(valBuf);
    return result;
}

QByteArray Iec61850Server::berEncodeBoolean(bool val)
{
    QByteArray result;
    result.append(char(0x83));
    result.append(char(0x01));
    result.append(val ? char(0xFF) : char(0x00));
    return result;
}

// ================= 状态管理 =================
void Iec61850Server::setState(ServerState s)
{
    if (m_state == s) return;
    m_state = s;
    emit stateChanged(s);
}
