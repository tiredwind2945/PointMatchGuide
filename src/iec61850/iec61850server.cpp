#include "iec61850server.h"
#include "logging/logcategories.h"
#include "include/network_helper.h"
#include "privport.h"
#include <QDebug>
#include <QTimer>
#include <QMutexLocker>
#include <QRandomGenerator>
#include <cstring>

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

// MMS 初始化请求/响应 (ISO 9506-6, 由 MMSp 编码)
static const quint8 MMS_INITIATE_REQUEST  = 0x08;
static const quint8 MMS_INITIATE_RESPONSE = 0x09;

// 部分厂商主站的私有关联帧：整段 ACSE AARQ + MMS initiate 嵌套在 0D <len> 头内
static const quint8 PRIVATE_ASSOC_FRAME = 0x0D;
static const quint8 PRIVATE_ACCEPT_FRAME = 0x0E;   // COSP ACCEPT SPDU
static const quint8 PRIVATE_DATA_FRAME = 0x19;

// TPKT (RFC 1006) / COTP (ISO 8073) 常量
static const quint8 TPKT_VERSION          = 0x03;
static const quint8 COTP_CONNECT_REQUEST  = 0xE0;
static const quint8 COTP_CONNECT_CONFIRM  = 0xD0;
static const quint8 COTP_DATA             = 0xF0;   // TPDU 头(1) + 4 字节 EOT/TPDU 号
static const quint8 COTP_DATA_LEN         = 0x02;   // 5 字节 COTP 头(短格式 0x02)
static const quint8 COTP_DISCONNECT       = 0x80;

// ACSE 应用上下文 OID (MMS):
// { iso(1) identified-organization(3) icd(10) mms(3) mms-app(0) amd1(1) }
static const QByteArray MMS_APP_CONTEXT_OID = QByteArray::fromHex("0605284AA20203");

Iec61850Server::Iec61850Server(QObject *parent)
    : QObject(parent)
{
    // 移植内核后端（simu61850：P6 模型 + MMSLite 栈）
    m_ported = new Ported61850Server(this);
    connect(m_ported, &Ported61850Server::clientConnected,
            this, &Iec61850Server::clientConnected);
    connect(m_ported, &Ported61850Server::clientDisconnected,
            this, &Iec61850Server::clientDisconnected);
    connect(m_ported, &Ported61850Server::eventOccurred,
            this, &Iec61850Server::eventOccurred);
    connect(m_ported, &Ported61850Server::errorOccurred,
            this, &Iec61850Server::errorOccurred);
    connect(m_ported, &Ported61850Server::reportSent,
            this, &Iec61850Server::reportSent);
    connect(m_ported, &Ported61850Server::mmsWriteReceived,
            this, &Iec61850Server::mmsWriteReceived);
    // 两个枚举值一一对应（Stopped/Starting/Running），经 lambda 转换转发
    connect(m_ported, &Ported61850Server::stateChanged, this,
            [this](Ported61850Server::ServerState s) {
                emit stateChanged(static_cast<Iec61850Server::ServerState>(s));
            });

    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection,
            this, &Iec61850Server::onNewConnection);

    // 上报队列合并定时器：同一事件循环内的多次数据变化合并为一次发送
    m_reportFlushTimer.setSingleShot(true);
    m_reportFlushTimer.setInterval(0);
    connect(&m_reportFlushTimer, &QTimer::timeout,
            this, &Iec61850Server::flushReportQueue);
}

Iec61850Server::~Iec61850Server()
{
    stopServer();
}

void Iec61850Server::setPointModel(Simu61850Model *model)
{
    m_pointModel = model;
    m_ported->setPointModel(model);
}

void Iec61850Server::setScdFile(const QString &path)
{
    m_ported->setScdFile(path);
}

// ================= 启动/停止 =================
bool Iec61850Server::startServer(const QString &ip, int port, QString *errMsg)
{
    if (m_backend == BackendPorted)
        return m_ported->startServer(ip, port, errMsg);

    if (m_state == Running) return true;

    setState(Starting);
    emit eventOccurred(QString("启动 61850 Server %1:%2 ...").arg(ip).arg(port));

    // 先关闭旧连接
    if (m_server->isListening())
        m_server->close();

    QHostAddress addr(ip);
    if (m_server->listen(addr, port)) {
        setState(Running);
        emit eventOccurred("61850 Server 已启动，等待 Client 连接...");
        return true;
    }

    // 原始失败原因
    QString detail = m_server->errorString();
    const bool addressInUse = m_server->serverError() == QAbstractSocket::AddressInUseError;

    // 特权端口(<1024)、非占用、非 root 权限不足 → 自动 pkexec 提权绑定并接管监听 fd
    const bool needPrivilege =
#ifndef Q_OS_WIN
            port > 0 && port < 1024 && !addressInUse
            && !WISCOM::NETWORK::isRoot();
#else
            false;
#endif
    if (needPrivilege) {
        emit eventOccurred(QString("端口 %1 为特权端口，正在请求授权提权绑定...").arg(port));
        QString privErr;
        const qintptr fd = PrivPort::bindPrivilegedPort(ip, static_cast<quint16>(port), &privErr);
        if (fd > 0 && adoptListeningFd(fd))
            return true;   // 提权成功后已接管监听 fd

        detail = QString("端口 %1 特权绑定提权失败：%2")
                     .arg(port).arg(privErr.isEmpty() ? m_server->errorString() : privErr);
    } else if (addressInUse) {
        detail = QString("端口 %1 已被占用。").arg(port);
    } else if (port > 0 && port < 1024) {
        detail = QString("端口 %1 为特权端口(<1024)，当前权限不足（%2）。"
                         "请以管理员/root 运行，或在网络配置中改用 1024 以上端口。")
                     .arg(port).arg(m_server->errorString());
    }

    setState(Stopped);
    const QString err = QString("61850 Server 启动失败: %1")
                            .arg(detail.isEmpty() ? m_server->errorString() : detail);
    if (errMsg) *errMsg = err;
    emit eventOccurred(err);
    emit errorOccurred(err);
    return false;
}

bool Iec61850Server::adoptListeningFd(qintptr socketDescriptor)
{
    // 移植内核由 MMSLite 栈自管监听 socket，不支持接管外部 fd（仅 Legacy 可用）
    if (m_backend == BackendPorted) {
        Q_UNUSED(socketDescriptor);
        emit errorOccurred("Ported 后端不支持接管监听句柄（特权端口场景请切换 Legacy）");
        return false;
    }
#ifdef Q_OS_WIN
    Q_UNUSED(socketDescriptor);
    return false;
#else
    if (m_state == Running)
        return true;
    if (m_server->isListening())
        m_server->close();
    if (!m_server->setSocketDescriptor(socketDescriptor)) {
        setState(Stopped);
        emit errorOccurred("61850 Server 接管监听句柄失败");
        return false;
    }
    setState(Running);
    emit eventOccurred(QString("61850 Server 已通过提权启动(端口 %1)，等待 Client 连接...")
                       .arg(m_server->serverPort()));
    return true;
#endif
}

void Iec61850Server::stopServer()
{
    if (m_backend == BackendPorted) {
        m_ported->stopServer();
        return;
    }
    if (m_state == Stopped) return;

    // 丢弃未发送的上报队列，停止合并定时器
    m_reportFlushTimer.stop();
    m_reportQueue.clear();

    // 关闭所有客户端连接
    for (auto *client : qAsConst(m_clients)) {
        client->disconnectFromHost();
        client->deleteLater();
    }
    m_clients.clear();
    m_recvBuffers.clear();
    m_tpktClients.clear();
    m_pendingChanges.clear();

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

// 将 QVariant 编码为标准 MMS Data 值 TLV (ISO 9506-2 Data ::= CHOICE)
// boolean [2]=0x82 / integer [4]=0x84 / floating-point [6]=0x86 / visible-string [8]=0x88
static QByteArray encodeMmsValue(const QVariant &value)
{
    QByteArray out;
    const int typeId = value.userType();

    if (typeId == QMetaType::Bool) {
        // MMS boolean [2]: 0x82 01 <0x01|0x00>
        out.append(char(0x82));
        out.append(char(0x01));
        out.append(value.toBool() ? char(0x01) : char(0x00));
    } else if (typeId == QMetaType::Double || typeId == QMetaType::Float) {
        // MMS floating-point [6]: FloatingPoint ::= SEQUENCE {
        //   format [0] IMPLICIT OCTET STRING, mantissa [2] IMPLICIT INTEGER }
        // IEEE754 binary32: format=8，mantissa=原始4字节
        const float fval = static_cast<float>(value.toDouble());
        quint32 raw;
        memcpy(&raw, &fval, sizeof(raw));
        QByteArray mantissa;
        mantissa.append(static_cast<char>((raw >> 24) & 0xFF));
        mantissa.append(static_cast<char>((raw >> 16) & 0xFF));
        mantissa.append(static_cast<char>((raw >> 8) & 0xFF));
        mantissa.append(static_cast<char>(raw & 0xFF));
        out.append(char(0x86));
        out.append(char(0x09));       // 内容长度: 01 01 08 02 04 + 4 = 9
        out.append(QByteArray::fromHex("0101080204"));
        out.append(mantissa);
    } else if (typeId == QMetaType::Int || typeId == QMetaType::LongLong) {
        // MMS integer [4]: 带符号 BER Integer
        out.append(char(0x84));
        qint32 intVal = static_cast<qint32>(value.toInt());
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
        out.append(berLengthEncode(intBuf.size()));
        out.append(intBuf);
    } else if (typeId == QMetaType::QString) {
        // MMS visible-string [8]: 0x88
        const QByteArray strBytes = value.toString().toUtf8();
        out.append(char(0x88));
        out.append(berLengthEncode(strBytes.size()));
        out.append(strBytes);
    }
    return out;
}

// BER INTEGER 编码 invokeId（1 或 2 字节，MMS Unsigned32）
static QByteArray encodeInvokeId(int invokeId)
{
    QByteArray out;
    out.append(char(0x02));
    if (invokeId >= 0 && invokeId <= 127) {
        out.append(char(0x01));
        out.append(static_cast<char>(invokeId));
    } else {
        out.append(char(0x02));
        out.append(static_cast<char>((invokeId >> 8) & 0xFF));
        out.append(static_cast<char>(invokeId & 0xFF));
    }
    return out;
}

// 从标准 MMS Read/Write 请求中解析 ObjectName.domainSpecific 的对象引用，
// 返回 { domain(LDName), item }；解析失败返回空对
static QPair<QString, QString> parseMmsObjectReference(const QByteArray &pdu)
{
    // ObjectName.domainSpecific [1] (0x81) 内连续两个 VisibleString (0x1A)
    for (int i = 0; i + 2 < pdu.size(); ++i) {
        if (static_cast<quint8>(pdu.at(i)) != 0x81) continue;
        auto [lenConsumed, seqLen] = berDecodeLength(pdu, i + 1);
        if (lenConsumed <= 0 || seqLen <= 0) continue;
        int pos = i + 1 + lenConsumed;
        const int end = pos + seqLen;
        if (end > pdu.size()) continue;

        // 读取一个 VisibleString
        auto readVisibleString = [&](int &p, QString &out) -> bool {
            if (p >= end || static_cast<quint8>(pdu.at(p)) != 0x1A) return false;
            auto [lc, sl] = berDecodeLength(pdu, p + 1);
            if (lc <= 0 || sl <= 0 || p + 1 + lc + sl > end) return false;
            out = QString::fromUtf8(pdu.mid(p + 1 + lc, sl));
            p += 1 + lc + sl;
            return true;
        };

        QString domain, item;
        if (readVisibleString(pos, domain) && readVisibleString(pos, item))
            return {domain, item};
    }
    return {};
}

// 解析 offset 处的一个 MMS Data TLV 值（ISO 9506-2 Data），返回 QVariant
static QVariant parseMmsDataValue(const QByteArray &pdu, int offset)
{
    if (offset < 0 || offset >= pdu.size()) return QVariant();
    const quint8 tag = static_cast<quint8>(pdu.at(offset));
    auto [lenConsumed, contentLen] = berDecodeLength(pdu, offset + 1);
    if (lenConsumed <= 0 || contentLen < 0
        || offset + 1 + lenConsumed + contentLen > pdu.size())
        return QVariant();
    const int valueStart = offset + 1 + lenConsumed;

    switch (tag) {
    case 0x82:   // boolean [2]
        if (contentLen >= 1)
            return static_cast<quint8>(pdu.at(valueStart)) != 0;
        break;
    case 0x84: { // integer [4]
        qint32 iv = 0;
        for (int k = 0; k < contentLen; ++k)
            iv = (iv << 8) | static_cast<quint8>(pdu.at(valueStart + k));
        if (contentLen < 4 && contentLen > 0
            && (static_cast<quint8>(pdu.at(valueStart)) & 0x80))
            iv |= (~0) << (contentLen * 8);
        return iv;
    }
    case 0x85: { // unsigned [5]
        quint32 uv = 0;
        for (int k = 0; k < contentLen; ++k)
            uv = (uv << 8) | static_cast<quint8>(pdu.at(valueStart + k));
        return static_cast<int>(uv);
    }
    case 0x86:   // floating-point [6]: 取 mantissa [2] (02 04 <4字节>)
    {
        const int m = pdu.indexOf(QByteArray("\x02\x04", 2), valueStart);
        if (m > valueStart && m + 6 <= pdu.size()) {
            quint32 raw = 0;
            for (int k = 0; k < 4; ++k)
                raw = (raw << 8) | static_cast<quint8>(pdu.at(m + 2 + k));
            float f;
            memcpy(&f, &raw, sizeof(f));
            return static_cast<double>(f);
        }
        break;
    }
    case 0x88:   // visible-string [8]
        return QString::fromUtf8(pdu.mid(valueStart, contentLen));
    default:
        break;
    }
    return QVariant();
}

// 从 GetNameList 请求中解析 domainSpecific 对象作用域 [0](0x80) → [1](0x81)，
// 未指定作用域（VMD 级）时返回空字符串
static QString parseGetNameListDomain(const QByteArray &pdu)
{
    for (int i = 0; i + 2 < pdu.size(); ++i) {
        if (static_cast<quint8>(pdu.at(i)) != 0x80) continue;   // objectScope [0]
        auto [lenConsumed, contentLen] = berDecodeLength(pdu, i + 1);
        if (lenConsumed <= 0 || contentLen <= 0
            || i + 1 + lenConsumed + contentLen > pdu.size())
            continue;
        const int start = i + 1 + lenConsumed;
        // domainSpecific [1] IMPLICIT Identifier（内容为原始字节）
        if (start < pdu.size() && static_cast<quint8>(pdu.at(start)) == 0x81) {
            auto [lc, sl] = berDecodeLength(pdu, start + 1);
            if (lc > 0 && sl >= 0 && start + 1 + lc + sl <= pdu.size())
                return QString::fromUtf8(pdu.mid(start + 1 + lc, sl));
        }
    }
    return QString();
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

    // 保护 m_recvBuffers/m_tpktClients 的并发访问；m_mutex 为递归锁，
    // 解析路径内部 sendResponse/补发等若再取锁不会自锁
    QMutexLocker lock(&m_mutex);

    // 追加到该客户端的接收缓冲区（处理 TCP 粘包/拆包）
    const QByteArray chunk = client->readAll();
    if (!chunk.isEmpty())
        qCInfo(logCommPacketMms, "RX %s", chunk.toHex(' ').toUpper().constData());
    m_recvBuffers[client].append(chunk);

    QByteArray &buf = m_recvBuffers[client];
    while (!buf.isEmpty()) {
        const quint8 first = static_cast<quint8>(buf.at(0));

        // 首字节为 0x03 时按 TPKT 帧解析（标准 MMS over TCP，RFC 1006）
        if (first == TPKT_VERSION) {
            if (buf.size() < 4) break;   // TPKT 头不完整
            const quint16 tpktLen = (static_cast<quint8>(buf.at(2)) << 8)
                                    | static_cast<quint8>(buf.at(3));
            if (tpktLen < 4) {           // 非法长度，丢弃重来
                qDebug() << "61850 Invalid TPKT length";
                buf.clear();
                break;
            }
            if (buf.size() < tpktLen) break;   // 帧不完整，等待更多
            const QByteArray tpkt = buf.left(tpktLen);
            buf.remove(0, tpktLen);

            m_tpktClients.insert(client);
            processTpkt(client, tpkt);
            continue;
        }

        // 兼容不带 TPKT 头的裸 COTP 帧（部分主站/测试工具直接发 COTP）：
        // CR/DR 按 LI 取完整帧并应答；DT 剥掉 COTP 头后由下面的裸 MMS(BER) 路径解析
        if (first == COTP_CONNECT_REQUEST || first == COTP_CONNECT_CONFIRM
            || first == COTP_DATA || first == COTP_DISCONNECT) {
            if (buf.size() < 2) break;
            const quint8 li = static_cast<quint8>(buf.at(0));
            if (li < 1) {
                qWarning() << "61850 Invalid bare COTP LI" << li;
                buf.clear();
                break;
            }
            if (1 + li > buf.size()) break;   // 帧不完整，等待更多数据
            if (first == COTP_DATA) {
                // 裸 DT：COTP 头仅 LI 长度，MMS 载荷留在缓冲区按裸 MMS(BER) 解析
                buf.remove(0, 1 + li);
                continue;
            }
            const QByteArray cotp = buf.left(1 + li);
            buf.remove(0, 1 + li);
            if (first == COTP_CONNECT_REQUEST) {
                // 裸 CR：按对方封装回复裸 CC（不走 TPKT）
                writeRaw(client, buildCotpConnectConfirm(cotp));
                emit eventOccurred("COTP 连接建立 (裸 COTP Connect Confirm 已发送)");
            } else if (first == COTP_DISCONNECT) {
                client->disconnectFromHost();
            }
            continue;
        }

        // 兼容旧版：直接按原始 MMS PDU 解析（无 TPKT/COTP 头）
        int minLen = 3;  // type + length(至少1字节) + 至少1字节内容
        if (buf.size() < minLen) break;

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
            if (buf.size() < 2 + numLenOctets) break;
            for (int i = 0; i < numLenOctets; ++i)
                contentLen = (contentLen << 8) | static_cast<quint8>(buf.at(2 + i));
            lenBytes = numLenOctets;
        }

        const int totalPduLen = 1 + lenBytes + contentLen;
        if (buf.size() < totalPduLen) break;

        const QByteArray pdu = buf.left(totalPduLen);
        buf.remove(0, totalPduLen);

        qDebug() << "61850 RX:" << pdu.size() << "bytes type:" << QString::number(first, 16);
        processPdu(client, pdu, first);
    }
}

void Iec61850Server::writeRaw(QTcpSocket *client, const QByteArray &raw)
{
    if (!client)
        return;
    client->write(raw);
    if (!raw.isEmpty())
        qCInfo(logCommPacketMms, "TX %s", raw.toHex(' ').toUpper().constData());
}

// ================= TPKT / COTP 传输层处理 (RFC 1006) =================
void Iec61850Server::processTpkt(QTcpSocket *client, const QByteArray &tpkt)
{
    // TPKT 头(4) + COTP 头: [LI(1)] [type+credit(1)] [...
    if (tpkt.size() < 6) return;

    const quint8 li = static_cast<quint8>(tpkt.at(4));
    const quint8 type = static_cast<quint8>(tpkt.at(5));
    const int dataStart = 5 + li;   // COTP 用户数据起始偏移（LI 计其后各字节）
    if (dataStart < 6 || dataStart > tpkt.size()) return;

    switch (type) {
    case COTP_CONNECT_REQUEST: {   // CR: 0xE0，回应 CC
        // 统一走 buildCotpConnectConfirm，裸 COTP 与 TPKT 封装共用同一套 CC 构造
        writeRaw(client, wrapTpkt(buildCotpConnectConfirm(tpkt.mid(4))));
        emit eventOccurred("COTP 连接建立 (Connect Confirm 已发送)");
        break;
    }
    case COTP_DATA: {   // DT: 0xF0，解开 COTP 头后得到 MMS PDU
        const QByteArray mms = tpkt.mid(dataStart);
        if (mms.isEmpty()) break;
        qDebug() << "61850 RX (MMS):" << mms.size() << "bytes type:"
                 << QString::number(pduType(mms), 16);
        processPdu(client, mms, pduType(mms));
        break;
    }
    case COTP_DISCONNECT:   // DR: 0x80
        client->disconnectFromHost();
        break;
    default:
        qDebug() << "61850 Unknown COTP type:" << QString::number(type, 16);
        emit eventOccurred(QString("收到未识别的 COTP 类型 0x%1，已忽略")
                               .arg(type, 2, 16, QLatin1Char('0')));
        break;
    }
}

/// 根据 COTP 连接请求(CR)构造 Connect Confirm(CC)：
/// CR 与 CC 共用同一套字段布局，标准 TPKT 封装与裸 COTP 均可复用。
QByteArray Iec61850Server::buildCotpConnectConfirm(const QByteArray &cotpCr) const
{
    // cotpCr: [LI][E0][dst-ref(2)][src-ref(2)][class+options(1)][参数...][用户数据...]
    if (cotpCr.size() < 2)
        return QByteArray();

    quint16 srcRef = 0;
    if (cotpCr.size() >= 6)
        srcRef = (static_cast<quint8>(cotpCr.at(4)) << 8)
                 | static_cast<quint8>(cotpCr.at(5));

    // 我方源引用：取非零随机值，避免被严格客户端把 0 视为非法引用而拒绝
    quint16 myRef = static_cast<quint16>(
        QRandomGenerator::global()->bounded(1, 0x10000));

    // CC: [D0][dst-ref=CR.src-ref][src-ref=我方非零][class+options][回显CR参数]
    // 回显 TPDU 大小/正常包长/窗口参数完成 RFC1006 参数协商；
    // 否则严格客户端会因未收到参数确认而拒绝 CC 并反复重连
    QByteArray ccBody;
    ccBody.append(char(COTP_CONNECT_CONFIRM));   // 0xD0
    ccBody.append(static_cast<char>((srcRef >> 8) & 0xFF));
    ccBody.append(static_cast<char>(srcRef & 0xFF));
    ccBody.append(static_cast<char>((myRef >> 8) & 0xFF));
    ccBody.append(static_cast<char>(myRef & 0xFF));
    if (cotpCr.size() >= 7)
        ccBody.append(static_cast<char>(cotpCr.at(6)));   // class + options 回显
    if (cotpCr.size() > 7)
        ccBody.append(cotpCr.mid(7));                     // 协商参数回显

    QByteArray cc;
    cc.append(char(ccBody.size()));            // COTP LI = 其后字节数
    cc.append(ccBody);
    return cc;
}

/// 取 MMS PDU 的类型字节（兼容按 [type] 为起始的解析）
quint8 Iec61850Server::pduType(const QByteArray &pdu) const
{
    return pdu.isEmpty() ? 0 : static_cast<quint8>(pdu.at(0));
}

/// 将 COTP PDU 封装为 TPKT 帧（仅加 4 字节 TPKT 头，用于 CC 等控制 TPDU）
QByteArray Iec61850Server::wrapTpkt(const QByteArray &cotpPdu) const
{
    QByteArray tpkt;
    tpkt.append(char(TPKT_VERSION));   // 0x03
    tpkt.append(char(0x00));
    tpkt.append(static_cast<char>((4 + cotpPdu.size()) >> 8));
    tpkt.append(static_cast<char>((4 + cotpPdu.size()) & 0xFF));
    tpkt.append(cotpPdu);
    return tpkt;
}

/// 将 MMS PDU 封装为 TPKT + COTP DT 帧
QByteArray Iec61850Server::wrapTpktData(const QByteArray &payload) const
{
    QByteArray cotp;
    cotp.append(char(0x02));           // COTP LI = 2（DT 短头）
    cotp.append(char(COTP_DATA));      // 0xF0
    cotp.append(char(0x80));           // EOT=1, TPDU-NR=0
    cotp.append(payload);
    return wrapTpkt(cotp);
}

void Iec61850Server::processPdu(QTcpSocket *client, const QByteArray &pdu, quint8 pduType)
{
    // 厂商私有关联帧 [0D]：整段 ACSE AARQ + MMS initiate 嵌套在 0D <len> 头内
    if (pduType == PRIVATE_ASSOC_FRAME) {
        handlePrivateFramedAssociate(client, pdu);
        return;
    }

    // 厂商私有数据帧 [19]：数据请求（私有 GetNameList 等）嵌套在 19 <len> 头内
    if (pduType == PRIVATE_DATA_FRAME) {
        handlePrivateFramedData(client, pdu);
        return;
    }

    // ACSE AARQ（关联请求）: [APPLICATION 0] = 0x60
    if (pduType == 0x60) {
        handleAARQ(client, pdu);
        return;
    }

    // MMS initiate-RequestPDU: MmsPdu [8] = 0xA8（无 invokeID）
    if (pduType == 0xA8) {
        handleMmsInitiate(client, pdu);
        return;
    }

    if (pduType == MMS_CONFIRMED_REQUEST) {
        // pdu: [type(1)] [BER-length] [invokeId-TLV] [serviceId(1)] [payload...]
        // invokeId 紧跟在 BER 长度字段之后，是 BER INTEGER
        if (pdu.size() < 3) return;
        auto [lenBytes, contentLen] = berDecodeLength(pdu, 1);
        Q_UNUSED(contentLen);
        if (lenBytes <= 0) return;

        int invokeIdOffset = 1 + lenBytes;
        auto [idConsumed, invokeId] = extractBerInteger(pdu, invokeIdOffset);
        if (idConsumed <= 0) return;

        int serviceOffset = invokeIdOffset + idConsumed;
        if (serviceOffset >= pdu.size()) return;
        quint8 serviceId = static_cast<quint8>(pdu.at(serviceOffset));

        switch (serviceId) {
        case MMS_ASSOCIATE:   // 旧版自定义协议的 Associate 服务
            handleMmsAssociate(client, pdu);
            break;
        case MMS_READ:        // 旧版自定义协议的 Read 服务
            handleMmsRead(client, pdu, invokeId);
            break;
        case MMS_WRITE:       // 旧版自定义协议的 Write 服务
            handleMmsWrite(client, pdu, invokeId);
            break;
        case 0xA1:            // 标准 MMS GetNameList（ConfirmedServiceRequest [1]）
            handleGetNameList(client, pdu, invokeId);
            break;
        case 0xA4:            // 标准 MMS Read（[4]）
            handleMmsReadStandard(client, pdu, invokeId);
            break;
        case 0xA5:            // 标准 MMS Write（[5]）
            handleMmsWriteStandard(client, pdu, invokeId);
            break;
        case 0xA6:            // 标准 MMS GetVariableAccessAttributes（[6]）
        default:
            qDebug() << "61850 MMS service 未支持:"
                     << QString::number(serviceId, 16);
            break;
        }
    }
    else {
        qDebug() << "61850 Unknown PDU type:" << QString::number(pduType, 16);
        emit eventOccurred(QString("收到未识别的 PDU 类型 0x%1，已忽略")
                               .arg(pduType, 2, 16, QLatin1Char('0')));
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
        m_tpktClients.remove(client);
    }
    client->deleteLater();

    emit clientDisconnected(ip);
    emit eventOccurred(QString("Client 断开: %1").arg(ip));
}

// ================= MMS 服务处理 =================
void Iec61850Server::handleMmsAssociate(QTcpSocket *client, const QByteArray &pdu)
{
    Q_UNUSED(pdu);
    // 旧版自定义协议的 Associate 响应（兼容项目内的简化客户端）
    QByteArray payload;
    payload.append(char(0x00));  // associate-result: accepted
    payload.append(char(0x01));  // presentation-context-ID

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));  // 0xA1
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    writeRaw(client, resp);

    emit eventOccurred("MMS Association 建立(旧版协议)");

    // 旧版客户端关联建立后，补发离线期间缓存的数据变化
    flushPendingTo(client);
}



/// 从 ACSE AARQ 中提取 application-context-name 的 OID TLV。
/// 标准 AARQ 中 application-context-name 位于 [1] EXPLICIT 构造下，因此先定位 0xA1，
/// 再在其内容中找 0x06 OBJECT IDENTIFIER；回显错误 OID 会导致客户端拒绝 AARE。
static QByteArray extractAarqAppContextOid(const QByteArray &aarq)
{
    for (int i = 0; i + 1 < aarq.size(); ) {
        const quint8 tag = static_cast<quint8>(aarq.at(i));
        auto [lenConsumed, contentLen] = berDecodeLength(aarq, i + 1);
        if (lenConsumed <= 0 || contentLen < 0) break;
        const int total = 1 + lenConsumed + contentLen;
        if (total <= 0 || i + total > aarq.size()) break;

        if (tag == 0xA1) {  // application-context-name [1] EXPLICIT
            const QByteArray content = aarq.mid(i + 1 + lenConsumed, contentLen);
            for (int j = 0; j + 1 < content.size(); ) {
                const quint8 innerTag = static_cast<quint8>(content.at(j));
                auto [lc, oidLen] = berDecodeLength(content, j + 1);
                if (lc <= 0 || oidLen < 0) break;
                if (innerTag == 0x06 && j + 1 + lc + oidLen <= content.size())
                    return content.mid(j, 1 + lc + oidLen);
                j += 1 + lc + oidLen;
            }
        }
        i += total;
    }
    return QByteArray();
}

/// 从 ACSE AARQ 的 user-info [30] 中提取嵌套的 MMS initiate-RequestPDU（0xA8）。
/// 标准 IEC 61850 客户端把 MMS Initiate 请求作为 AARQ user-info 里的 EXTERNAL 编码数据。
static QByteArray extractAarqMmsInitiate(const QByteArray &aarq)
{
    for (int i = 0; i + 1 < aarq.size(); ) {
        const quint8 tag = static_cast<quint8>(aarq.at(i));
        auto [lenConsumed, contentLen] = berDecodeLength(aarq, i + 1);
        if (lenConsumed <= 0 || contentLen < 0) break;
        const int total = 1 + lenConsumed + contentLen;
        if (total <= 0 || i + total > aarq.size()) break;

        if (tag == 0xBE) {  // user-info [30] EXPLICIT
            const QByteArray content = aarq.mid(i + 1 + lenConsumed, contentLen);
            for (int j = 0; j + 1 < content.size(); ) {
                const quint8 innerTag = static_cast<quint8>(content.at(j));
                auto [lc, cl] = berDecodeLength(content, j + 1);
                if (lc <= 0 || cl < 0) break;
                if (innerTag == 0xA8 && j + 1 + lc + cl <= content.size())
                    return content.mid(j, 1 + lc + cl);
                j += 1 + lc + cl;
            }
        }
        i += total;
    }
    return QByteArray();
}

// 标准 ACSE AARE 响应（ISO 9506-5）：回复真实客户端并建立 MMS 关联。
// 若 AARQ 中已嵌套 MMS initiate-RequestPDU，则把 Initiate-ResponsePDU 嵌入 AARE 的
// user-info [30] 中一并返回；否则仅返回 AARE，等待后续独立的 MMS Initiate。
void Iec61850Server::handleAARQ(QTcpSocket *client, const QByteArray &aarq)
{
    qDebug() << "61850 AARQ RX:" << aarq.toHex(' ').toUpper();

    const QByteArray oidTlv = extractAarqAppContextOid(aarq);
    const QByteArray mmsInitReq = extractAarqMmsInitiate(aarq);

    qDebug() << "61850 AARQ parsed: appContextOid=" << oidTlv.toHex(' ').toUpper()
             << "hasMmsInitiate=" << !mmsInitReq.isEmpty();

    QByteArray userInfo;
    if (!mmsInitReq.isEmpty()) {
        const QByteArray mmsInitResp = buildMmsInitiateResponse(mmsInitReq);
        // user-info 内容：SEQUENCE OF EXTERNAL，此处只含一个 EXTERNAL [8]。
        // 参照客户端常见编码：EXTERNAL 内包含 indirect-reference=3 与 single-ASN1-type[0]。
        QByteArray encoding;
        encoding.append(char(0xA0));                // encoding [3] -> single-ASN1-type [0]
        encoding.append(berLengthEncode(mmsInitResp.size()));
        encoding.append(mmsInitResp);

        QByteArray ext;
        ext.append(char(0xA8));                     // EXTERNAL [8] constructed
        ext.append(berLengthEncode(3 + encoding.size()));
        ext.append(QByteArray::fromHex("020103"));  // indirect-reference INTEGER 3
        ext.append(encoding);
        userInfo = ext;
    }

    const QByteArray aare = buildAARE(oidTlv, userInfo);
    qDebug() << "61850 AARE TX:" << aare.toHex(' ').toUpper();

    // 按客户端传输类型应答：TPKT 客户端加 TPKT+DT 头，裸 MMS 客户端原样发送
    sendResponse(client, aare);

    if (mmsInitReq.isEmpty()) {
        emit eventOccurred("ACSE Association 建立 (AARE 已发送，等待独立 MMS Initiate)");
    } else {
        emit eventOccurred("ACSE Association 建立 (AARE 已携带 MMS Initiate-Response)");
        // 关联完成，补发离线期间缓存的数据变化
        flushPendingTo(client);
    }
}

QByteArray Iec61850Server::buildAARE(const QByteArray &appContextOid,
                                     const QByteArray &userInfo) const
{
    QByteArray body;

    // protocol-version [0] EXPLICIT BIT STRING { version0 }
    body.append(QByteArray::fromHex("a00403020780"));

    // application-context-name [1] EXPLICIT OBJECT IDENTIFIER（回显请求的 OID）
    if (appContextOid.isEmpty()) {
        // 未解析到 OID 时使用 IEC 61850 标准 MMS 应用上下文 1.0.9506.2.3
        body.append(char(0xA1));
        body.append(berLengthEncode(MMS_APP_CONTEXT_OID.size()));
        body.append(MMS_APP_CONTEXT_OID);
    } else {
        body.append(char(0xA1));
        body.append(berLengthEncode(appContextOid.size()));
        body.append(appContextOid);
    }

    // result [2] EXPLICIT INTEGER accepted(0)
    body.append(QByteArray::fromHex("a203020100"));

    // result-source-diagnostic [3] EXPLICIT
    //   acse-service-user [1] INTEGER null(0) => a1 03 02 01 00
    body.append(QByteArray::fromHex("a305a103020100"));

    // user-info [30] EXPLICIT SEQUENCE OF EXTERNAL（仅在 AARQ 已嵌套 MMS Initiate 时携带）
    if (!userInfo.isEmpty()) {
        body.append(char(0xBE));
        body.append(berLengthEncode(userInfo.size()));
        body.append(userInfo);
    }

    QByteArray aare;
    aare.append(char(0x61));
    aare.append(berLengthEncode(body.size()));
    aare.append(body);
    return aare;
}

// MMS initiate-RequestPDU（MmsPdu [8]，MMSp 编码）→ initiate-ResponsePDU
void Iec61850Server::handleMmsInitiate(QTcpSocket *client, const QByteArray &pdu)
{
    const QByteArray resp = buildMmsInitiateResponse(pdu);
    sendResponse(client, resp);

    emit eventOccurred("MMS Initiate 完成 (Initiate-Response 已发送)");

    // 标准客户端关联建立后，补发离线期间缓存的数据变化
    flushPendingTo(client);
}

QByteArray Iec61850Server::buildMmsInitiateResponse(const QByteArray &request) const
{
    // 尝试从请求中提取 mmsInitRequestDetail [4]（0x84）并回显
    QByteArray initDetail;
    for (int i = 0; i + 1 < request.size(); ++i) {
        if (static_cast<quint8>(request.at(i)) == 0x84) {
            auto [lenConsumed, contentLen] = berDecodeLength(request, i + 1);
            if (lenConsumed > 0 && contentLen > 0
                && i + 1 + lenConsumed + contentLen <= request.size())
                initDetail = request.mid(i, 1 + lenConsumed + contentLen);
            break;
        }
    }
    if (initDetail.isEmpty()) {
        // 默认：mmsVersionNumber=1, proposedParameterCBB={0xFF,0xFF}
        initDetail = QByteArray::fromHex("8409800101810300ffff");
    }

    // InitiateResponsePDU ::= [APPLICATION 0] IMPLICIT SEQUENCE
    QByteArray body;
    body.append(QByteArray::fromHex("80010a"));      // localDetail [0] = 10
    body.append(QByteArray::fromHex("81020005"));    // negotiatedMaxServOutstandingCalling [1] = 5
    body.append(QByteArray::fromHex("82020005"));    // negotiatedMaxServOutstandingCalled [2] = 5
    body.append(QByteArray::fromHex("830105"));      // negotiatedDataStructureNestingLevel [3] = 5
    body.append(initDetail);                         // mmsInitRequestDetail [4]（回显）

    // MMS Initiate-ResponsePDU 在 MmsPdu 中的标签为 [9]（上下文标签），
    // 对应 BER 0xA9；0x60 会被标准客户端识别为 [APPLICATION 0] 而解码失败。
    QByteArray mmpPdu;
    mmpPdu.append(char(0xA9));
    mmpPdu.append(berLengthEncode(body.size()));
    mmpPdu.append(body);

    // MmsPdu 选择 [9] = initiate-ResponsePDU
    QByteArray resp;
    resp.append(char(0xA9));
    resp.append(berLengthEncode(mmpPdu.size()));
    resp.append(mmpPdu);
    return resp;
}

// ================= 厂商私有 0D 封装帧兼容 =================
// 南瑞 NRJB 主站把整段关联报文嵌套进 0D <len> 私有帧，结构：
//   05 / 14 / 33 / 34 / C1 { 31 { A0 03 80 01 01, A2 { 地址字段, 61 AARQ } } }
// 其中 61 AARQ 内部：
//   61 { 30 { 02 01 01, A0 { 60 { 80, A1(应用上下文), A2(被叫标题), A3(被叫限定),
//                              A6(主叫标题), A7(主叫限定), BE(MMS initiate A8) } } } }
// 服务端必须构造标准 AARE 而不是镜像：
//   61 { 30 { 02 01 01, A0 { 60 { 80, A1(应用上下文), A2(result=0),
//                              A3(diagnostics=0), BE(MMS initiate A9) } } } }

/// 解析 data[offset..end) 内所有顶层 BER TLV。
/// 注意：私有帧标记 C1 的长度字节是"原始单字节长度"(如 C1 A5=165)，
/// 而非 BER 长格式(高位置位会被误读为多字节长度)，需单独处理。
static void parseTlvList(const QByteArray &data, int offset, int end,
                         QList<QByteArray> *out)
{
    while (offset < end) {
        if (offset + 1 >= end) break;
        const quint8 tag = static_cast<quint8>(data.at(offset));
        int lenConsumed = 0;
        int contentLen = 0;
        if (tag == 0xC1) {
            lenConsumed = 1;
            contentLen = static_cast<quint8>(data.at(offset + 1));
        } else {
            auto [lc, cl] = berDecodeLength(data, offset + 1);
            lenConsumed = lc;
            contentLen = cl;
        }
        if (lenConsumed <= 0 || contentLen < 0) break;
        const int total = 1 + lenConsumed + contentLen;
        if (total <= 0 || offset + total > end) break;
        out->append(data.mid(offset, total));
        offset += total;
    }
}

/// 编码 tag + 内容为 BER TLV
static QByteArray encodeTlv(quint8 tag, const QByteArray &content)
{
    QByteArray tlv;
    tlv.append(static_cast<char>(tag));
    tlv.append(berLengthEncode(content.size()));
    tlv.append(content);
    return tlv;
}

/// 私有帧标记 C1 的编码：原始单字节长度（非 BER 长格式），超 255 返回空
static QByteArray encodeRawLenTlv(quint8 tag, const QByteArray &content)
{
    if (content.size() > 255) return QByteArray();
    QByteArray tlv;
    tlv.append(static_cast<char>(tag));
    tlv.append(static_cast<char>(content.size()));
    tlv.append(content);
    return tlv;
}

/// 在 TLV 列表中按 tag 查找（首个匹配），返回完整 TLV 字节
static QByteArray findTlv(const QList<QByteArray> &list, quint8 tag)
{
    for (const QByteArray &tlv : list)
        if (!tlv.isEmpty() && static_cast<quint8>(tlv.at(0)) == tag)
            return tlv;
    return QByteArray();
}

/// 取 TLV 的内容（跳过 tag+长度头，兼容 C1 原始长度），失败返回空
static QByteArray tlvContent(const QByteArray &tlv)
{
    if (tlv.size() < 2) return QByteArray();
    const quint8 tag = static_cast<quint8>(tlv.at(0));
    int lenConsumed = 0;
    int contentLen = 0;
    if (tag == 0xC1) {
        lenConsumed = 1;
        contentLen = static_cast<quint8>(tlv.at(1));
    } else {
        auto [lc, cl] = berDecodeLength(tlv, 1);
        lenConsumed = lc;
        contentLen = cl;
    }
    if (lenConsumed <= 0 || contentLen < 0
        || 1 + lenConsumed + contentLen > tlv.size())
        return QByteArray();
    return tlv.mid(1 + lenConsumed, contentLen);
}

/// 请求 MMS initiate-RequestPDU(A8) → 响应 initiate-ResponsePDU(A9)，
/// 各字段（localDetail/outstanding/nesting/initDetail）原样回显
static QByteArray buildMirrorMmsInitiateResponse(const QByteArray &request)
{
    QByteArray fields;
    const QByteArray content = tlvContent(request);
    QList<QByteArray> list;
    parseTlvList(content, 0, content.size(), &list);
    for (const QByteArray &f : list)
        fields.append(f);
    return encodeTlv(0xA9, fields);
}

/// 从 AARQ(61) 构造标准 AARE(61)。
/// 保留外层 61/30/02 01 01/A0/60 骨架，仅把 ACSE AARQ 字段替换为 AARE 字段：
///   [0] protocol-version, [1] application-context-name（原样拷贝）
///   [2] result = accepted(0)
///   [3] result-source-diagnostics = acse-service-user(0)
///   [30] user-information：MMS initiate-RequestPDU(A8) → ResponsePDU(A9)
static QByteArray buildAareFromAarq(const QByteArray &aarqTlv)
{
    qCInfo(logCommPacketMms, "buildAareFromAarq input len=%d head=%s",
           aarqTlv.size(), aarqTlv.left(8).toHex(' ').toUpper().constData());
    if (aarqTlv.isEmpty()) {
        qCInfo(logCommPacketMms, "buildAareFromAarq: empty aarqTlv");
        return QByteArray();
    }
    // 61 { 30 { 02 01 01, A0 { 60 { ACSE fields } } } }
    const QByteArray seqTlv = tlvContent(aarqTlv);          // 30 { ... }
    if (seqTlv.isEmpty()) {
        qCInfo(logCommPacketMms, "buildAareFromAarq: empty seqTlv, aarqTlv head=%s",
               aarqTlv.left(8).toHex(' ').toUpper().constData());
        return QByteArray();
    }
    const QByteArray seqContent = tlvContent(seqTlv);       // content of 30
    if (seqContent.isEmpty()) {
        qCInfo(logCommPacketMms, "buildAareFromAarq: empty seqContent, seqTlv head=%s",
               seqTlv.left(8).toHex(' ').toUpper().constData());
        return QByteArray();
    }
    QList<QByteArray> seqList;
    parseTlvList(seqContent, 0, seqContent.size(), &seqList);
    qCInfo(logCommPacketMms, "buildAareFromAarq seqList size=%d", seqList.size());
    const QByteArray a0 = findTlv(seqList, 0xA0);
    if (a0.isEmpty()) {
        qCInfo(logCommPacketMms, "buildAareFromAarq: no A0 in seqList, count=%d seqContent head=%s",
               seqList.size(), seqContent.left(16).toHex(' ').toUpper().constData());
        return QByteArray();
    }

    // A0 { 60 { ACSE fields } }
    const QByteArray acseSeqTlv = tlvContent(a0);          // 60 { ... }
    if (acseSeqTlv.isEmpty()) {
        qCInfo(logCommPacketMms, "buildAareFromAarq: empty acseSeqTlv, a0 head=%s",
               a0.left(8).toHex(' ').toUpper().constData());
        return QByteArray();
    }
    const QByteArray acseSeqContent = tlvContent(acseSeqTlv); // content of 60
    if (acseSeqContent.isEmpty()) {
        qCInfo(logCommPacketMms, "buildAareFromAarq: empty acseSeqContent, acseSeqTlv head=%s",
               acseSeqTlv.left(8).toHex(' ').toUpper().constData());
        return QByteArray();
    }
    QList<QByteArray> acseList;
    parseTlvList(acseSeqContent, 0, acseSeqContent.size(), &acseList);

    const QByteArray protoVer = findTlv(acseList, 0x80);
    const QByteArray appContext = findTlv(acseList, 0xA1);
    const QByteArray userInfo = findTlv(acseList, 0xBE);
    qCInfo(logCommPacketMms, "buildAareFromAarq acseList size=%d protoVer empty=%d appContext empty=%d userInfo empty=%d",
           acseList.size(), protoVer.isEmpty(), appContext.isEmpty(), userInfo.isEmpty());
    if (appContext.isEmpty() || userInfo.isEmpty()) {
        qCInfo(logCommPacketMms, "buildAareFromAarq: missing appContext or userInfo, acseSeqTlv head=%s",
               acseSeqTlv.left(16).toHex(' ').toUpper().constData());
        return QByteArray();
    }

    // 构造 MMS initiate-ResponsePDU(A9)，字段从请求原样回显
    // userInfo = BE { 28 { 02 01 03, A0 { A8 ... } } }
    const QByteArray extTlv = tlvContent(userInfo);           // 28 { ... }
    const QByteArray extContent = tlvContent(extTlv);          // 02 01 03, A0 { A8 ... }
    QList<QByteArray> extList;
    parseTlvList(extContent, 0, extContent.size(), &extList);
    const QByteArray a0ext = findTlv(extList, 0xA0);
    const QByteArray mmsInitReq = tlvContent(a0ext);   // A8 ...
    const QByteArray mmsInitResp = buildMirrorMmsInitiateResponse(mmsInitReq);
    // 重建 EXTERNAL [8]：indirect-reference 03 + single-ASN1-type [0] { A9 }
    QByteArray extBody;
    extBody.append(QByteArray::fromHex("020103"));     // indirect-reference INTEGER 3
    extBody.append(encodeTlv(0xA0, mmsInitResp));
    const QByteArray userInfoResp = encodeTlv(0xBE, encodeTlv(0x28, extBody));

    // AARE 字段（按 ACSE 标准 tag 升序排列）。
    // 参考 simu61850 mmslite uca/acse/acse2enc.c 的 a_associate_rsp:
    //   [0] protocol_version (BIT STRING 0x80,1字节)
    //   [1] ASO_context_name  (OID，若存在)
    //   [2] result             (INTEGER，accepted=0)
    //   [3] result_source_diagnostic  (始终存在；acse-service-user [1] INTEGER 0)
    //   [4] responding_AP_title  (若被叫端有)
    //   [5] responding_AE_qual   (若被叫端有)
    //   [30] user_info (EXTERNAL with MMS initiate-Response A9)
    QByteArray aareBody;
    if (!protoVer.isEmpty()) aareBody.append(protoVer);               // [0]
    aareBody.append(appContext);                                      // [1]
    aareBody.append(encodeTlv(0xA2, QByteArray::fromHex("020100")));  // [2] result accepted
    // [3] result_source_diagnostic = acse-service-user[1](INTEGER 0)
    {
        const QByteArray srcUser = encodeTlv(0xA1, QByteArray::fromHex("020100"));
        aareBody.append(encodeTlv(0xA3, srcUser));
    }
    const QByteArray calledApTitle = findTlv(acseList, 0xA2);
    const QByteArray calledAeQual = findTlv(acseList, 0xA3);
    if (!calledApTitle.isEmpty())
        aareBody.append(encodeTlv(0xA4, tlvContent(calledApTitle)));  // [4]
    if (!calledAeQual.isEmpty())
        aareBody.append(encodeTlv(0xA5, tlvContent(calledAeQual)));   // [5]
    aareBody.append(userInfoResp);                                    // [30]

    // 重新组装 { 30 { 02 01 01, A0 { 61 { aareBody } } } }
    // 客户端 AARQ 外层用 61、内层 ACSE AARQ 用 60；
    // 响应外层暂保持 61、内层 ACSE AARE 用 61（标准 ACSE AARE tag）
    QByteArray innerSeq;
    innerSeq.append(QByteArray::fromHex("020101"));
    innerSeq.append(encodeTlv(0xA0, encodeTlv(0x61, aareBody)));
    const QByteArray result = encodeTlv(0x61, encodeTlv(0x30, innerSeq));
    qCInfo(logCommPacketMms, "buildAareFromAarq output len=%d head=%s",
           result.size(), result.left(8).toHex(' ').toUpper().constData());
    return result;
}

void Iec61850Server::handlePrivateFramedAssociate(QTcpSocket *client,
                                                  const QByteArray &pdu)
{
    // 帧结构: [0D][长度1字节][内容]
    if (pdu.size() < 3) return;
    if (static_cast<quint8>(pdu.at(0)) != PRIVATE_ASSOC_FRAME) return;
    const int contentLen = static_cast<quint8>(pdu.at(1));
    if (pdu.size() < 2 + contentLen) return;
    const QByteArray content = pdu.mid(2, contentLen);

    // 顶层：固定头元素 + C1 容器
    QList<QByteArray> top;
    parseTlvList(content, 0, content.size(), &top);
    const QByteArray c1 = findTlv(top, 0xC1);
    if (c1.isEmpty()) {
        qWarning() << "61850 0D 帧未找到 C1 容器";
        return;
    }

    // C1 -> 31 -> { A0 03 80 01 01, A2 { ... } }
    const QByteArray c1Content = tlvContent(c1);
    QList<QByteArray> c1List;
    parseTlvList(c1Content, 0, c1Content.size(), &c1List);
    const QByteArray r31 = findTlv(c1List, 0x31);
    if (r31.isEmpty()) return;
    const QByteArray r31Content = tlvContent(r31);
    QList<QByteArray> r31List;
    parseTlvList(r31Content, 0, r31Content.size(), &r31List);
    const QByteArray a0Fixed = findTlv(r31List, 0xA0);
    const QByteArray rA2 = findTlv(r31List, 0xA2);
    if (rA2.isEmpty()) return;

    // A2 内：固定字段 + 61 AARQ
    const QByteArray a2Content = tlvContent(rA2);
    QList<QByteArray> a2List;
    parseTlvList(a2Content, 0, a2Content.size(), &a2List);
    const QByteArray aarq = findTlv(a2List, 0x61);
    if (aarq.isEmpty()) {
        qWarning() << "61850 0D 帧未找到 AARQ(61)";
        return;
    }

    // 构造标准 AARE（内含 A9 MMS initiate-Response）
    const QByteArray aare = buildAareFromAarq(aarq);
    if (aare.isEmpty()) {
        qCInfo(logCommPacketMms, "61850 0D 帧构造 AARE 失败，回退为原样镜像旧逻辑");
    }

    // 重组 A2：固定字段原样 + AARE 替换 AARQ
    QByteArray a2New;
    for (const QByteArray &tlv : a2List) {
        if (static_cast<quint8>(tlv.at(0)) == 0x61) {
            a2New.append(aare.isEmpty() ? tlv : aare);
        if (aare.isEmpty())
            qCInfo(logCommPacketMms, "61850 0D 帧 AARE 为空，保留原 AARQ");
        } else
            a2New.append(tlv);
    }

    // 重组 31（A0 固定字段 + A2）→ C1 → 顶层
    QByteArray r31New;
    if (!a0Fixed.isEmpty()) r31New.append(a0Fixed);
    r31New.append(encodeTlv(0xA2, a2New));
    const QByteArray c1New = encodeRawLenTlv(0xC1, encodeTlv(0x31, r31New));
    if (c1New.isEmpty()) return;

    QByteArray respContent;
    for (const QByteArray &tlv : top) {
        if (static_cast<quint8>(tlv.at(0)) == 0xC1)
            respContent.append(c1New);
        else
            respContent.append(tlv);
    }

    // 0D/0E <len> 帧头（长度按单字节）。
    // COSP 标准请求用 CONNECT(0D)，响应应回 ACCEPT(0E)。
    if (respContent.size() > 255) {
        qWarning() << "61850 0D 应答帧过长:" << respContent.size();
        return;
    }
    QByteArray frame;
    frame.append(char(PRIVATE_ACCEPT_FRAME));
    frame.append(static_cast<char>(respContent.size()));
    frame.append(respContent);

    sendResponse(client, frame);
    emit eventOccurred("私有 0D 帧关联应答已发送(构造 AARE+MMS)");

    // 私有客户端关联建立后，补发离线期间缓存的数据变化
    flushPendingTo(client);
}

/// 构建私有 GetNameList 应答：标准 MMS GetNameListResponse 编码。
/// 返回完整 LDName（如 CG3501LD0 / CG3501MEAS / CG3501CTRL）。
/// 若未配置 IP→IED 映射则回退为全部域（仅在本机单装置仿真时可行）。
QByteArray Iec61850Server::buildPrivateDomainList(QTcpSocket *client) const
{
    QString ied = m_iedByIp.value(
        client ? client->localAddress().toString() : QString());
    QSet<QString> seen;
    if (m_pointModel) {
        for (const auto &pt : m_pointModel->points()) {
            if (!ied.isEmpty() && pt.iedName != ied) continue;
            const QString ld = pt.reference.section('/', 0, 0);
            if (!ld.isEmpty()) seen.insert(ld);
        }
    }
    QStringList names = seen.values();
    names.sort();

    // listOfIdentifier [0] IMPLICIT SEQUENCE OF Identifier
    QByteArray listBody;
    for (const QString &name : qAsConst(names)) {
        const QByteArray b = name.toUtf8();
        listBody.append(char(0x1A));
        listBody.append(berLengthEncode(b.size()));
        listBody.append(b);
    }
    QByteArray listOfIdentifier;
    listOfIdentifier.append(char(0x80));
    listOfIdentifier.append(berLengthEncode(listBody.size()));
    listOfIdentifier.append(listBody);

    // moreFollows [1] IMPLICIT BOOLEAN FALSE
    listOfIdentifier.append(QByteArray::fromHex("810100"));

    // GetNameListResponse [1]
    QByteArray resp;
    resp.append(char(0xA1));
    resp.append(berLengthEncode(listOfIdentifier.size()));
    resp.append(listOfIdentifier);
    return resp;
}

/// 厂商私有数据帧 [19]：帧结构 [19][长度1字节][内容]。
/// 内容 = [11 01 <invokeId>] + [31 <len> <查询体>]（推断为私有 GetNameList，
/// 查询体为对象类/作用域，应答返回域名称列表）。invokeId 原样回显。
void Iec61850Server::handlePrivateFramedData(QTcpSocket *client,
                                             const QByteArray &pdu)
{
    if (pdu.size() < 3) return;
    if (static_cast<quint8>(pdu.at(0)) != PRIVATE_DATA_FRAME) return;
    const int contentLen = static_cast<quint8>(pdu.at(1));
    if (pdu.size() < 2 + contentLen) return;
    const QByteArray content = pdu.mid(2, contentLen);

    QList<QByteArray> top;
    parseTlvList(content, 0, content.size(), &top);

    QByteArray respBody;
    const QByteArray invokeField = findTlv(top, 0x11);
    const QByteArray query31 = findTlv(top, 0x31);
    if (invokeField.isEmpty() && query31.isEmpty()) {
        // 无法识别的私有帧：原样回显，保持会话推进
        respBody = content;
    } else {
        if (!invokeField.isEmpty()) respBody.append(invokeField);
        // 19 帧首条交互推断为厂商握手/探测：完全回显请求内容（包括容器 tag 31）。
        // 后续若客户端发送不同的请求体，再按 GetNameList 语义解析应答。
        respBody.append(query31);
    }

    if (respBody.size() > 255) {
        qWarning() << "61850 19 应答帧过长:" << respBody.size();
        return;
    }
    QByteArray frame;
    frame.append(char(PRIVATE_DATA_FRAME));
    frame.append(static_cast<char>(respBody.size()));
    frame.append(respBody);

    sendResponse(client, frame);
    emit eventOccurred("私有 19 帧应答已发送(GetNameList 域列表)");
}

// 标准 MMS GetNameList：返回真实域/变量列表（真实客户端据此发现设备后 Read/Write）
void Iec61850Server::handleGetNameList(QTcpSocket *client, const QByteArray &pdu, int invokeId)
{
    const QString domain = parseGetNameListDomain(pdu);
    QStringList names;

    if (domain.isEmpty()) {
        // VMD 作用域：返回所有去重的 LDName（domain）
        QSet<QString> seen;
        if (m_pointModel) {
            for (const auto &pt : m_pointModel->points()) {
                const QString ld = pt.reference.section('/', 0, 0);
                if (!ld.isEmpty()) seen.insert(ld);
            }
        }
        names = seen.values();
        names.sort();
    } else {
        // 指定 domain：返回该 LD 下的所有 item（$ 路径），去重
        QSet<QString> seen;
        if (m_pointModel) {
            for (const auto &pt : m_pointModel->points()) {
                if (pt.reference.section('/', 0, 0) != domain) continue;
                const QString item = pt.reference.section('/', 1);
                if (!item.isEmpty()) seen.insert(item);
            }
        }
        names = seen.values();
        names.sort();
    }

    // GetNameListResponse [1] IMPLICIT SEQUENCE {
    //   listOfIdentifier [0] IMPLICIT SEQUENCE OF Identifier,
    //   moreFollows [1] IMPLICIT BOOLEAN FALSE }
    QByteArray listBody;
    for (const QString &name : qAsConst(names)) {
        const QByteArray b = name.toUtf8();
        listBody.append(char(0x1A));
        listBody.append(berLengthEncode(b.size()));
        listBody.append(b);
    }

    QByteArray listOfIdentifier;
    listOfIdentifier.append(char(0x80));
    listOfIdentifier.append(berLengthEncode(listBody.size()));
    listOfIdentifier.append(listBody);

    QByteArray moreFollows;
    moreFollows.append(char(0x81));
    moreFollows.append(char(0x01));
    moreFollows.append(char(0x00));

    QByteArray serviceBody;
    serviceBody.append(listOfIdentifier);
    serviceBody.append(moreFollows);

    QByteArray serviceResp;
    serviceResp.append(char(0xA1));       // GetNameListResponse [1]
    serviceResp.append(berLengthEncode(serviceBody.size()));
    serviceResp.append(serviceBody);

    QByteArray payload;
    payload.append(encodeInvokeId(invokeId));
    payload.append(serviceResp);

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    sendResponse(client, resp);
}

// 标准 MMS Read（serviceId 0xA4）：解析 domainSpecific 引用 → ReadResponsePDU
void Iec61850Server::handleMmsReadStandard(QTcpSocket *client, const QByteArray &pdu, int invokeId)
{
    const auto [domain, item] = parseMmsObjectReference(pdu);
    const QString ref = (domain.isEmpty() || item.isEmpty())
                            ? QString() : domain + "/" + item;

    int row = -1;
    if (m_pointModel && !ref.isEmpty())
        row = m_pointModel->findRowByRef(ref);

    // ReadResult ::= CHOICE { success [0] IMPLICIT Data, accessError [1] }
    QByteArray result;
    if (row >= 0) {
        const QByteArray data = encodeMmsValue(m_pointModel->pointAt(row).currentValue);
        QByteArray success;
        success.append(char(0xA0));
        success.append(berLengthEncode(data.size()));
        success.append(data);
        result = success;
    } else {
        // accessError [1]: DataAccessError(object-nonexistent=0) => A1 03 0A 01 00
        result = QByteArray::fromHex("a1030a0100");
    }

    // ReadResponsePDU [6] ::= SEQUENCE { readResult [1] IMPLICIT SEQUENCE OF ReadResult }
    QByteArray readResult;
    readResult.append(char(0xA1));
    readResult.append(berLengthEncode(result.size()));
    readResult.append(result);

    QByteArray readResp;
    readResp.append(char(0xA6));
    readResp.append(berLengthEncode(readResult.size()));
    readResp.append(readResult);

    QByteArray payload;
    payload.append(encodeInvokeId(invokeId));
    payload.append(readResp);

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    sendResponse(client, resp);

    emit eventOccurred(QString("MMS Read %1 %2").arg(ref)
                       .arg(row >= 0 ? "成功" : "失败(未找到点)"));
}

// 标准 MMS Write（serviceId 0xA5）：解析引用+值 → 落地模型 → WriteResponsePDU
void Iec61850Server::handleMmsWriteStandard(QTcpSocket *client, const QByteArray &pdu, int invokeId)
{
    const auto [domain, item] = parseMmsObjectReference(pdu);
    const QString ref = (domain.isEmpty() || item.isEmpty())
                            ? QString() : domain + "/" + item;

    // listOfValue [1] (0x81)：内容为 SEQUENCE OF Data，第一个元素即写入值；
    // domainSpecific [1] 内容以 VisibleString(0x1A) 开头，不会误匹配
    QVariant value;
    for (int i = 0; i + 2 < pdu.size(); ++i) {
        if (static_cast<quint8>(pdu.at(i)) != 0x81) continue;
        auto [lenConsumed, contentLen] = berDecodeLength(pdu, i + 1);
        if (lenConsumed <= 0 || contentLen <= 0 || i + 1 + lenConsumed >= pdu.size())
            continue;
        const int start = i + 1 + lenConsumed;
        const quint8 t = static_cast<quint8>(pdu.at(start));
        if (t == 0x82 || t == 0x84 || t == 0x85 || t == 0x86 || t == 0x88) {
            value = parseMmsDataValue(pdu, start);
            break;
        }
    }

    // 落地：匹配点表并更新（触发 Report）
    bool ok = false;
    if (!ref.isEmpty() && value.isValid() && m_pointModel) {
        const int row = m_pointModel->findRowByRef(ref);
        if (row >= 0) {
            const auto &pt = m_pointModel->pointAt(row);
            if (pt.pointType == 1 || pt.pointType == 3) {
                // bool 落地：部分厂商以整型 0/1 发送布尔量，放宽类型判断
                bool b = false;
                if (value.userType() == QMetaType::Bool)
                    b = value.toBool();
                else if (value.canConvert<int>())
                    b = value.toInt() != 0;
                else
                    b = value.toBool();   // 兜底（字符串 "true"/"false" 等）
                m_pointModel->setYXValue(row, b);
                ok = true;
            } else if (pt.pointType == 2 || pt.pointType == 4) {
                // double 落地：任意数值类型均可转换
                m_pointModel->setYCSimValue(row, value.toDouble());
                ok = true;
            }
        }
    }

    if (ok)
        emit mmsWriteReceived(ref, value);   // 供对点引擎下行验证

    // WriteResponsePDU [7] ::= IMPLICIT SEQUENCE OF DataAccessError（空=成功）
    QByteArray writeResp = ok ? QByteArray::fromHex("a700")
                              : QByteArray::fromHex("a7030a0100");

    QByteArray payload;
    payload.append(encodeInvokeId(invokeId));
    payload.append(writeResp);

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    sendResponse(client, resp);

    emit eventOccurred(QString("MMS Write %1 值=%2 %3").arg(ref).arg(value.toString())
                       .arg(ok ? "成功" : "失败(未找到点)"));
}

/// 按客户端类型发送 MMS 响应（标准 TPKT 客户端加 TPKT+DT 头）
void Iec61850Server::sendResponse(QTcpSocket *client, const QByteArray &pdu)
{
    if (m_tpktClients.contains(client))
        writeRaw(client, wrapTpktData(pdu));
    else
        writeRaw(client, pdu);
}

void Iec61850Server::handleMmsRead(QTcpSocket *client, const QByteArray &pdu, int invokeId)
{
    // 尝试从请求中提取第一个 VisibleString 作为变量引用
    QString ref;
    for (int i = 0; i + 1 < pdu.size(); ++i) {
        if (static_cast<quint8>(pdu.at(i)) == 0x1A) {
            auto [lenConsumed, strLen] = berDecodeLength(pdu, i + 1);
            if (lenConsumed > 0 && strLen > 0 && i + 1 + lenConsumed + strLen <= pdu.size()) {
                ref = QString::fromUtf8(pdu.mid(i + 1 + lenConsumed, strLen));
                break;
            }
        }
    }

    // MMS Read Response:
    // [0xA1] [length] [invokeId-TLV] [service(0x05)] [success(0)] [data...]
    QByteArray payload;

    // invokeId (BER INTEGER)
    payload.append(char(0x02));
    if (invokeId >= 0 && invokeId <= 127) {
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

    // 附上读取的数据（若引用能匹配到点表）
    if (!ref.isEmpty() && m_pointModel) {
        const int row = m_pointModel->findRowByRef(ref);
        if (row >= 0) {
            const auto &pt = m_pointModel->pointAt(row);
            payload.append(encodeMmsValue(pt.currentValue));
        }
    }

    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(berLengthEncode(payload.size()));
    resp.append(payload);
    writeRaw(client, resp);
}

void Iec61850Server::handleMmsWrite(QTcpSocket *client, const QByteArray &pdu, int invokeId)
{
    // 尝试解析写入内容：第一个 VisibleString 为引用，随后一个数据值为写入值
    QString ref;
    QVariant value;
    bool hasRef = false;
    for (int i = 0; i + 1 < pdu.size();) {
        const quint8 tag = static_cast<quint8>(pdu.at(i));
        if (tag == 0x1A) {   // VisibleString
            auto [lenConsumed, strLen] = berDecodeLength(pdu, i + 1);
            if (lenConsumed > 0 && strLen > 0 && i + 1 + lenConsumed + strLen <= pdu.size()) {
                const QString s = QString::fromUtf8(pdu.mid(i + 1 + lenConsumed, strLen));
                if (!hasRef) { ref = s; hasRef = true; }
                else value = s;   // 第二个字符串当作写入值
            }
            i = i + 1 + lenConsumed + (strLen > 0 ? strLen : 1);
        } else if (tag == 0x83) {   // Boolean
            auto [lenConsumed, contentLen] = berDecodeLength(pdu, i + 1);
            if (contentLen >= 1 && i + 1 + lenConsumed < pdu.size())
                value = (static_cast<quint8>(pdu.at(i + 1 + lenConsumed)) != 0);
            i = i + 1 + lenConsumed + (contentLen > 0 ? contentLen : 1);
        } else if (tag == 0x86) {   // FloatingPoint
            auto [lenConsumed, contentLen] = berDecodeLength(pdu, i + 1);
            if (contentLen >= 5 && i + 1 + lenConsumed + 5 <= pdu.size()) {
                quint32 raw = 0;
                for (int k = 0; k < 4; ++k)
                    raw = (raw << 8) | static_cast<quint8>(pdu.at(i + 1 + lenConsumed + 1 + k));
                float f; memcpy(&f, &raw, sizeof(f));
                value = static_cast<double>(f);
            }
            i = i + 1 + lenConsumed + (contentLen > 0 ? contentLen : 1);
        } else if (tag == 0x84 || tag == 0x85) {   // Integer
            auto [lenConsumed, contentLen] = berDecodeLength(pdu, i + 1);
            if (contentLen >= 1 && i + 1 + lenConsumed + contentLen <= pdu.size()) {
                qint32 iv = 0;
                for (int k = 0; k < contentLen; ++k)
                    iv = (iv << 8) | static_cast<quint8>(pdu.at(i + 1 + lenConsumed + k));
                if (contentLen < 4 && (static_cast<quint8>(pdu.at(i + 1 + lenConsumed)) & 0x80))
                    iv |= (~0) << (contentLen * 8);
                value = static_cast<int>(iv);
            }
            i = i + 1 + lenConsumed + (contentLen > 0 ? contentLen : 1);
        } else {
            i++;
        }
    }

    // 落地：匹配模型并更新（触发 Report）；解析不到则仅回 success
    if (hasRef && value.isValid() && m_pointModel) {
        const int row = m_pointModel->findRowByRef(ref);
        if (row >= 0) {
            const auto &pt = m_pointModel->pointAt(row);
            if (pt.pointType == 1 && value.userType() == QMetaType::Bool)
                m_pointModel->setYXValue(row, value.toBool());
            else if (pt.pointType == 2)
                m_pointModel->setYCSimValue(row, value.toDouble());
        }
    }

    // MMS Write Response: [0xA1] [length] [invokeId-TLV] [service(0x06)] [success(0)]
    QByteArray payload;

    // invokeId
    payload.append(char(0x02));
    if (invokeId >= 0 && invokeId <= 127) {
        payload.append(char(0x01));
        payload.append(static_cast<char>(invokeId));
    } else {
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
    writeRaw(client, resp);
}

// ================= Report 发送 =================
void Iec61850Server::onDataChanged(const QString &ied, const QString &ref,
                                   const QVariant &value, quint8 quality)
{
    if (m_backend == BackendPorted) {
        m_ported->onDataChanged(ied, ref, value, quality);
        return;
    }
    if (m_state != Running) return;

    // 无在线客户端时缓存数据变化，客户端接入后补发
    if (m_clients.isEmpty()) {
        PendingChange change;
        change.ied = ied;
        change.ref = ref;
        change.value = value;
        change.quality = quality;
        // 限制离线缓存上限，避免无客户端长期自动模拟导致内存无限增长；超出时丢弃最旧记录
        constexpr int kMaxPendingChanges = 1000;
        if (m_pendingChanges.size() >= kMaxPendingChanges)
            m_pendingChanges.removeFirst();
        m_pendingChanges.append(change);
        return;
    }

    // 在线客户端：先入队，由 0ms 合并定时器统一发送，避免逐点多次系统调用
    sendReport(ied, ref, value, quality);
}

void Iec61850Server::flushPendingTo(QTcpSocket *client)
{
    if (client->state() != QAbstractSocket::ConnectedState) return;
    if (m_pendingChanges.isEmpty()) return;

    for (const auto &change : qAsConst(m_pendingChanges))
        sendReport(change.ied, change.ref, change.value, change.quality);

    const int count = m_pendingChanges.size();
    // 补发完成后清空缓存，避免后续客户端重复收到过期数据
    m_pendingChanges.clear();

    emit eventOccurred(QString("已补发 %1 条离线期间缓存的数据变化").arg(count));
}

void Iec61850Server::sendReport(const QString &ied, const QString &ref,
                                const QVariant &value, quint8 quality)
{
    // 在线客户端数据变化：追加到上报队列，合并定时器启动后统一发送
    PendingChange change;
    change.ied = ied;
    change.ref = ref;
    change.value = value;
    change.quality = quality;
    m_reportQueue.append(change);
    if (!m_reportFlushTimer.isActive())
        m_reportFlushTimer.start();
}

// 单个 InformationReport PDU 的完整 BER 编码（引用拆分为 domain + item）
QByteArray Iec61850Server::buildReport(const QString &ied, const QString &ref,
                                       const QVariant &value, quint8 quality,
                                       quint32 seq)
{
    Q_UNUSED(ied);
    // 标准 MMS InformationReport（ISO 9506-2 Unconfirmed-PDU [4] = 0xA4）
    const QString domain = ref.section('/', 0, 0);
    const QString item   = ref.section('/', 1);

    // invokeID (Unsigned32, BER INTEGER 4 字节)
    QByteArray invokeId;
    invokeId.append(char(0x02));
    invokeId.append(char(0x04));
    invokeId.append(static_cast<char>((seq >> 24) & 0xFF));
    invokeId.append(static_cast<char>((seq >> 16) & 0xFF));
    invokeId.append(static_cast<char>((seq >> 8) & 0xFF));
    invokeId.append(static_cast<char>(seq & 0xFF));

    // variableAccessSpecification [0]：domainSpecific 引用
    const QByteArray dBytes = domain.toUtf8();
    const QByteArray iBytes = item.toUtf8();
    QByteArray dsBody;
    dsBody.append(char(0x1A));
    dsBody.append(berLengthEncode(dBytes.size()));
    dsBody.append(dBytes);
    dsBody.append(char(0x1A));
    dsBody.append(berLengthEncode(iBytes.size()));
    dsBody.append(iBytes);

    QByteArray domainSpecific;
    domainSpecific.append(char(0x81));              // domainSpecific [1]
    domainSpecific.append(berLengthEncode(dsBody.size()));
    domainSpecific.append(dsBody);

    QByteArray name;
    name.append(char(0xA0));                        // name [0] IMPLICIT ObjectName
    name.append(berLengthEncode(domainSpecific.size()));
    name.append(domainSpecific);

    QByteArray listOfVariable;
    listOfVariable.append(char(0xA0));              // listOfVariable [0] SEQUENCE OF
    listOfVariable.append(berLengthEncode(name.size()));
    listOfVariable.append(name);

    QByteArray varAccessSpec;
    varAccessSpec.append(char(0x80));               // variableAccessSpecification [0]
    varAccessSpec.append(berLengthEncode(listOfVariable.size()));
    varAccessSpec.append(listOfVariable);

    // listOfAccessResult [1]：success Data = structure { value, quality, time }
    QByteArray qualityData;
    qualityData.append(char(0x85));                 // unsigned [5]
    qualityData.append(char(0x01));
    qualityData.append(static_cast<char>(quality & 0xFF));

    const qint64 secs = QDateTime::currentSecsSinceEpoch();
    QByteArray timeData;
    timeData.append(char(0x84));                    // integer [4]
    timeData.append(char(0x04));
    timeData.append(static_cast<char>((secs >> 24) & 0xFF));
    timeData.append(static_cast<char>((secs >> 16) & 0xFF));
    timeData.append(static_cast<char>((secs >> 8) & 0xFF));
    timeData.append(static_cast<char>(secs & 0xFF));

    QByteArray structBody;
    structBody.append(encodeMmsValue(value));
    structBody.append(qualityData);
    structBody.append(timeData);

    QByteArray data;
    data.append(char(0xA1));                        // structure [1]
    data.append(berLengthEncode(structBody.size()));
    data.append(structBody);

    QByteArray success;
    success.append(char(0xA0));                     // success [0] IMPLICIT Data
    success.append(berLengthEncode(data.size()));
    success.append(data);

    QByteArray listOfAccessResult;
    listOfAccessResult.append(char(0xA1));          // listOfAccessResult [1]
    listOfAccessResult.append(berLengthEncode(success.size()));
    listOfAccessResult.append(success);

    // informationReport [0]
    QByteArray infoBody;
    infoBody.append(varAccessSpec);
    infoBody.append(listOfAccessResult);

    QByteArray infoReport;
    infoReport.append(char(0xA0));
    infoReport.append(berLengthEncode(infoBody.size()));
    infoReport.append(infoBody);

    // 组装 Unconfirmed-PDU
    QByteArray report;
    report.append(char(MMS_UNCONFIRMED));           // 0xA4
    QByteArray body;
    body.append(invokeId);
    body.append(infoReport);
    report.append(berLengthEncode(body.size()));
    report.append(body);

    return report;
}

// 合并上报队列：把本事件循环内积累的数据变化一次性发送，避免逐点多次写 socket
void Iec61850Server::flushReportQueue()
{
    if (m_state != Running) return;
    if (m_reportQueue.isEmpty()) return;

    // 分别组装 TPKT 与非 TPKT 客户端的聚合字节流（TCP 流式协议可安全拼接）
    QByteArray rawStream;
    QByteArray tpktStream;
    for (const auto &change : qAsConst(m_reportQueue)) {
        const QByteArray report = buildReport(change.ied, change.ref,
                                              change.value, change.quality,
                                              m_reportCount);
        rawStream.append(report);
        tpktStream.append(wrapTpktData(report));
        // 每条报告独立递增序号（invokeID），统计栏仅依赖计数器，
        // 逐条 emit 成本可忽略；此处不再逐条写日志
        ++m_reportCount;
        emit reportSent(change.ied, change.ref);
    }
    m_reportQueue.clear();

    // 每个连接一次 write 调用；发送前加锁保护在线客户端集合
    QMutexLocker lock(&m_mutex);
    for (auto *client : qAsConst(m_clients)) {
        if (client->state() != QAbstractSocket::ConnectedState) continue;
        if (m_tpktClients.contains(client))
            writeRaw(client, tpktStream);
        else
            writeRaw(client, rawStream);
    }
}

// ================= 状态管理 =================
void Iec61850Server::setState(ServerState s)
{
    if (m_state == s) return;
    m_state = s;
    emit stateChanged(s);
}
