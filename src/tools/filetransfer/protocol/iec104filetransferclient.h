#pragma once

#include "ifiletransferclient.h"

#include <QByteArray>
#include <QSaveFile>
#include <QHash>
#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <memory>

namespace FileTransfer {

/// IEC 60870-5-104 文件传输客户端（主站侧）。
/// 基于 QTcpSocket 实现 CS104 APCI 帧封装和文件相关 ASDU 编解码。
class Iec104FileTransferClient : public IFileTransferClient
{
    Q_OBJECT

public:
    explicit Iec104FileTransferClient(QObject *parent = nullptr);
    ~Iec104FileTransferClient() override;

    void connectToHost(const ConnectionParam &param) override;
    void disconnectFromHost() override;
    void listFiles(const QString &remotePath) override;
    void downloadFile(const QString &remotePath, const QString &localPath) override;
    void cancelTransfer() override;
    Protocol protocolType() const override { return Protocol::Iec104; }

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void onSocketError(QAbstractSocket::SocketError error);
    void onAckTimeout();
    void onTestTimeout();
    void onTestAckTimeout();
    void onSackTimeout();

private:
    // ---- APCI 帧 ----
    static constexpr quint8 APCI_START = 0x68;

    enum class ApciFormat { IFormat, SFormat, UFormat };

    struct ApciFrame {
        ApciFormat format = ApciFormat::IFormat;
        // I 格式控制字段
        quint16 sendSeq = 0;
        quint16 recvSeq = 0;
        // U 格式控制字段
        quint8 uType = 0; // STARTDT_ACT=0x07, STARTDT_CON=0x0B, STOPDT_ACT=0x13, STOPDT_CON=0x23, TESTFR_ACT=0x43, TESTFR_CON=0x83
    };

    /// 发送原始 TCP 数据
    void sendRaw(const QByteArray &data);

    /// 构建 I 格式帧（含 ASDU）
    QByteArray buildIFrame(const QByteArray &asdu);

    /// 构建 U 格式帧
    QByteArray buildUFrame(quint8 uType);

    /// 构建 S 格式帧（确认接收）
    QByteArray buildSFrame();
    void sendReceiveAck();

    /// 解析 APCI 帧头（6 字节）
    bool parseApci(const QByteArray &data, ApciFrame &frame);

    /// 解析 ASDU 内容
    void processAsdu(const QByteArray &asdu);

    /// 解析文件目录条目 F_DR_TA_1 (TI=126)
    RemoteFileInfo parseFileDirectoryEntry(const QByteArray &ioData, int ioaSize);

    /// 解析 CP56Time2a 时间戳为 QDateTime
    static QDateTime parseCp56Time(const QByteArray &data, int offset);

    /// 发送 STARTDT ACT
    void sendStartDt();

    /// 发送文件目录请求 F_SC_NA_1
    void sendDirectoryRequest(const QString &remotePath);

    /// 发送文件选择/调用 F_SC_NA_1
    void sendFileSelectOrCall(quint16 nof, quint8 scq);

    /// 发送文件 ACK F_AF_NA_1
    void sendFileAck(quint16 nof, quint8 nos, quint8 afq);

    /// 处理收到的文件就绪 F_FR_NA_1
    void handleFileReady(const QByteArray &ioData, int ioaSize);

    /// 处理收到的文件段 F_SG_NA_1
    void handleFileSegment(const QByteArray &ioData, int ioaSize);

    /// 处理收到的最后段/节 F_LS_NA_1
    void handleLastSegment(const QByteArray &ioData, int ioaSize);

    /// 写文件段数据到本地
    bool writeSegmentToFile(const QByteArray &data);

    /// 完成文件传输
    void finishDownload(bool success, const QString &message);

    QTcpSocket *m_socket = nullptr;

    // APCI 参数
    quint16 m_sendSeq = 0;
    quint16 m_recvSeq = 0;
    int m_unconfirmedReceiveCount = 0;
    QByteArray m_recvBuffer;

    // 连接参数
    ConnectionParam m_param;

    // 文件传输状态
    quint64 m_fileSize = 0;        // 文件总大小
    quint64 m_bytesReceived = 0;   // 已接收字节数
    QString m_localFilePath;       // 本地保存路径
    std::unique_ptr<QSaveFile> m_localFile; // 成功后原子提交

    // 请求路径追踪
    QString m_pendingListPath;
    QList<RemoteFileInfo> m_pendingDirectoryEntries;
    QHash<QString, quint16> m_fileNumbersByPath;
    bool m_transferActive = false;
    bool m_listingActive = false;
    bool m_listingCancelRequested = false;
    quint8 m_sectionChecksum = 0;

    // 定时器
    QTimer m_ackTimer;             // t1: 应答超时
    QTimer m_testTimer;            // t3: 空闲测试
    QTimer m_testAckTimer;         // TESTFR 应答超时
    QTimer m_sAckTimer;            // t2: 延迟发送 S 帧
    int m_ackTimeoutMs = 15000;
    int m_testIntervalMs = 30000;
};

} // namespace FileTransfer
