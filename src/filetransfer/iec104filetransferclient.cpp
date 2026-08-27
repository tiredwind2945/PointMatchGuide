#include "iec104filetransferclient.h"

#include <QDataStream>
#include <QFile>
#include <QFileInfo>

namespace FileTransfer {

// ====================================================================
// IEC 60870-5-104 常量定义（F_* 文件 ASDU 类型与限定符）
// ====================================================================

/// ASDU 类型标识
static constexpr int TI_F_FR_NA_1 = 120; /// FileReady
static constexpr int TI_F_SR_NA_1 = 121; /// SectionReady
static constexpr int TI_F_SC_NA_1 = 122; /// FileCallOrSelect
static constexpr int TI_F_LS_NA_1 = 123; /// FileLastSegmentOrSection
static constexpr int TI_F_AF_NA_1 = 124; /// FileACK
static constexpr int TI_F_SG_NA_1 = 125; /// FileSegment
static constexpr int TI_F_DR_TA_1 = 126; /// FileDirectory

/// COT 值
static constexpr quint8 COT_ACT = 6;
static constexpr quint8 COT_ACTCON = 7;
static constexpr quint8 COT_FILE_TRANSFER = 20;

/// SCQ 限定符
static constexpr quint8 SCQ_CALL_DIRECTORY = 0;
static constexpr quint8 SCQ_SELECT_FILE = 1;
static constexpr quint8 SCQ_REQUEST_FILE = 2;

/// AFQ 限定符
static constexpr quint8 AFQ_POS_ACK_FILE = 1;
static constexpr quint8 AFQ_NEG_ACK_FILE = 2;
static constexpr quint8 AFQ_POS_ACK_SECTION = 3;
static constexpr quint8 AFQ_NEG_ACK_SECTION = 4;

/// LSQ 限定符
static constexpr quint8 LSQ_FILE_LAST_WITHOUT_DEACT = 1;
static constexpr quint8 LSQ_FILE_LAST_WITH_DEACT = 2;
static constexpr quint8 LSQ_SECTION_LAST_WITHOUT_DEACT = 3;
static constexpr quint8 LSQ_SECTION_LAST_WITH_DEACT = 4;

/// SOF 位域
static constexpr quint8 SOF_FOR = 0x40;   /// 子目录标志
static constexpr quint8 SOF_LFD = 0x20;   /// 最后文件标志

/// U 帧类型
static constexpr quint8 U_STARTDT_ACT = 0x07;
static constexpr quint8 U_STARTDT_CON = 0x0B;
static constexpr quint8 U_TESTFR_ACT = 0x43;
static constexpr quint8 U_TESTFR_CON = 0x83;

/// 文件传输段最大数据长度
static constexpr int MAX_SEGMENT_DATA = 236;

// ====================================================================
// 构造与析构
// ====================================================================

Iec104FileTransferClient::Iec104FileTransferClient(QObject *parent)
    : IFileTransferClient(parent)
{
    m_socket = new QTcpSocket(this);

    connect(m_socket, &QTcpSocket::connected,
            this, &Iec104FileTransferClient::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected,
            this, &Iec104FileTransferClient::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::readyRead,
            this, &Iec104FileTransferClient::onSocketReadyRead);
    connect(m_socket, &QAbstractSocket::errorOccurred,
            this, &Iec104FileTransferClient::onSocketError);

    // 值成员默认不属于 QObject 对象树；设为子对象后可随客户端迁移线程。
    m_ackTimer.setParent(this);
    m_testTimer.setParent(this);
    m_testAckTimer.setParent(this);
    m_sAckTimer.setParent(this);
    m_ackTimer.setSingleShot(true);
    connect(&m_ackTimer, &QTimer::timeout,
            this, &Iec104FileTransferClient::onAckTimeout);

    m_testTimer.setInterval(m_testIntervalMs);
    connect(&m_testTimer, &QTimer::timeout,
            this, &Iec104FileTransferClient::onTestTimeout);
    m_testAckTimer.setSingleShot(true);
    connect(&m_testAckTimer, &QTimer::timeout,
            this, &Iec104FileTransferClient::onTestAckTimeout);
    m_sAckTimer.setSingleShot(true);
    connect(&m_sAckTimer, &QTimer::timeout,
            this, &Iec104FileTransferClient::onSackTimeout);
}

Iec104FileTransferClient::~Iec104FileTransferClient()
{
    if (m_transferActive)
        cancelTransfer();
}

// ====================================================================
// 连接管理
// ====================================================================

void Iec104FileTransferClient::connectToHost(const ConnectionParam &param)
{
    m_param = param;
    m_sendSeq = 0;
    m_recvSeq = 0;
    m_unconfirmedReceiveCount = 0;
    m_recvBuffer.clear();
    m_ackTimeoutMs = qMax(1, param.timeoutMs);

    emit protocolLog(QStringLiteral("INFO"),
        QStringLiteral("连接到 %1:%2 (IEC 104)")
            .arg(param.host).arg(param.port));

    m_socket->connectToHost(param.host, param.port);
}

void Iec104FileTransferClient::disconnectFromHost()
{
    m_ackTimer.stop();
    m_testTimer.stop();
    m_testAckTimer.stop();
    m_sAckTimer.stop();
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->disconnectFromHost();
    emit protocolLog(QStringLiteral("INFO"), QStringLiteral("断开连接"));
    if (m_socket->state() == QAbstractSocket::UnconnectedState)
        emit disconnected();
}

// ====================================================================
// 文件操作入口
// ====================================================================

void Iec104FileTransferClient::listFiles(const QString &remotePath)
{
    m_pendingListPath = remotePath;
    m_pendingDirectoryEntries.clear();
    m_fileNumbersByPath.clear();
    m_listingActive = true;
    m_listingCancelRequested = false;
    sendDirectoryRequest(remotePath);
}

void Iec104FileTransferClient::downloadFile(const QString &remotePath, const QString &localPath)
{
    m_localFilePath = localPath;
    m_bytesReceived = 0;
    m_fileSize = 0;

    const auto nofIt = m_fileNumbersByPath.constFind(remotePath);
    if (nofIt == m_fileNumbersByPath.cend()) {
        emit errorOccurred(QStringLiteral("目录中没有文件标识：%1").arg(remotePath));
        emit transferFinished(false, QStringLiteral("缺少 IEC 104 文件标识"));
        return;
    }
    const quint16 nof = nofIt.value();
    m_localFile = std::make_unique<QSaveFile>(m_localFilePath);
    if (!m_localFile->open(QIODevice::WriteOnly)) {
        m_localFile.reset();
        emit errorOccurred(QStringLiteral("无法创建本地文件：%1").arg(m_localFilePath));
        emit transferFinished(false, QStringLiteral("本地文件创建失败"));
        return;
    }
    m_transferActive = true;

    emit protocolLog(QStringLiteral("TX"),
        QStringLiteral("下载文件：%1 -> NOF=%2").arg(remotePath).arg(nof));

    sendFileSelectOrCall(nof, SCQ_SELECT_FILE);
}

void Iec104FileTransferClient::cancelTransfer()
{
    if (m_listingActive) {
        m_listingCancelRequested = true;
        emit protocolLog(QStringLiteral("INFO"), QStringLiteral("用户取消目录读取"));
        return;
    }
    if (!m_transferActive)
        return;
    m_ackTimer.stop();
    if (m_localFile) {
        m_localFile->cancelWriting();
        m_localFile.reset();
    }
    finishDownload(false, QStringLiteral("用户取消传输"));
}

// ====================================================================
// APCI 帧构建
// ====================================================================

QByteArray Iec104FileTransferClient::buildIFrame(const QByteArray &asdu)
{
    const int apciLen = 4; // 4 字节控制字段
    const int frameLen = 1 + 1 + apciLen + asdu.size(); // start + L + ctrl + asdu

    QByteArray frame;
    frame.reserve(frameLen);
    frame.append(APCI_START);
    frame.append(static_cast<char>(apciLen + asdu.size())); // L = 控制字段 + ASDU
    // I 格式控制字段：发送序号低8位, 发送序号高8位, 接收序号低8位, 接收序号高8位
    frame.append(static_cast<char>((m_sendSeq << 1) & 0xFF));
    frame.append(static_cast<char>((m_sendSeq >> 7) & 0xFF));
    frame.append(static_cast<char>((m_recvSeq << 1) & 0xFF));
    frame.append(static_cast<char>((m_recvSeq >> 7) & 0xFF));

    frame.append(asdu);

    m_sendSeq = (m_sendSeq + 1) % 32768;
    return frame;
}

QByteArray Iec104FileTransferClient::buildUFrame(quint8 uType)
{
    QByteArray frame(6, '\0');
    frame[0] = APCI_START;
    frame[1] = 4; // L = 4
    // U 格式控制字段：type 在 D1-D4 位
    frame[2] = uType;
    frame[3] = 0;
    frame[4] = 0;
    frame[5] = 0;
    return frame;
}

QByteArray Iec104FileTransferClient::buildSFrame()
{
    QByteArray frame(6, '\0');
    frame[0] = APCI_START;
    frame[1] = 4;
    frame[2] = 1; // S 格式标志位 D0=1
    frame[3] = 0;
    frame[4] = static_cast<char>((m_recvSeq << 1) & 0xFF);
    frame[5] = static_cast<char>((m_recvSeq >> 7) & 0xFF);
    return frame;
}

void Iec104FileTransferClient::sendReceiveAck()
{
    if (m_unconfirmedReceiveCount <= 0)
        return;
    sendRaw(buildSFrame());
    m_unconfirmedReceiveCount = 0;
    m_sAckTimer.stop();
}

void Iec104FileTransferClient::sendRaw(const QByteArray &data)
{
    if (m_socket->state() != QAbstractSocket::ConnectedState)
        return;
    m_socket->write(data);
    if (m_testTimer.isActive())
        m_testTimer.start();
    emit rawFrame(true, data);
}

// ====================================================================
// APCI 帧解析
// ====================================================================

bool Iec104FileTransferClient::parseApci(const QByteArray &data, ApciFrame &frame)
{
    if (data.size() < 6)
        return false;
    if (static_cast<quint8>(data[0]) != APCI_START)
        return false;

    const quint8 L = static_cast<quint8>(data[1]);
    if (L < 4 || L > 253)
        return false;

    const quint8 control0 = static_cast<quint8>(data[2]);
    if ((control0 & 0x01) == 0) {
        // I 格式：最低位为 0
        frame.format = ApciFormat::IFormat;
        frame.sendSeq = (static_cast<quint8>(data[2]) >> 1)
                      | (static_cast<quint8>(data[3]) << 7);
        frame.recvSeq = (static_cast<quint8>(data[4]) >> 1)
                       | (static_cast<quint8>(data[5]) << 7);
    } else if ((control0 & 0x03) == 1) {
        // S 格式：D1=1, D0=1
        frame.format = ApciFormat::SFormat;
        frame.recvSeq = (static_cast<quint8>(data[4]) >> 1)
                       | (static_cast<quint8>(data[5]) << 7);
    } else {
        // U 格式：D1-D4 中恰好一个为 1
        frame.format = ApciFormat::UFormat;
        frame.uType = control0;
    }
    return true;
}

// ====================================================================
// 接收与分发
// ====================================================================

void Iec104FileTransferClient::onSocketConnected()
{
    m_recvBuffer.clear();
    emit protocolLog(QStringLiteral("INFO"), QStringLiteral("TCP 连接成功，发送 STARTDT"));
    sendStartDt();
}

void Iec104FileTransferClient::onSocketDisconnected()
{
    m_ackTimer.stop();
    m_testTimer.stop();
    m_testAckTimer.stop();
    m_sAckTimer.stop();
    m_listingActive = false;
    emit protocolLog(QStringLiteral("INFO"), QStringLiteral("连接已断开"));
    emit disconnected();
}

void Iec104FileTransferClient::onSocketReadyRead()
{
    const QByteArray newData = m_socket->readAll();
    m_recvBuffer.append(newData);
    if (m_testTimer.isActive())
        m_testTimer.start();
    constexpr int MAX_RAW_LOG_BYTES = 1024;
    emit rawFrame(false, QByteArray(newData.constData(),
                                   qMin(newData.size(), MAX_RAW_LOG_BYTES)));

    // 帧解析循环
    while (m_recvBuffer.size() >= 6) {
        if (static_cast<quint8>(m_recvBuffer[0]) != APCI_START) {
            m_recvBuffer.remove(0, 1);
            continue;
        }
        const quint8 L = static_cast<quint8>(m_recvBuffer[1]);
        const int frameLen = 2 + L; // start(1) + L(1) + data(L)
        if (m_recvBuffer.size() < frameLen)
            break;

        const QByteArray frameData = m_recvBuffer.left(frameLen);
        m_recvBuffer.remove(0, frameLen);

        ApciFrame frame;
        if (!parseApci(frameData, frame))
            continue;

        switch (frame.format) {
        case ApciFormat::IFormat: {
            if (frame.sendSeq != m_recvSeq) {
                emit errorOccurred(QStringLiteral("IEC 104 接收序号异常：期望 %1，收到 %2")
                    .arg(m_recvSeq).arg(frame.sendSeq));
                sendReceiveAck();
                break;
            }
            m_recvSeq = (m_recvSeq + 1) % 32768;
            ++m_unconfirmedReceiveCount;
            if (m_unconfirmedReceiveCount == 1)
                m_sAckTimer.start(1000);
            if (m_unconfirmedReceiveCount >= 8)
                sendReceiveAck();
            const int asduStart = 6;
            if (frameData.size() > asduStart) {
                const QByteArray asdu = frameData.mid(asduStart);
                processAsdu(asdu);
            }
            break;
        }
        case ApciFormat::SFormat: {
            // S 帧：确认发送序号已被对方收到（简化：不做处理）
            break;
        }
        case ApciFormat::UFormat: {
            if (frame.uType == U_STARTDT_CON) {
                m_ackTimer.stop();
                emit protocolLog(QStringLiteral("INFO"), QStringLiteral("STARTDT_CON 接收，连接就绪"));
                emit connected();
                m_testTimer.start();
            } else if (frame.uType == U_TESTFR_CON) {
                m_testAckTimer.stop();
            } else if (frame.uType == U_TESTFR_ACT) {
                sendRaw(buildUFrame(U_TESTFR_CON));
            }
            break;
        }
        }
    }
}

void Iec104FileTransferClient::onSocketError(QAbstractSocket::SocketError)
{
    const QString err = m_socket->errorString();
    emit protocolLog(QStringLiteral("ERROR"), QStringLiteral("TCP 错误：%1").arg(err));
    emit errorOccurred(err);
    finishDownload(false, err);
}

void Iec104FileTransferClient::onAckTimeout()
{
    if (m_listingActive && m_listingCancelRequested) {
        m_listingActive = false;
        m_listingCancelRequested = false;
        emit operationCancelled();
        return;
    }
    m_listingActive = false;
    emit protocolLog(QStringLiteral("ERROR"), QStringLiteral("应答超时"));
    emit errorOccurred(QStringLiteral("应答超时"));
    finishDownload(false, QStringLiteral("应答超时"));
}

void Iec104FileTransferClient::onTestTimeout()
{
    if (m_testAckTimer.isActive())
        return;
    sendRaw(buildUFrame(U_TESTFR_ACT));
    m_testAckTimer.start(m_ackTimeoutMs);
}

void Iec104FileTransferClient::onTestAckTimeout()
{
    emit errorOccurred(QStringLiteral("TESTFR 应答超时"));
    m_socket->disconnectFromHost();
}

void Iec104FileTransferClient::onSackTimeout()
{
    sendReceiveAck();
}

// ====================================================================
// ASDU 解析与分发
// ====================================================================

void Iec104FileTransferClient::processAsdu(const QByteArray &asdu)
{
    if (asdu.size() < 6)
        return;

    // ASDU 头：TI(1) VSQ(1) COT(2 LE) CA(2 LE)
    const quint8 ti = static_cast<quint8>(asdu[0]);
    const quint8 cot = static_cast<quint8>(asdu[2]); // COT 低字节

    const int ioaSize = 3; // IEC 104 固定 3 字节 IOA
    const int ioStart = 6 + ioaSize; // ASDU 头 + IOA

    switch (ti) {
    case TI_F_DR_TA_1: { // 文件目录
        if (m_listingActive && cot == COT_FILE_TRANSFER && asdu.size() > ioStart) {
            RemoteFileInfo entry = parseFileDirectoryEntry(asdu.mid(6), ioaSize);
            if (!entry.protocolId.isEmpty()) {
                const quint16 nof = static_cast<quint8>(entry.protocolId[0])
                    | (static_cast<quint8>(entry.protocolId[1]) << 8);
                entry.fullPath = m_pendingListPath.endsWith(QLatin1Char('/'))
                    ? m_pendingListPath + entry.name
                    : m_pendingListPath + QLatin1Char('/') + entry.name;
                m_fileNumbersByPath.insert(entry.fullPath, nof);
                m_pendingDirectoryEntries.append(entry);
            }

            // SOF.LFD 表示本次目录调用的最后一个目录项。
            const int sofOffset = ioaSize + 2 + 3;
            const bool isLast = asdu.mid(6).size() > sofOffset
                && (static_cast<quint8>(asdu.mid(6)[sofOffset]) & SOF_LFD) != 0;
            if (isLast) {
                m_listingActive = false;
                m_ackTimer.stop();
                if (m_listingCancelRequested) {
                    m_listingCancelRequested = false;
                    emit operationCancelled();
                } else {
                    emit fileListReceived(m_pendingListPath, m_pendingDirectoryEntries);
                }
            }
        }
        break;
    }
    case TI_F_FR_NA_1: { // 文件就绪
        handleFileReady(asdu.mid(6), ioaSize);
        break;
    }
    case TI_F_SG_NA_1: { // 文件段
        handleFileSegment(asdu.mid(6), ioaSize);
        break;
    }
    case TI_F_LS_NA_1: { // 最后段/节
        handleLastSegment(asdu.mid(6), ioaSize);
        break;
    }
    case TI_F_SC_NA_1: { // 文件确认（ACTCON）
        if (cot == COT_ACTCON) {
            emit protocolLog(QStringLiteral("RX"),
                QStringLiteral("F_SC_NA_1 ACTCON"));
        }
        break;
    }
    case TI_F_SR_NA_1: { // 段就绪
        emit protocolLog(QStringLiteral("RX"), QStringLiteral("F_SR_NA_1 SectionReady"));
        break;
    }
    case TI_F_AF_NA_1: { // ACK
        emit protocolLog(QStringLiteral("RX"), QStringLiteral("F_AF_NA_1 FileACK"));
        break;
    }
    default:
        break;
    }
}

// ====================================================================
// F_DR_TA_1 文件目录条目解析
// 格式：IOA(3 LE) NOF(2 LE) LOF(3 LE) SOF(1) CP56Time2a(7 LE)
// 文件名不在 ASDU 数据中；实际设备会在后续段中传输文件名，
// 此处做简化处理：将 NOF 作为文件标识。
// ====================================================================

RemoteFileInfo Iec104FileTransferClient::parseFileDirectoryEntry(const QByteArray &ioData, int ioaSize)
{
    RemoteFileInfo info;

    if (ioData.size() < ioaSize + 13) // IOA + NOF(2) + LOF(3) + SOF(1) + Time(7)
        return info;

    int pos = ioaSize; // 跳过 IOA

    // NOF: 2 字节 LE
    const quint16 nof = static_cast<quint8>(ioData[pos])
                       | (static_cast<quint8>(ioData[pos + 1]) << 8);
    pos += 2;

    // LOF: 3 字节 LE（24 位）
    const quint32 lof = static_cast<quint8>(ioData[pos])
                      | (static_cast<quint8>(ioData[pos + 1]) << 8)
                      | (static_cast<quint8>(ioData[pos + 2]) << 16);
    pos += 3;

    // SOF: 1 字节
    const quint8 sof = static_cast<quint8>(ioData[pos]);
    pos += 1;

    // CP56Time2a: 7 字节 LE
    const QDateTime time = parseCp56Time(ioData, pos);

    // 解析文件属性
    info.isDirectory = (sof & SOF_FOR) != 0;
    info.size = lof;
    info.modifyTime = time;
    info.name = QStringLiteral("NOF_%1").arg(nof);
    info.protocolId.append(static_cast<char>(nof & 0xFF));
    info.protocolId.append(static_cast<char>((nof >> 8) & 0xFF));

    const bool isLastFile = (sof & SOF_LFD) != 0;

    emit protocolLog(QStringLiteral("RX"),
        QStringLiteral("F_DR_TA_1: NOF=%1, Size=%2, Dir=%3, Last=%4")
            .arg(nof).arg(lof).arg(info.isDirectory ? "Y" : "N")
            .arg(isLastFile ? "Y" : "N"));

    return info;
}

QDateTime Iec104FileTransferClient::parseCp56Time(const QByteArray &data, int offset)
{
    if (data.size() < offset + 7)
        return {};

    // CP56Time2a: ms(2 LE) min(1) hour(1) day(1) month(1) year(1)
    const quint16 ms = static_cast<quint8>(data[offset])
                     | (static_cast<quint8>(data[offset + 1]) << 8);
    const quint8 min = static_cast<quint8>(data[offset + 2]) & 0x3F;
    const quint8 hour = static_cast<quint8>(data[offset + 3]) & 0x1F;
    const quint8 day = static_cast<quint8>(data[offset + 4]) & 0x1F;
    const quint8 month = static_cast<quint8>(data[offset + 5]) & 0x0F;
    const quint8 year = static_cast<quint8>(data[offset + 6]) & 0x7F;

    return QDateTime(QDate(2000 + year, month, day), QTime(hour, min, ms / 1000));
}

// ====================================================================
// 发送：STARTDT / 文件目录请求 / 文件选择调用 / 文件 ACK
// ====================================================================

void Iec104FileTransferClient::sendStartDt()
{
    m_ackTimer.start(m_ackTimeoutMs);
    sendRaw(buildUFrame(U_STARTDT_ACT));
    emit protocolLog(QStringLiteral("TX"), QStringLiteral("STARTDT_ACT"));
}

void Iec104FileTransferClient::sendDirectoryRequest(const QString &remotePath)
{
    Q_UNUSED(remotePath);

    // F_SC_NA_1 (TI=122) COT=act(6)
    // 格式：IOA(3) + NOF(2) + NOS(1) + SCQ(1) = 7 字节信息对象
    QByteArray ioData;
    ioData.append(char(0)); ioData.append(char(0)); ioData.append(char(0)); // IOA = 0
    ioData.append(char(0)); ioData.append(char(0)); // NOF = 0（目录）
    ioData.append(char(0));                          // NOS = 0
    ioData.append(char(SCQ_CALL_DIRECTORY));         // SCQ = call directory

    // 构建 ASDU: TI=122, VSQ=1, COT=6(LE), CA=param
    QByteArray asdu;
    asdu.append(char(TI_F_SC_NA_1));                          // TI
    asdu.append(char(0x01));                                   // VSQ
    asdu.append(char(COT_ACT)); asdu.append(char(0));          // COT = 6
    asdu.append(static_cast<char>(m_param.ca & 0xFF));
    asdu.append(static_cast<char>((m_param.ca >> 8) & 0xFF));  // CA
    asdu.append(ioData);

    m_ackTimer.start(m_ackTimeoutMs);
    sendRaw(buildIFrame(asdu));

    emit protocolLog(QStringLiteral("TX"),
        QStringLiteral("F_SC_NA_1 CallDirectory (CA=%1)").arg(m_param.ca));
}

void Iec104FileTransferClient::sendFileSelectOrCall(quint16 nof, quint8 scq)
{
    // F_SC_NA_1: IOA(3) + NOF(2 LE) + NOS(1) + SCQ(1)
    QByteArray ioData;
    ioData.append(char(0)); ioData.append(char(0)); ioData.append(char(0)); // IOA = 0
    ioData.append(static_cast<char>(nof & 0xFF));
    ioData.append(static_cast<char>((nof >> 8) & 0xFF)); // NOF
    ioData.append(char(0));                              // NOS = 0
    ioData.append(static_cast<char>(scq));               // SCQ

    QByteArray asdu;
    asdu.append(char(TI_F_SC_NA_1));
    asdu.append(char(0x01));
    asdu.append(char(COT_ACT)); asdu.append(char(0));
    asdu.append(static_cast<char>(m_param.ca & 0xFF));
    asdu.append(static_cast<char>((m_param.ca >> 8) & 0xFF));
    asdu.append(ioData);

    m_ackTimer.start(m_ackTimeoutMs);
    sendRaw(buildIFrame(asdu));

    const QString desc = (scq == SCQ_SELECT_FILE)
        ? QStringLiteral("SelectFile") : QStringLiteral("RequestFile");
    emit protocolLog(QStringLiteral("TX"),
        QStringLiteral("F_SC_NA_1 %1 (NOF=%2)").arg(desc).arg(nof));
}

void Iec104FileTransferClient::sendFileAck(quint16 nof, quint8 nos, quint8 afq)
{
    // F_AF_NA_1: IOA(3) + NOF(2 LE) + NOS(1) + AFQ(1)
    QByteArray ioData;
    ioData.append(char(0)); ioData.append(char(0)); ioData.append(char(0));
    ioData.append(static_cast<char>(nof & 0xFF));
    ioData.append(static_cast<char>((nof >> 8) & 0xFF));
    ioData.append(static_cast<char>(nos));
    ioData.append(static_cast<char>(afq));

    QByteArray asdu;
    asdu.append(char(TI_F_AF_NA_1));
    asdu.append(char(0x01));
    asdu.append(char(COT_ACT)); asdu.append(char(0));
    asdu.append(static_cast<char>(m_param.ca & 0xFF));
    asdu.append(static_cast<char>((m_param.ca >> 8) & 0xFF));
    asdu.append(ioData);

    sendRaw(buildIFrame(asdu));

    emit protocolLog(QStringLiteral("TX"),
        QStringLiteral("F_AF_NA_1 ACK (NOF=%1, AFQ=%2)").arg(nof).arg(afq));
}

// ====================================================================
// F_FR_NA_1 文件就绪处理
// ====================================================================

void Iec104FileTransferClient::handleFileReady(const QByteArray &ioData, int ioaSize)
{
    if (ioData.size() < ioaSize + 6)
        return;

    int pos = ioaSize;
    const quint16 nof = static_cast<quint8>(ioData[pos])
                       | (static_cast<quint8>(ioData[pos + 1]) << 8);
    pos += 2;
    const quint32 lof = static_cast<quint8>(ioData[pos])
                      | (static_cast<quint8>(ioData[pos + 1]) << 8)
                      | (static_cast<quint8>(ioData[pos + 2]) << 16);
    pos += 3;
    const quint8 frq = static_cast<quint8>(ioData[pos]);

    const bool positive = (frq & 0x80) == 0; // bit7=0 为正确认
    m_fileSize = lof;

    emit protocolLog(QStringLiteral("RX"),
        QStringLiteral("F_FR_NA_1 FileReady (NOF=%1, Size=%2, %3)")
            .arg(nof).arg(lof).arg(positive ? "OK" : "NACK"));

    if (positive) {
        m_sectionChecksum = 0;
        // 文件就绪，发送请求文件
        sendFileSelectOrCall(nof, SCQ_REQUEST_FILE);
    } else {
        finishDownload(false, QStringLiteral("设备拒绝文件就绪"));
    }
}

// ====================================================================
// F_SG_NA_1 文件段处理
// ====================================================================

void Iec104FileTransferClient::handleFileSegment(const QByteArray &ioData, int ioaSize)
{
    if (ioData.size() < ioaSize + 4)
        return;

    int pos = ioaSize;
    const quint16 nof = static_cast<quint8>(ioData[pos])
                       | (static_cast<quint8>(ioData[pos + 1]) << 8);
    pos += 2;
    const quint8 nos = static_cast<quint8>(ioData[pos]);
    pos += 1;
    const quint8 los = static_cast<quint8>(ioData[pos]);
    pos += 1;

    if (ioData.size() < pos + los) {
        sendFileAck(nof, nos, AFQ_NEG_ACK_SECTION);
        finishDownload(false, QStringLiteral("IEC 104 文件段长度非法"));
        return;
    }
    const QByteArray segData = ioData.mid(pos, los);
    if (!writeSegmentToFile(segData))
        return;
    m_bytesReceived += segData.size();
    for (const char byte : segData) {
        m_sectionChecksum = static_cast<quint8>(m_sectionChecksum
            + static_cast<quint8>(byte));
    }
    m_ackTimer.start(m_ackTimeoutMs);

    emit transferProgress(m_bytesReceived, m_fileSize);

    emit protocolLog(QStringLiteral("RX"),
        QStringLiteral("F_SG_NA_1 Segment (NOS=%1, %2 bytes, total %3/%4)")
            .arg(nos).arg(los).arg(m_bytesReceived).arg(m_fileSize));

}

// ====================================================================
// F_LS_NA_1 最后段/节处理
// ====================================================================

void Iec104FileTransferClient::handleLastSegment(const QByteArray &ioData, int ioaSize)
{
    if (ioData.size() < ioaSize + 5)
        return;

    int pos = ioaSize;
    const quint16 nof = static_cast<quint8>(ioData[pos])
                       | (static_cast<quint8>(ioData[pos + 1]) << 8);
    pos += 2;
    const quint8 nos = static_cast<quint8>(ioData[pos]);
    pos += 1;
    const quint8 lsq = static_cast<quint8>(ioData[pos]);
    pos += 1;
    const quint8 chs = static_cast<quint8>(ioData[pos]);

    const bool isFileLast = (lsq == LSQ_FILE_LAST_WITHOUT_DEACT
                          || lsq == LSQ_FILE_LAST_WITH_DEACT);
    const bool isSectionLast = (lsq == LSQ_SECTION_LAST_WITHOUT_DEACT
                             || lsq == LSQ_SECTION_LAST_WITH_DEACT);

    emit protocolLog(QStringLiteral("RX"),
        QStringLiteral("F_LS_NA_1 LastSegment (NOF=%1, LSQ=%2)").arg(nof).arg(lsq));

    if (chs != m_sectionChecksum) {
        sendFileAck(nof, nos, isFileLast ? AFQ_NEG_ACK_FILE : AFQ_NEG_ACK_SECTION);
        finishDownload(false, QStringLiteral("IEC 104 文件节校验失败"));
        return;
    }

    if (isSectionLast) {
        sendFileAck(nof, nos, AFQ_POS_ACK_SECTION);
        m_sectionChecksum = 0;
        m_ackTimer.start(m_ackTimeoutMs);
    } else if (isFileLast) {
        // 发送文件级 ACK
        sendFileAck(nof, nos, AFQ_POS_ACK_FILE);
        finishDownload(true, QStringLiteral("下载完成"));
    }
}

// ====================================================================
// 文件 I/O
// ====================================================================

bool Iec104FileTransferClient::writeSegmentToFile(const QByteArray &data)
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

void Iec104FileTransferClient::finishDownload(bool success, const QString &message)
{
    m_ackTimer.stop();

    bool completed = success;
    QString completedMessage = message;
    if (completed && m_fileSize != m_bytesReceived) {
        completed = false;
        completedMessage = QStringLiteral("文件大小校验失败：期望 %1，收到 %2")
            .arg(m_fileSize).arg(m_bytesReceived);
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
    emit transferFinished(completed, completedMessage);
}

} // namespace FileTransfer
