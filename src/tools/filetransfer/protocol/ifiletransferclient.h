#pragma once

#include "tools/filetransfer/core/remotefileinfo.h"

#include <QObject>

namespace FileTransfer {

/// 文件传输协议客户端统一接口。
/// 两种协议（IEC 104 / IEC 61850）各自实现该接口。
/// 所有方法异步执行，结果通过信号通知。
class IFileTransferClient : public QObject
{
    Q_OBJECT

public:
    explicit IFileTransferClient(QObject *parent = nullptr)
        : QObject(parent) {}
    ~IFileTransferClient() override = default;

    /// 连接到远端设备
    virtual void connectToHost(const ConnectionParam &param) = 0;

    /// 断开连接
    virtual void disconnectFromHost() = 0;

    /// 列出指定远端路径下的文件和目录
    virtual void listFiles(const QString &remotePath) = 0;

    /// 下载远端文件到本地路径
    virtual void downloadFile(const QString &remotePath, const QString &localPath) = 0;

    /// 中止当前传输
    virtual void cancelTransfer() = 0;

    /// 返回协议类型
    virtual Protocol protocolType() const = 0;

signals:
    void connected();
    void disconnected();

    /// 文件列表返回
    void fileListReceived(const QString &path, const QList<RemoteFileInfo> &files);

    /// 传输进度更新
    void transferProgress(qint64 bytesTransferred, qint64 totalBytes);

    /// 传输完成
    void transferFinished(bool success, const QString &message);

    /// 非传输操作（当前为目录读取）完成取消和响应排空。
    void operationCancelled();

    /// 错误发生
    void errorOccurred(const QString &error);

    /// 协议日志（direction: "TX" / "RX" / "INFO" / "ERROR"）
    void protocolLog(const QString &direction, const QString &message);

    /// 原始报文（用于底部原始报文 Tab）
    void rawFrame(bool isTx, const QByteArray &data);
};

} // namespace FileTransfer
