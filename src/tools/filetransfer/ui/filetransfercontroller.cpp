#include "filetransfercontroller.h"
#include <powercomm/filetransfer/filetransferfactory.h>

#include <QDateTime>
#include <QFileInfo>
#include <utility>

namespace FileTransfer {

FileTransferController::FileTransferController(QObject *parent,
                                               ClientFactory clientFactory)
    : QObject(parent)
    , m_clientFactory(std::move(clientFactory))
{
    registerMetaTypes();
    if (!m_clientFactory) {
        m_clientFactory = [](Protocol protocol) {
            return PowerComm::FileTransfer::createClient(protocol);
        };
    }
    m_clientThread.setObjectName(QStringLiteral("FileTransferProtocolWorker"));
    m_clientThread.start();
}

FileTransferController::~FileTransferController()
{
    shutdown();
}

void FileTransferController::shutdown()
{
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;

    if (m_client) {
        IFileTransferClient *client = m_client.data();
        disconnect(client, nullptr, this, nullptr);
        if (m_clientThread.isRunning()) {
            QMetaObject::invokeMethod(client, [client]() {
                client->cancelTransfer();
                client->disconnectFromHost();
            }, Qt::BlockingQueuedConnection);
            QMetaObject::invokeMethod(client, "deleteLater", Qt::QueuedConnection);
        }
        m_client.clear();
    }

    m_clientThread.quit();
    m_clientThread.wait();
}

// ====================================================================
// 用户操作入口
// ====================================================================

void FileTransferController::connectToHost(const ConnectionParam &param)
{
    if (!m_stateMachine.requestTransition(State::Connecting)) {
        emit statusMessage(QStringLiteral("当前状态不允许连接"));
        return;
    }
    emit stateChanged(currentState());
    emit buttonStateChanged();

    setClient(m_clientFactory(param.protocol));

    if (!m_client) {
        emit statusMessage(QStringLiteral("不支持的协议"));
        transitionTo(State::Idle);
        return;
    }

    m_currentProtocol = param.protocol;
    const QPointer<IFileTransferClient> client = m_client;
    QMetaObject::invokeMethod(client, [client, param]() {
        if (client)
            client->connectToHost(param);
    }, Qt::QueuedConnection);
}

void FileTransferController::disconnectFromHost()
{
    if (m_client) {
        const QPointer<IFileTransferClient> client = m_client;
        QMetaObject::invokeMethod(client, [client]() {
            if (client) {
                client->cancelTransfer();
                client->disconnectFromHost();
            }
        }, Qt::QueuedConnection);
    }
    transitionTo(State::Idle);
    emit statusMessage(QStringLiteral("已断开连接"));
}

void FileTransferController::listFiles(const QString &remotePath)
{
    if (!m_client || currentState() != State::Connected)
        return;

    if (!m_stateMachine.requestTransition(State::Listing)) {
        emit statusMessage(QStringLiteral("当前状态不允许列出目录"));
        return;
    }
    emit stateChanged(currentState());
    emit buttonStateChanged();

    const QPointer<IFileTransferClient> client = m_client;
    QMetaObject::invokeMethod(client, [client, remotePath]() {
        if (client)
            client->listFiles(remotePath);
    }, Qt::QueuedConnection);
}

void FileTransferController::downloadFile(const QString &remotePath, const QString &localPath)
{
    if (!m_client || currentState() != State::Connected)
        return;

    if (!m_stateMachine.requestTransition(State::Downloading)) {
        emit statusMessage(QStringLiteral("当前状态不允许下载"));
        return;
    }

    m_currentDirection = Direction::Download;
    m_currentFileName = QFileInfo(remotePath).fileName();
    m_currentFilePath = remotePath;
    m_transferStartTime = QDateTime::currentDateTime();
    m_totalBytes = 0;
    m_currentBytes = 0;
    m_cancelRequested = false;
    m_transferTimer.start();

    emit stateChanged(currentState());
    emit buttonStateChanged();

    const QPointer<IFileTransferClient> client = m_client;
    QMetaObject::invokeMethod(client, [client, remotePath, localPath]() {
        if (client)
            client->downloadFile(remotePath, localPath);
    }, Qt::QueuedConnection);
}

void FileTransferController::cancelOperation()
{
    if (currentState() != State::Listing
        && currentState() != State::Downloading
        && currentState() != State::Uploading) {
        return;
    }
    m_stateBeforeCancel = currentState();
    m_cancelRequested = m_stateBeforeCancel == State::Downloading
        || m_stateBeforeCancel == State::Uploading;
    transitionTo(State::Cancelling);
    if (m_client) {
        const QPointer<IFileTransferClient> client = m_client;
        QMetaObject::invokeMethod(client, [client]() {
            if (client)
                client->cancelTransfer();
        }, Qt::QueuedConnection);
    }
}

// ====================================================================
// 客户端回调
// ====================================================================

void FileTransferController::onClientConnected()
{
    if (sender() != m_client || m_shuttingDown)
        return;
    if (currentState() != State::Connecting)
        return;
    transitionTo(State::Connected);
    emit statusMessage(QStringLiteral("已连接"));
}

void FileTransferController::onClientDisconnected()
{
    if (sender() != m_client || m_shuttingDown)
        return;
    transitionTo(State::Idle);
}

void FileTransferController::onClientFileList(const QString &path, const QList<RemoteFileInfo> &files)
{
    if (sender() != m_client || m_shuttingDown)
        return;
    if (currentState() == State::Listing)
        transitionTo(State::Connected);

    emit fileListReceived(path, files);
}

void FileTransferController::onClientProgress(qint64 current, qint64 total)
{
    if (sender() != m_client || m_shuttingDown)
        return;
    m_currentBytes = current;
    m_totalBytes = total;
    emit transferProgress(current, total);
}

void FileTransferController::onClientFinished(bool success, const QString &message)
{
    if (sender() != m_client || m_shuttingDown)
        return;
    const qint64 duration = m_transferTimer.elapsed();

    const bool wasDownloading = currentState() == State::Downloading
        || (currentState() == State::Cancelling
            && m_stateBeforeCancel == State::Downloading);
    const bool wasUploading = currentState() == State::Uploading
        || (currentState() == State::Cancelling
            && m_stateBeforeCancel == State::Uploading);

    if (success && wasDownloading) {
        TransferRecord rec;
        rec.startTime = m_transferStartTime;
        rec.protocol = m_currentProtocol;
        rec.direction = m_currentDirection;
        rec.fileName = m_currentFileName;
        rec.filePath = m_currentFilePath;
        rec.size = m_currentBytes;
        rec.result = TransferResult::Success;
        rec.durationMs = duration;
        addRecord(rec);
        m_successCount++;
        transitionTo(State::Connected);
    } else if (wasDownloading || wasUploading) {
        TransferRecord rec;
        rec.startTime = m_transferStartTime;
        rec.protocol = m_currentProtocol;
        rec.direction = m_currentDirection;
        rec.fileName = m_currentFileName;
        rec.filePath = m_currentFilePath;
        rec.size = m_currentBytes;
        rec.result = success ? TransferResult::Success
                             : (m_cancelRequested ? TransferResult::Cancelled
                                                  : TransferResult::Failed);
        rec.durationMs = duration;
        addRecord(rec);

        if (rec.result == TransferResult::Failed)
            m_failCount++;

        if (success)
            m_successCount++;

        transitionTo(State::Connected);
    } else {
        if (!success && !message.isEmpty())
            addError(message);
    }

    m_cancelRequested = false;

    emit transferFinished(success, message);
}

void FileTransferController::onClientOperationCancelled()
{
    if (sender() != m_client || m_shuttingDown)
        return;
    if (currentState() == State::Cancelling)
        transitionTo(State::Connected);
    m_cancelRequested = false;
}

void FileTransferController::onClientError(const PowerComm::Error &error)
{
    if (sender() != m_client || m_shuttingDown)
        return;
    addError(error.message);
    if (currentState() == State::Connecting)
        transitionTo(State::Idle);
    else if (currentState() == State::Listing)
        transitionTo(State::Connected);
}

void FileTransferController::onClientProtocolLog(const QString &direction, const QString &message)
{
    if (sender() != m_client || m_shuttingDown)
        return;
    emit protocolLog(direction, message);
}

void FileTransferController::onClientRawFrame(bool isTx, const QByteArray &data)
{
    if (sender() != m_client || m_shuttingDown)
        return;
    emit rawFrame(isTx, data);
}

// ====================================================================
// 内部方法
// ====================================================================

void FileTransferController::setClient(IFileTransferClient *client)
{
    if (m_client) {
        IFileTransferClient *oldClient = m_client.data();
        disconnect(oldClient, nullptr, this, nullptr);
        QMetaObject::invokeMethod(oldClient, [oldClient]() {
            oldClient->cancelTransfer();
            oldClient->disconnectFromHost();
            oldClient->deleteLater();
        }, Qt::QueuedConnection);
    }

    m_client = client;
    if (!m_client)
        return;

    m_client->moveToThread(&m_clientThread);
    connect(&m_clientThread, &QThread::finished,
            m_client, &QObject::deleteLater);

    connect(m_client, &IFileTransferClient::connected,
            this, &FileTransferController::onClientConnected, Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::disconnected,
            this, &FileTransferController::onClientDisconnected, Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::fileListReceived,
            this, &FileTransferController::onClientFileList, Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::transferProgress,
            this, &FileTransferController::onClientProgress, Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::transferFinished,
            this, &FileTransferController::onClientFinished, Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::operationCancelled,
            this, &FileTransferController::onClientOperationCancelled,
            Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::errorOccurred,
            this, &FileTransferController::onClientError, Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::protocolLog,
            this, &FileTransferController::onClientProtocolLog, Qt::QueuedConnection);
    connect(m_client, &IFileTransferClient::rawFrame,
            this, &FileTransferController::onClientRawFrame, Qt::QueuedConnection);
}

void FileTransferController::transitionTo(State state)
{
    if (!m_stateMachine.requestTransition(state))
        return;
    emit stateChanged(currentState());
    emit buttonStateChanged();
}

void FileTransferController::addRecord(const TransferRecord &record)
{
    m_records.append(record);
    constexpr int MAX_RECORDS = 500;
    while (m_records.size() > MAX_RECORDS)
        m_records.removeFirst();
    emit recordAdded(record);
}

void FileTransferController::addError(const QString &error)
{
    const QString entry = QStringLiteral("[%1] %2")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")))
        .arg(error);
    m_errorLog.append(entry);
    constexpr int MAX_ERRORS = 1000;
    while (m_errorLog.size() > MAX_ERRORS)
        m_errorLog.removeFirst();
}

} // namespace FileTransfer
