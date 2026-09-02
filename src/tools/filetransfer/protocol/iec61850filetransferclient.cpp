#include "iec61850filetransferclient.h"

#include <QFile>
#include <QFileInfo>

namespace FileTransfer {

// ====================================================================
// MMS 常量
// ====================================================================

/// PDU 类型标签
static constexpr quint8 TAG_CONFIRMED_REQ = 0xA0;   /// Confirmed-RequestPDU [0]
static constexpr quint8 TAG_CONFIRMED_RESP = 0xA1;  /// Confirmed-ResponsePDU [1]
static constexpr quint8 TAG_CONFIRMED_ERR = 0xA2;   /// Confirmed-ErrorPDU [2]
static constexpr quint8 TAG_INITIATE_REQ = 0xA8;    /// Initiate-RequestPDU [8]
static constexpr quint8 TAG_INITIATE_RESP = 0xA9;   /// Initiate-ResponsePDU [9]

/// MMS 操作号（context tag 编码：opcode >= 31 用长形式）
/// FileOpen  = 72 → BF 48 (constructed)
/// FileRead  = 73 → 9F 49 (primitive)
/// FileClose = 74 → BF 4A (constructed)
/// FileDir   = 77 → BF 4D (constructed)
static constexpr quint8 TAG_FILEOPEN_REQ = 0xBF;
static constexpr quint8 TAG_FILEOPEN_BYTE = 0x48;
static constexpr quint8 TAG_FILEREAD_REQ = 0x9F;
static constexpr quint8 TAG_FILEREAD_BYTE = 0x49;
static constexpr quint8 TAG_FILECLOSE_REQ = 0xBF;
static constexpr quint8 TAG_FILECLOSE_BYTE = 0x4A;
static constexpr quint8 TAG_FILEDIR_REQ = 0xBF;
static constexpr quint8 TAG_FILEDIR_BYTE = 0x4D;

/// GRAFSTR (Universal OctetString)
static constexpr quint8 TAG_GRAFSTR = 0x19;

/// invoke ID
static constexpr quint8 TAG_INVOKE_ID = 0x02;

// ====================================================================
// 构造与析构
// ====================================================================

Iec61850FileTransferClient::Iec61850FileTransferClient(QObject *parent)
    : IFileTransferClient(parent)
{
    m_socket = new QTcpSocket(this);

    connect(m_socket, &QTcpSocket::connected,
            this, &Iec61850FileTransferClient::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected,
            this, &Iec61850FileTransferClient::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::readyRead,
            this, &Iec61850FileTransferClient::onSocketReadyRead);
    connect(m_socket, &QAbstractSocket::errorOccurred,
            this, &Iec61850FileTransferClient::onSocketError);

    // 值成员默认不属于 QObject 对象树；设为子对象后可随客户端迁移线程。
    m_timeoutTimer.setParent(this);
    m_timeoutTimer.setSingleShot(true);
    connect(&m_timeoutTimer, &QTimer::timeout,
            this, &Iec61850FileTransferClient::onTimeout);
}

Iec61850FileTransferClient::~Iec61850FileTransferClient()
{
    if (m_transferActive)
        cancelTransfer();
}

// ====================================================================
// 连接管理
// ====================================================================

void Iec61850FileTransferClient::connectToHost(const ConnectionParam &param)
{
    m_param = param;
    m_phase = ConnPhase::Idle;
    m_recvBuffer.clear();
    m_timeoutMs = qMax(1, param.timeoutMs);

    emit protocolLog(QStringLiteral("INFO"),
        QStringLiteral("连接到 %1:%2 (IEC 61850 MMS)")
            .arg(param.host).arg(param.port));

    m_timeoutTimer.start(m_timeoutMs);
    m_socket->connectToHost(param.host, param.port);
}

void Iec61850FileTransferClient::disconnectFromHost()
{
    m_timeoutTimer.stop();
    m_phase = ConnPhase::Idle;
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->disconnectFromHost();
    emit protocolLog(QStringLiteral("INFO"), QStringLiteral("断开连接"));
    if (m_socket->state() == QAbstractSocket::UnconnectedState)
        emit disconnected();
}

// ====================================================================
// 文件操作入口
// ====================================================================

void Iec61850FileTransferClient::listFiles(const QString &remotePath)
{
    m_pendingListPath = remotePath;
    m_pendingDirectoryEntries.clear();
    m_listingActive = true;
    m_listingCancelRequested = false;
    m_nextInvokeId = (m_nextInvokeId % 255) + 1;

    const QByteArray req = buildFileDirRequest(m_nextInvokeId, remotePath);
    m_pendingInvokeId = m_nextInvokeId;
    m_pendingService = 77;
    const QByteArray frame = tpktWrap(buildMmsDataTransfer(req));
    m_timeoutTimer.start(m_timeoutMs);

    emit protocolLog(QStringLiteral("TX"),
        QStringLiteral("FileDirectory 请求：%1").arg(remotePath));
    sendRaw(frame);
}

void Iec61850FileTransferClient::downloadFile(const QString &remotePath, const QString &localPath)
{
    m_localFilePath = localPath;
    m_bytesReceived = 0;
    m_expectedFileSize = 0;
    m_expectedFileSizeKnown = false;
    m_moreFollows = true;
    m_transferActive = true;
    m_frsmId = -1;
    m_localFile = std::make_unique<QSaveFile>(m_localFilePath);
    if (!m_localFile->open(QIODevice::WriteOnly)) {
        m_localFile.reset();
        m_transferActive = false;
        emit errorOccurred(QStringLiteral("无法创建本地文件：%1").arg(m_localFilePath));
        emit transferFinished(false, QStringLiteral("本地文件创建失败"));
        return;
    }

    m_nextInvokeId = (m_nextInvokeId % 255) + 1;
    const QByteArray req = buildFileOpenRequest(m_nextInvokeId, remotePath);
    m_pendingInvokeId = m_nextInvokeId;
    m_pendingService = 72;
    const QByteArray frame = tpktWrap(buildMmsDataTransfer(req));
    m_timeoutTimer.start(m_timeoutMs);

    emit protocolLog(QStringLiteral("TX"),
        QStringLiteral("FileOpen 请求：%1").arg(remotePath));
    sendRaw(frame);
}

void Iec61850FileTransferClient::cancelTransfer()
{
    if (m_listingActive) {
        m_listingCancelRequested = true;
        emit protocolLog(QStringLiteral("INFO"), QStringLiteral("用户取消目录读取"));
        return;
    }
    if (!m_transferActive)
        return;
    m_timeoutTimer.stop();
    if (m_frsmId >= 0) {
        m_nextInvokeId = (m_nextInvokeId % 255) + 1;
        const QByteArray req = buildFileCloseRequest(m_nextInvokeId, m_frsmId);
        sendRaw(tpktWrap(buildMmsDataTransfer(req)));
        m_frsmId = -1;
    }
    finishDownload(false, QStringLiteral("用户取消传输"));
}

// ====================================================================
// BER 编码辅助
// ====================================================================

QByteArray Iec61850FileTransferClient::berLen(int len)
{
    QByteArray out;
    if (len <= 127) {
        out.append(static_cast<char>(len));
    } else if (len <= 255) {
        out.append(char(0x81));
        out.append(static_cast<char>(len));
    } else {
        out.append(char(0x82));
        out.append(static_cast<char>((len >> 8) & 0xFF));
        out.append(static_cast<char>(len & 0xFF));
    }
    return out;
}

QByteArray Iec61850FileTransferClient::berTlv(quint8 tag, const QByteArray &content)
{
    QByteArray out;
    out.append(static_cast<char>(tag));
    out.append(berLen(content.size()));
    out.append(content);
    return out;
}

// ====================================================================
// ASN.1 解码辅助
// ====================================================================

Iec61850FileTransferClient::Asn1Tlv
Iec61850FileTransferClient::asn1Read(const QByteArray &buf, int offset)
{
    Asn1Tlv t;
    if (offset >= buf.size()) return t;

    t.tag = static_cast<quint8>(buf[offset]);
    t.tagNumber = t.tag & 0x1F;
    int pos = offset + 1;
    if (t.tagNumber == 0x1F) {
        t.tagNumber = 0;
        quint8 part = 0;
        do {
            if (pos >= buf.size()) return t;
            part = static_cast<quint8>(buf[pos++]);
            t.tagNumber = (t.tagNumber << 7) | (part & 0x7F);
        } while ((part & 0x80) != 0);
    }
    int len = 0;

    if (pos >= buf.size()) return t;
    const quint8 first = static_cast<quint8>(buf[pos]);
    pos++;

    if (first <= 127) {
        len = first;
    } else if (first == 0x81) {
        if (pos >= buf.size()) return t;
        len = static_cast<quint8>(buf[pos]);
        pos++;
    } else if (first == 0x82) {
        if (pos + 1 >= buf.size()) return t;
        len = (static_cast<quint8>(buf[pos]) << 8)
            | static_cast<quint8>(buf[pos + 1]);
        pos += 2;
    } else {
        return t;
    }

    t.contentLen = len;
    t.contentPos = pos;
    t.totalLen = pos + len - offset;
    t.valid = (pos + len) <= buf.size();
    return t;
}

QByteArray Iec61850FileTransferClient::asn1ContentOf(const QByteArray &buf, int offset, quint8 expectedTag)
{
    const Asn1Tlv t = asn1Read(buf, offset);
    if (!t.valid || t.tag != expectedTag)
        return {};
    return buf.mid(t.contentPos, t.contentLen);
}

// ====================================================================
// 协议栈构建
// ====================================================================

QByteArray Iec61850FileTransferClient::tpktWrap(const QByteArray &payload)
{
    QByteArray cotp;
    cotp.append(char(0x02)); // LI
    cotp.append(char(0xF0)); // DT PDU
    cotp.append(char(0x80)); // EOT=1
    cotp.append(payload);

    QByteArray tpkt;
    tpkt.append(char(0x03)); // version
    tpkt.append(char(0x00));
    tpkt.append(static_cast<char>((4 + cotp.size()) >> 8));
    tpkt.append(static_cast<char>((4 + cotp.size()) & 0xFF));
    tpkt.append(cotp);
    return tpkt;
}

QByteArray Iec61850FileTransferClient::buildCotpCr()
{
    return QByteArray::fromHex(
        "03000016"   // TPKT header
        "11e00000000100c0010dc1020001c2020001"); // COTP CR
}

QByteArray Iec61850FileTransferClient::buildSessionConnect(const QByteArray &cpData)
{
    QByteArray spdu;
    spdu.append(char(0x0D)); // CONNECT SPDU type

    // Session header + connect data
    QByteArray connectData;
    connectData.append(QByteArray::fromHex("050613010016010214020002"));
    // Token data
    connectData.append(QByteArray::fromHex("34020001"));
    // Connect data param
    connectData.append(char(0xC1));
    connectData.append(berLen(cpData.size()));
    connectData.append(cpData);

    spdu.append(static_cast<char>(connectData.size() + 1));
    spdu.append(connectData);
    return spdu;
}

QByteArray Iec61850FileTransferClient::buildCp(const QByteArray &userPdu)
{
    // CP [31] SEQUENCE
    QByteArray inner;

    // mode-parameters
    inner.append(QByteArray::fromHex("a003800101"));

    // presentation-context-definition-result-list
    QByteArray resultList;
    resultList.append(QByteArray::fromHex("8102000082020000"));
    inner.append(berTlv(0xA2, resultList));

    // user-data
    QByteArray userData;
    // a4 hcList
    QByteArray hcList;
    hcList.append(QByteArray::fromHex("88020600"));
    // 61 fully-encoded-data
    QByteArray encodedData;
    QByteArray pdvList;
    pdvList.append(QByteArray::fromHex("020103"));
    pdvList.append(berTlv(0xA0, userPdu));
    encodedData.append(berTlv(0x30, pdvList));
    hcList.append(berTlv(0x61, encodedData));
    userData.append(berTlv(0xA4, hcList));
    inner.append(userData);

    return berTlv(0x31, inner);
}

QByteArray Iec61850FileTransferClient::buildAarq()
{
    QByteArray aarq;
    aarq.append(char(0xA0)); // APPLICATION 0 (AARQ)
    // 内容构建后填充

    QByteArray content;
    // protocol-version
    content.append(QByteArray::fromHex("80020780"));

    // called-AP-title
    QByteArray apTitle;
    apTitle.append(QByteArray::fromHex("06052b0a030001"));
    content.append(berTlv(0xA1, apTitle));

    // called-AP-identifier
    QByteArray apId;
    apId.append(QByteArray::fromHex("06042b4e0f21"));
    content.append(berTlv(0xA2, apId));

    // called-AE-qualifier
    QByteArray aeQual;
    aeQual.append(QByteArray::fromHex("020121"));
    content.append(berTlv(0xA3, aeQual));

    // calling-AP-title
    QByteArray callApTitle;
    callApTitle.append(QByteArray::fromHex("06042b4e0f69"));
    content.append(berTlv(0xA6, callApTitle));

    // calling-AE-qualifier
    QByteArray callAeQual;
    callAeQual.append(QByteArray::fromHex("020169"));
    content.append(berTlv(0xA7, callAeQual));

    // user-information = EXTERNAL(A0)
    QByteArray mmsInit = buildMmsInitiate();
    QByteArray external;
    external.append(QByteArray::fromHex("020103"));  // abstract-syntax
    external.append(berTlv(0xA0, mmsInit));
    content.append(berTlv(0xBE, berTlv(0x28, external)));

    aarq.append(berLen(content.size()));
    aarq.append(content);
    return aarq;
}

QByteArray Iec61850FileTransferClient::buildMmsInitiate()
{
    QByteArray content;
    // [0] max-serv-outstanding-calling = 64000
    content.append(berTlv(0x80, QByteArray::fromHex("00FA00")));
    // [1] max-serv-outstanding-called = 5
    content.append(berTlv(0x81, QByteArray(1, char(0x05))));
    // [2] max-number-nested-calls = 5
    content.append(berTlv(0x82, QByteArray(1, char(0x05))));
    // [3] proposed-version = 1
    content.append(berTlv(0x83, QByteArray(1, char(0x01))));
    // [4] mms-init-detail
    QByteArray detail;
    detail.append(berTlv(0x80, QByteArray::fromHex("0001")));           // version=1
    detail.append(berTlv(0x81, QByteArray::fromHex("050000")));          // param support
    detail.append(berTlv(0x82, QByteArray::fromHex("03FFFFFFFFFFFFFFFFFF"))); // services
    content.append(berTlv(0xA4, detail));

    return berTlv(TAG_INITIATE_REQ, content);
}

QByteArray Iec61850FileTransferClient::buildMmsConfirmedRequest(quint8 invokeId, const QByteArray &serviceData)
{
    QByteArray content;
    content.append(berTlv(TAG_INVOKE_ID, QByteArray(1, static_cast<char>(invokeId))));
    content.append(serviceData);
    return berTlv(TAG_CONFIRMED_REQ, content);
}

QByteArray Iec61850FileTransferClient::buildMmsDataTransfer(const QByteArray &mmsPdu)
{
    // Session Give-Tokens/Data SPDU followed by Presentation fully-encoded-data.
    QByteArray pdvList;
    pdvList.append(QByteArray::fromHex("020103"));
    pdvList.append(berTlv(0xA0, mmsPdu));

    QByteArray session = QByteArray::fromHex("01000100");
    session.append(berTlv(0x61, berTlv(0x30, pdvList)));
    return session;
}

// ====================================================================
// MMS 文件操作 PDU 构建
// ====================================================================

QByteArray Iec61850FileTransferClient::buildFileDirRequest(
    quint8 invokeId, const QString &directory, const QString &continueAfter)
{
    // [77] BF 4D (constructed)
    QByteArray fileSpec;
    const QByteArray fname = directory.toUtf8();
    fileSpec.append(berTlv(TAG_GRAFSTR, fname));

    QByteArray content;
    content.append(berTlv(0xA0, fileSpec)); // filespec
    if (!continueAfter.isEmpty()) {
        QByteArray continuation;
        continuation.append(berTlv(TAG_GRAFSTR, continueAfter.toUtf8()));
        content.append(berTlv(0xA1, continuation));
    }

    const QByteArray opData = QByteArray(1, static_cast<char>(TAG_FILEDIR_REQ))
                           + QByteArray(1, static_cast<char>(TAG_FILEDIR_BYTE))
                           + berLen(content.size()) + content;
    return buildMmsConfirmedRequest(invokeId, opData);
}

QByteArray Iec61850FileTransferClient::buildFileOpenRequest(quint8 invokeId, const QString &filePath)
{
    // [72] BF 48 (constructed)
    QByteArray content;
    const QByteArray fname = filePath.toUtf8();
    content.append(berTlv(TAG_GRAFSTR, fname));

    // [1] initial-position = 0
    content.append(berTlv(0x81, QByteArray::fromHex("00000000")));

    const QByteArray opData = QByteArray(1, static_cast<char>(TAG_FILEOPEN_REQ))
                           + QByteArray(1, static_cast<char>(TAG_FILEOPEN_BYTE))
                           + berLen(content.size()) + content;
    return buildMmsConfirmedRequest(invokeId, opData);
}

QByteArray Iec61850FileTransferClient::buildFileReadRequest(quint8 invokeId, qint32 frsmId)
{
    // [73] 9F 49 (primitive) - frsmid as INTEGER
    QByteArray val;
    val.append(static_cast<char>((frsmId >> 24) & 0xFF));
    val.append(static_cast<char>((frsmId >> 16) & 0xFF));
    val.append(static_cast<char>((frsmId >> 8) & 0xFF));
    val.append(static_cast<char>(frsmId & 0xFF));

    const QByteArray opData = QByteArray(1, static_cast<char>(TAG_FILEREAD_REQ))
                           + QByteArray(1, static_cast<char>(TAG_FILEREAD_BYTE))
                           + berLen(val.size()) + val;
    return buildMmsConfirmedRequest(invokeId, opData);
}

QByteArray Iec61850FileTransferClient::buildFileCloseRequest(quint8 invokeId, qint32 frsmId)
{
    // [74] BF 4A (constructed)
    QByteArray content;
    content.append(berTlv(0x80, QByteArray::fromHex("00000000"))); // frsmid placeholder

    // 手动写入 frsmid 的实际值
    QByteArray frsmBytes;
    frsmBytes.append(static_cast<char>((frsmId >> 24) & 0xFF));
    frsmBytes.append(static_cast<char>((frsmId >> 16) & 0xFF));
    frsmBytes.append(static_cast<char>((frsmId >> 8) & 0xFF));
    frsmBytes.append(static_cast<char>(frsmId & 0xFF));
    content.clear();
    content.append(berTlv(0x80, frsmBytes));

    const QByteArray opData = QByteArray(1, static_cast<char>(TAG_FILECLOSE_REQ))
                           + QByteArray(1, static_cast<char>(TAG_FILECLOSE_BYTE))
                           + berLen(content.size()) + content;
    return buildMmsConfirmedRequest(invokeId, opData);
}

// ====================================================================
// MMS PDU 响应解码
// ====================================================================

void Iec61850FileTransferClient::handleMmsPdu(const QByteArray &pdu)
{
    if (pdu.isEmpty()) return;

    const quint8 tag = static_cast<quint8>(pdu[0]);

    if (tag == TAG_INITIATE_RESP) {
        handleInitiateResponse(pdu);
    } else if (tag == TAG_CONFIRMED_RESP) {
        // Confirmed-ResponsePDU [1]: invokeID(02) + [opcode] data
        const QByteArray inner = asn1ContentOf(pdu, 0, TAG_CONFIRMED_RESP);
        if (inner.isEmpty()) return;

        const Asn1Tlv invokeTlv = asn1Read(inner, 0);
        if (!invokeTlv.valid || invokeTlv.tag != TAG_INVOKE_ID
            || invokeTlv.contentLen < 1) {
            failCurrentOperation(QStringLiteral("MMS 响应缺少 invoke ID"));
            return;
        }
        const quint8 invokeId = static_cast<quint8>(inner[invokeTlv.contentPos]);
        if (invokeId != m_pendingInvokeId) {
            failCurrentOperation(QStringLiteral("MMS invoke ID 不匹配：期望 %1，收到 %2")
                .arg(m_pendingInvokeId).arg(invokeId));
            return;
        }

        const Asn1Tlv serviceTlv = asn1Read(inner, invokeTlv.totalLen);
        if (!serviceTlv.valid || serviceTlv.tagNumber != m_pendingService) {
            failCurrentOperation(QStringLiteral("MMS 服务响应类型不匹配"));
            return;
        }
        const QByteArray serviceData = inner.mid(serviceTlv.contentPos,
                                                 serviceTlv.contentLen);
        switch (serviceTlv.tagNumber) {
        case 77: handleFileDirResponse(serviceData, true); break;
        case 72: handleFileOpenResponse(serviceData); break;
        case 73: handleFileReadResponse(serviceData); break;
        case 74: handleFileCloseResponse(serviceData); break;
        default: break;
        }
    } else if (tag == TAG_CONFIRMED_ERR) {
        handleConfirmedError(pdu);
    }
}

void Iec61850FileTransferClient::handleInitiateResponse(const QByteArray &data)
{
    m_phase = ConnPhase::Ready;
    m_timeoutTimer.stop();
    emit protocolLog(QStringLiteral("INFO"), QStringLiteral("MMS Initiate 成功，连接就绪"));
    emit connected();
}

void Iec61850FileTransferClient::handleFileDirResponse(const QByteArray &data, bool isResponse)
{
    if (!m_listingActive)
        return;
    Q_UNUSED(isResponse);
    m_timeoutTimer.stop();

    const auto failListing = [this](const QString &message) {
        m_listingActive = false;
        if (m_listingCancelRequested) {
            m_listingCancelRequested = false;
            emit operationCancelled();
        } else {
            emit errorOccurred(message);
        }
    };

    // 查找 [0] directory list
    const Asn1Tlv listTlv = asn1Read(data, 0);
    if (!listTlv.valid || listTlv.tag != 0xA0) {
        failListing(QStringLiteral("FileDirectory 响应缺少目录列表"));
        return;
    }

    const QByteArray listData = data.mid(listTlv.contentPos, listTlv.contentLen);
    int listPos = 0;

    // SEQUENCE OF SEQUENCE
    const Asn1Tlv seqOfTlv = asn1Read(listData, listPos);
    if (!seqOfTlv.valid) {
        failListing(QStringLiteral("FileDirectory 目录列表编码非法"));
        return;
    }

    const QByteArray seqData = listData.mid(seqOfTlv.contentPos, seqOfTlv.contentLen);
    int seqPos = 0;

    while (seqPos < seqData.size()) {
        const Asn1Tlv entryTlv = asn1Read(seqData, seqPos);
        if (!entryTlv.valid || entryTlv.tag != 0x30)
            break;

        RemoteFileInfo info;
        const QByteArray entryData = seqData.mid(entryTlv.contentPos, entryTlv.contentLen);

        // [0] filenames
        const Asn1Tlv fnameContainer = asn1Read(entryData, 0);
        const QByteArray fnameContent = asn1ContentOf(entryData, 0, 0xA0);
        if (!fnameContent.isEmpty()) {
            const Asn1Tlv fnameTlv = asn1Read(fnameContent, 0);
            if (fnameTlv.valid) {
                info.name = QString::fromUtf8(
                    fnameContent.mid(fnameTlv.contentPos, fnameTlv.contentLen));
            }
        }

        // [1] file attributes
        const int attrOffset = fnameContainer.valid ? fnameContainer.totalLen : 0;
        const QByteArray attrContent = asn1ContentOf(entryData, attrOffset, 0xA1);
        if (!attrContent.isEmpty()) {
            // [0] file size
            const QByteArray sizeBytes = asn1ContentOf(attrContent, 0, 0x80);
            if (!sizeBytes.isEmpty() && sizeBytes.size() >= 4) {
                info.size = (static_cast<quint8>(sizeBytes[0]) << 24)
                          | (static_cast<quint8>(sizeBytes[1]) << 16)
                          | (static_cast<quint8>(sizeBytes[2]) << 8)
                          | static_cast<quint8>(sizeBytes[3]);
            }
        }

        // 判断是否为目录（名称末尾 "/"）
        info.isDirectory = info.name.endsWith(QLatin1Char('/'));
        info.fullPath = m_pendingListPath.endsWith(QLatin1Char('/'))
            ? m_pendingListPath + info.name
            : m_pendingListPath + QLatin1Char('/') + info.name;

        m_pendingDirectoryEntries.append(info);
        seqPos += entryTlv.totalLen;
    }

    // 检查 moreFollows
    bool moreFollows = false;
    const int pos = listTlv.totalLen;
    if (pos < data.size()) {
        const QByteArray moreBytes = asn1ContentOf(data, pos, 0x81);
        if (!moreBytes.isEmpty())
            moreFollows = moreBytes[0] != 0x00;
    }
    m_moreFollows = moreFollows;

    emit protocolLog(QStringLiteral("RX"),
        QStringLiteral("FileDirectory 累计返回 %1 个条目")
            .arg(m_pendingDirectoryEntries.size()));

    if (m_listingCancelRequested) {
        m_listingActive = false;
        m_listingCancelRequested = false;
        emit operationCancelled();
        return;
    }

    if (m_moreFollows) {
        if (m_pendingDirectoryEntries.isEmpty()) {
            failListing(QStringLiteral("FileDirectory 分页响应没有 continuation 文件名"));
            return;
        }
        const QString continueAfter = m_pendingDirectoryEntries.constLast().name;
        m_nextInvokeId = (m_nextInvokeId % 255) + 1;
        const QByteArray req = buildFileDirRequest(
            m_nextInvokeId, m_pendingListPath, continueAfter);
        m_pendingInvokeId = m_nextInvokeId;
        m_pendingService = 77;
        m_timeoutTimer.start(m_timeoutMs);
        sendRaw(tpktWrap(buildMmsDataTransfer(req)));
        return;
    }

    m_listingActive = false;
    emit fileListReceived(m_pendingListPath, m_pendingDirectoryEntries);
}

void Iec61850FileTransferClient::failCurrentOperation(const QString &message)
{
    m_timeoutTimer.stop();
    if (m_listingActive) {
        m_listingActive = false;
        if (m_listingCancelRequested) {
            m_listingCancelRequested = false;
            emit operationCancelled();
        } else {
            emit errorOccurred(message);
        }
        return;
    }
    emit errorOccurred(message);
    if (m_transferActive)
        finishDownload(false, message);
}

void Iec61850FileTransferClient::handleFileOpenResponse(const QByteArray &data)
{
    m_timeoutTimer.stop();

    // frsmid [0]
    const Asn1Tlv frsmTlv = asn1Read(data, 0);
    const QByteArray frsmBytes = asn1ContentOf(data, 0, 0x80);
    if (!frsmBytes.isEmpty() && frsmBytes.size() >= 4) {
        m_frsmId = (static_cast<quint8>(frsmBytes[0]) << 24)
                 | (static_cast<quint8>(frsmBytes[1]) << 16)
                 | (static_cast<quint8>(frsmBytes[2]) << 8)
                 | static_cast<quint8>(frsmBytes[3]);
    }
    if (m_frsmId < 0) {
        emit errorOccurred(QStringLiteral("FileOpen 响应缺少有效 frsmID"));
        finishDownload(false, QStringLiteral("FileOpen 响应非法"));
        return;
    }

    // file attributes [1]
    const QByteArray attrContent = asn1ContentOf(
        data, frsmTlv.valid ? frsmTlv.totalLen : 0, 0xA1);
    if (!attrContent.isEmpty()) {
        const QByteArray sizeBytes = asn1ContentOf(attrContent, 0, 0x80);
        if (!sizeBytes.isEmpty() && sizeBytes.size() >= 4) {
            m_expectedFileSize = (static_cast<quint8>(sizeBytes[0]) << 24)
                              | (static_cast<quint8>(sizeBytes[1]) << 16)
                              | (static_cast<quint8>(sizeBytes[2]) << 8)
                               | static_cast<quint8>(sizeBytes[3]);
            m_expectedFileSizeKnown = true;
        }
    }

    emit protocolLog(QStringLiteral("RX"),
        QStringLiteral("FileOpen 成功 (frsmid=%1, size=%2)")
            .arg(m_frsmId).arg(m_expectedFileSize));

    // 立即发送第一次 FileRead
    m_nextInvokeId = (m_nextInvokeId % 255) + 1;
    const QByteArray req = buildFileReadRequest(m_nextInvokeId, m_frsmId);
    m_pendingInvokeId = m_nextInvokeId;
    m_pendingService = 73;
    m_timeoutTimer.start(m_timeoutMs);
    sendRaw(tpktWrap(buildMmsDataTransfer(req)));
}

void Iec61850FileTransferClient::handleFileReadResponse(const QByteArray &data)
{
    m_timeoutTimer.stop();

    // [0] file data (octet string)
    const Asn1Tlv fileDataTlv = asn1Read(data, 0);
    if (!fileDataTlv.valid || fileDataTlv.tag != 0x80) {
        failCurrentOperation(QStringLiteral("FileRead 响应缺少文件数据"));
        return;
    }
    const QByteArray dataContent = asn1ContentOf(data, 0, 0x80);
    if (!dataContent.isEmpty()) {
        if (!writeSegmentToFile(dataContent))
            return;
        m_bytesReceived += dataContent.size();
        emit transferProgress(m_bytesReceived,
                              m_expectedFileSizeKnown ? m_expectedFileSize : 0);
    }

    // [1] moreFollows
    bool moreFollows = true; // 默认为 true
    const int nextOffset = fileDataTlv.valid ? fileDataTlv.totalLen : 0;
    if (nextOffset < data.size()) {
        const QByteArray moreBytes = asn1ContentOf(data, nextOffset, 0x81);
        if (!moreBytes.isEmpty()) {
            moreFollows = (moreBytes[0] != 0x00);
        }
    }
    m_moreFollows = moreFollows;

    if (m_moreFollows) {
        // 继续读取
        m_nextInvokeId = (m_nextInvokeId % 255) + 1;
        const QByteArray req = buildFileReadRequest(m_nextInvokeId, m_frsmId);
        m_pendingInvokeId = m_nextInvokeId;
        m_pendingService = 73;
        m_timeoutTimer.start(m_timeoutMs);
        sendRaw(tpktWrap(buildMmsDataTransfer(req)));
    } else {
        // 读取完成，发送 FileClose
        m_nextInvokeId = (m_nextInvokeId % 255) + 1;
        const QByteArray req = buildFileCloseRequest(m_nextInvokeId, m_frsmId);
        m_pendingInvokeId = m_nextInvokeId;
        m_pendingService = 74;
        m_timeoutTimer.start(m_timeoutMs);
        sendRaw(tpktWrap(buildMmsDataTransfer(req)));
        emit protocolLog(QStringLiteral("TX"),
            QStringLiteral("FileClose (frsmid=%1)").arg(m_frsmId));
    }
}

void Iec61850FileTransferClient::handleFileCloseResponse(const QByteArray &data)
{
    Q_UNUSED(data);
    m_timeoutTimer.stop();
    m_frsmId = -1;

    emit protocolLog(QStringLiteral("RX"), QStringLiteral("FileClose 确认"));
    finishDownload(true, QStringLiteral("下载完成"));
}

void Iec61850FileTransferClient::handleConfirmedError(const QByteArray &data)
{
    m_timeoutTimer.stop();

    // 解析 invokeID 和错误信息
    const QByteArray inner = asn1ContentOf(data, 0, TAG_CONFIRMED_ERR);
    const QByteArray invokeBytes = asn1ContentOf(inner, 0, TAG_INVOKE_ID);
    quint8 invokeId = 0;
    if (!invokeBytes.isEmpty())
        invokeId = static_cast<quint8>(invokeBytes[0]);

    const QString errMsg = QStringLiteral("MMS 错误 (invoke=%1)").arg(invokeId);
    emit protocolLog(QStringLiteral("ERROR"), errMsg);
    if (m_listingActive) {
        m_listingActive = false;
        if (m_listingCancelRequested) {
            m_listingCancelRequested = false;
            emit operationCancelled();
        } else {
            emit errorOccurred(errMsg);
        }
        return;
    }
    emit errorOccurred(errMsg);
    finishDownload(false, errMsg);
}

// ====================================================================
// TPKT/COTP/Session 解析
// ====================================================================

void Iec61850FileTransferClient::onSocketConnected()
{
    m_recvBuffer.clear();
    m_phase = ConnPhase::TpduWaitCc;

    // 发送 COTP CR
    const QByteArray cr = buildCotpCr();
    m_socket->write(cr);

    emit protocolLog(QStringLiteral("TX"), QStringLiteral("COTP CR 已发送"));
}

void Iec61850FileTransferClient::onSocketDisconnected()
{
    m_timeoutTimer.stop();
    m_phase = ConnPhase::Idle;
    m_listingActive = false;
    emit protocolLog(QStringLiteral("INFO"), QStringLiteral("连接已断开"));
    emit disconnected();
}

void Iec61850FileTransferClient::onSocketReadyRead()
{
    const QByteArray newData = m_socket->readAll();
    m_recvBuffer.append(newData);
    constexpr int MAX_RAW_LOG_BYTES = 1024;
    emit rawFrame(false, QByteArray(newData.constData(),
                                   qMin(newData.size(), MAX_RAW_LOG_BYTES)));

    // 完整 TPKT 帧解析循环
    while (m_recvBuffer.size() >= 4) {
        if (static_cast<quint8>(m_recvBuffer[0]) != 0x03
            || static_cast<quint8>(m_recvBuffer[1]) != 0x00) {
            m_recvBuffer.remove(0, 1);
            continue;
        }

        const int tpduLen = (static_cast<quint8>(m_recvBuffer[2]) << 8)
                          | static_cast<quint8>(m_recvBuffer[3]);
        if (tpduLen < 4 || m_recvBuffer.size() < tpduLen)
            break;

        const QByteArray frame = m_recvBuffer.left(tpduLen);
        m_recvBuffer.remove(0, tpduLen);

        // 解析 COTP TPDU 类型
        if (frame.size() < 5) continue;
        const quint8 tpduType = static_cast<quint8>(frame[4]);

        if (tpduType == 0xD0) {
            // COTP CC (Connection Confirm)
            emit protocolLog(QStringLiteral("INFO"), QStringLiteral("COTP CC 已接收"));
            // 发送 Session CONNECT + CP + AARQ + MMS Initiate
            const QByteArray aarq = buildAarq();
            const QByteArray cp = buildCp(aarq);
            const QByteArray sessionConnect = buildSessionConnect(cp);
            m_socket->write(tpktWrap(sessionConnect));
            emit protocolLog(QStringLiteral("TX"), QStringLiteral("Session CONNECT + MMS Initiate 已发送"));
        } else if (tpduType == 0xF0) {
            // DT PDU (Data Transfer)
            if (frame.size() > 7) {
                const QByteArray sessionData = frame.mid(7);
                processSessionData(sessionData);
            }
        }
    }
}

void Iec61850FileTransferClient::processSessionData(const QByteArray &data)
{
    if (data.isEmpty()) return;

    // 检查 Session ACCEPT (0x0E)
    if (data[0] == char(0x0E)) {
        m_phase = ConnPhase::SessionWaitAccept;
        // 查找 MMS PDU 在 session data 中的位置
        // Session SPDU 后面是 COSP/COPP 数据
        if (data.size() > 3) {
            // 查找 0x61 (COPP) 和内部的 MMS PDU
            for (int i = 0; i < data.size() - 1; i++) {
                if (static_cast<quint8>(data[i]) == 0x61) {
                    // COPP outer tag，跳过长度找到内部
                    const Asn1Tlv coppTlv = asn1Read(data, i);
                    if (coppTlv.valid && coppTlv.contentLen > 0) {
                        // 查找 0x30 (SEQUENCE) 和内部 0xA0 (single-ASN.1-type)
                        for (int j = coppTlv.contentPos;
                             j < coppTlv.contentPos + coppTlv.contentLen - 1; j++) {
                            if (static_cast<quint8>(data[j]) == 0xA0) {
                                const Asn1Tlv seqTlv = asn1Read(data, j);
                                if (seqTlv.valid) {
                                    // 找 MMS PDU：跳过 02 01 03 前缀
                                    for (int k = seqTlv.contentPos;
                                         k < seqTlv.contentPos + seqTlv.contentLen - 1; k++) {
                                        const quint8 b = static_cast<quint8>(data[k]);
                                        if (b == TAG_INITIATE_RESP
                                            || b == TAG_CONFIRMED_RESP
                                            || b == TAG_CONFIRMED_ERR) {
                                            handleMmsPdu(data.mid(k));
                                            return;
                                        }
                                    }
                                }
                                break;
                            }
                        }
                    }
                    break;
                }
            }
        }
        return;
    }

    // 普通数据帧：查找 MMS PDU
    if (m_phase == ConnPhase::Ready) {
        for (int i = 0; i < data.size(); i++) {
            const quint8 b = static_cast<quint8>(data[i]);
            if (b == TAG_INITIATE_RESP
                || b == TAG_CONFIRMED_RESP
                || b == TAG_CONFIRMED_ERR) {
                const Asn1Tlv tlv = asn1Read(data, i);
                if (tlv.valid) {
                    handleMmsPdu(data.mid(i, tlv.totalLen));
                }
                return;
            }
        }
    }
}

void Iec61850FileTransferClient::onSocketError(QAbstractSocket::SocketError)
{
    const QString err = m_socket->errorString();
    emit protocolLog(QStringLiteral("ERROR"), QStringLiteral("TCP 错误：%1").arg(err));
    emit errorOccurred(err);
    finishDownload(false, err);
}

void Iec61850FileTransferClient::onTimeout()
{
    if (m_listingActive && m_listingCancelRequested) {
        m_listingActive = false;
        m_listingCancelRequested = false;
        emit operationCancelled();
        return;
    }
    m_listingActive = false;
    emit protocolLog(QStringLiteral("ERROR"), QStringLiteral("操作超时"));
    emit errorOccurred(QStringLiteral("操作超时"));
    finishDownload(false, QStringLiteral("操作超时"));
}

// ====================================================================
// 工具方法
// ====================================================================

bool Iec61850FileTransferClient::writeSegmentToFile(const QByteArray &data)
{
    if (!m_localFile) {
        m_localFile = std::make_unique<QSaveFile>(m_localFilePath);
        if (!m_localFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit errorOccurred(QStringLiteral("无法创建本地文件：%1").arg(m_localFilePath));
            finishDownload(false, QStringLiteral("本地文件创建失败"));
            return false;
        }
    }
    if (m_localFile->write(data) != data.size()) {
        emit errorOccurred(QStringLiteral("写入本地文件失败：%1").arg(m_localFilePath));
        finishDownload(false, QStringLiteral("本地文件写入失败"));
        return false;
    }
    return true;
}

void Iec61850FileTransferClient::finishDownload(bool success, const QString &message)
{
    m_timeoutTimer.stop();

    bool completed = success;
    QString completedMessage = message;
    if (completed && m_expectedFileSizeKnown
        && m_expectedFileSize != m_bytesReceived) {
        completed = false;
        completedMessage = QStringLiteral("文件大小校验失败：期望 %1，收到 %2")
            .arg(m_expectedFileSize).arg(m_bytesReceived);
    }
    if (m_localFile) {
        if (completed) {
            completed = m_localFile->commit();
            if (!completed)
                completedMessage = QStringLiteral("本地文件提交失败");
        } else {
            m_localFile->cancelWriting();
        }
        m_localFile.reset();
    }

    if (completed) {
        emit protocolLog(QStringLiteral("INFO"),
            QStringLiteral("传输完成：%1 (%2 字节)")
                .arg(m_localFilePath).arg(m_bytesReceived));
    }

    m_transferActive = false;
    m_frsmId = -1;
    m_pendingInvokeId = 0;
    m_pendingService = -1;
    m_moreFollows = false;
    emit transferFinished(completed, completedMessage);
}

void Iec61850FileTransferClient::sendRaw(const QByteArray &data)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;
    m_socket->write(data);
    m_socket->flush();
    emit rawFrame(true, data);
}

} // namespace FileTransfer
