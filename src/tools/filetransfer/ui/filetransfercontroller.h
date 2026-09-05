#pragma once

#include "tools/filetransfer/core/filetransferstatemachine.h"
#include "tools/filetransfer/core/remotefileinfo.h"
#include <powercomm/filetransfer/ifiletransferclient.h>

#include <QObject>
#include <QElapsedTimer>
#include <QPointer>
#include <QThread>
#include <functional>

namespace FileTransfer {

using IFileTransferClient = PowerComm::FileTransfer::IFileTransferClient;

/// 文件传输用例编排器。
/// 持有状态机和协议客户端，将用户操作编排为协议调用，管理传输记录。
class FileTransferController : public QObject
{
    Q_OBJECT

public:
    using ClientFactory = std::function<IFileTransferClient *(Protocol)>;

    explicit FileTransferController(QObject *parent = nullptr,
                                    ClientFactory clientFactory = {});
    ~FileTransferController() override;

    /// 连接到远端设备
    void connectToHost(const ConnectionParam &param);

    /// 断开连接
    void disconnectFromHost();

    /// 列出远端目录
    void listFiles(const QString &remotePath);

    /// 下载文件
    void downloadFile(const QString &remotePath, const QString &localPath);

    /// 取消当前操作
    void cancelOperation();

    /// 静默停止工作线程和协议客户端；窗口析构前调用。
    void shutdown();

    /// 返回当前状态
    State currentState() const { return m_stateMachine.currentState(); }

    /// 返回当前按钮使能
    ButtonFlags currentButtonFlags() const { return m_stateMachine.currentButtonFlags(); }

    /// 返回传输记录
    QList<TransferRecord> records() const { return m_records; }

    /// 统计
    int successCount() const { return m_successCount; }
    int failCount() const { return m_failCount; }
    int totalCount() const { return m_records.size(); }

    /// 错误日志
    QStringList errorLog() const { return m_errorLog; }
    bool isWorkerRunning() const { return m_clientThread.isRunning(); }

signals:
    void stateChanged(FileTransfer::State state);
    void fileListReceived(const QString &path, const QList<FileTransfer::RemoteFileInfo> &files);
    void transferProgress(qint64 bytesTransferred, qint64 totalBytes);
    void transferFinished(bool success, const QString &message);
    void errorOccurred(const QString &error);
    void protocolLog(const QString &direction, const QString &message);
    void rawFrame(bool isTx, const QByteArray &data);
    void recordAdded(const FileTransfer::TransferRecord &record);
    void buttonStateChanged();
    void statusMessage(const QString &msg);

private slots:
    void onClientConnected();
    void onClientDisconnected();
    void onClientFileList(const QString &path, const QList<RemoteFileInfo> &files);
    void onClientProgress(qint64 current, qint64 total);
    void onClientFinished(bool success, const QString &message);
    void onClientOperationCancelled();
    void onClientError(const PowerComm::Error &error);
    void onClientProtocolLog(const QString &direction, const QString &message);
    void onClientRawFrame(bool isTx, const QByteArray &data);

private:
    void setClient(IFileTransferClient *client);
    void transitionTo(State state);
    void addRecord(const TransferRecord &record);
    void addError(const QString &error);

    FileTransferStateMachine m_stateMachine;
    QPointer<IFileTransferClient> m_client;
    QThread m_clientThread;
    Protocol m_currentProtocol = Protocol::Iec104;
    bool m_shuttingDown = false;
    ClientFactory m_clientFactory;

    // 传输上下文
    Direction m_currentDirection = Direction::Download;
    QString m_currentFileName;
    QString m_currentFilePath;
    QDateTime m_transferStartTime;
    QElapsedTimer m_transferTimer;
    qint64 m_totalBytes = 0;
    qint64 m_currentBytes = 0;
    bool m_cancelRequested = false;
    State m_stateBeforeCancel = State::Connected;

    // 记录
    QList<TransferRecord> m_records;
    int m_successCount = 0;
    int m_failCount = 0;
    QStringList m_errorLog;
};

} // namespace FileTransfer
