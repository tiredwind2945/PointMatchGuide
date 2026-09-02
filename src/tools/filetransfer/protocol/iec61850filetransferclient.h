#pragma once

#include "ifiletransferclient.h"

#include <QByteArray>
#include <QSaveFile>
#include <QTcpSocket>
#include <QTimer>
#include <memory>

namespace FileTransfer {

/// IEC 61850 MMS 文件传输客户端。
/// 基于 QTcpSocket 实现 TPKT/COTP/Session/MMS 协议栈和文件服务 PDU 编解码。
class Iec61850FileTransferClient : public IFileTransferClient
{
    Q_OBJECT

public:
    explicit Iec61850FileTransferClient(QObject *parent = nullptr);
    ~Iec61850FileTransferClient() override;

    void connectToHost(const ConnectionParam &param) override;
    void disconnectFromHost() override;
    void listFiles(const QString &remotePath) override;
    void downloadFile(const QString &remotePath, const QString &localPath) override;
    void cancelTransfer() override;
    Protocol protocolType() const override { return Protocol::Iec61850; }

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void onSocketError(QAbstractSocket::SocketError error);
    void onTimeout();

private:
    // ---- BER 编码辅助 ----
    static QByteArray berLen(int len);
    static QByteArray berTlv(quint8 tag, const QByteArray &content);

    // ---- ASN.1 解码辅助 ----
    struct Asn1Tlv {
        quint8 tag = 0;
        int tagNumber = 0;
        int contentLen = 0;
        int contentPos = 0;
        int totalLen = 0;
        bool valid = false;
    };
    static Asn1Tlv asn1Read(const QByteArray &buf, int offset);
    static QByteArray asn1ContentOf(const QByteArray &buf, int offset, quint8 expectedTag);

    // ---- 协议栈构建 ----
    QByteArray tpktWrap(const QByteArray &payload);
    QByteArray buildCotpCr();
    QByteArray buildSessionConnect(const QByteArray &cpData);
    QByteArray buildCp(const QByteArray &aarqData);
    QByteArray buildAarq();
    QByteArray buildMmsInitiate();
    QByteArray buildMmsConfirmedRequest(quint8 invokeId, const QByteArray &serviceData);
    /// 将 MMS PDU 封装为 Session DATA + Presentation fully-encoded-data。
    QByteArray buildMmsDataTransfer(const QByteArray &mmsPdu);

    // ---- MMS 文件操作 PDU ----
    QByteArray buildFileDirRequest(quint8 invokeId, const QString &directory,
                                   const QString &continueAfter = {});
    QByteArray buildFileOpenRequest(quint8 invokeId, const QString &filePath);
    QByteArray buildFileReadRequest(quint8 invokeId, qint32 frsmId);
    QByteArray buildFileCloseRequest(quint8 invokeId, qint32 frsmId);

    // ---- MMS 文件响应解码 ----
    void handleMmsPdu(const QByteArray &pdu);
    void handleInitiateResponse(const QByteArray &data);
    void handleFileDirResponse(const QByteArray &data, bool isResponse);
    void handleFileOpenResponse(const QByteArray &data);
    void handleFileReadResponse(const QByteArray &data);
    void handleFileCloseResponse(const QByteArray &data);
    void handleConfirmedError(const QByteArray &data);
    void failCurrentOperation(const QString &message);

    // ---- TPKT/COTP/Session 解析 ----
    void processSessionData(const QByteArray &data);

    // ---- 发送辅助 ----
    void sendRaw(const QByteArray &data);

    // ---- 文件写入 ----
    bool writeSegmentToFile(const QByteArray &data);
    void finishDownload(bool success, const QString &message);

    QTcpSocket *m_socket = nullptr;
    QByteArray m_recvBuffer;

    // 连接阶段
    enum class ConnPhase { Idle, TpduWaitCc, SessionWaitAccept, Ready };
    ConnPhase m_phase = ConnPhase::Idle;

    // MMS 参数
    quint8 m_nextInvokeId = 1;
    quint8 m_pendingInvokeId = 0;
    int m_pendingService = -1;
    qint32 m_frsmId = -1;

    // 文件传输状态
    quint64 m_bytesReceived = 0;
    quint64 m_expectedFileSize = 0;
    bool m_expectedFileSizeKnown = false;
    QString m_localFilePath;
    std::unique_ptr<QSaveFile> m_localFile;
    bool m_moreFollows = true;
    bool m_transferActive = false;
    bool m_listingActive = false;
    bool m_listingCancelRequested = false;

    // 待处理请求
    QString m_pendingListPath;
    QList<RemoteFileInfo> m_pendingDirectoryEntries;

    // 定时器
    QTimer m_timeoutTimer;
    int m_timeoutMs = 15000;

    ConnectionParam m_param;
};

} // namespace FileTransfer
