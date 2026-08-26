#include "filetransfercontroller.h"
#include "filetransfer/filetransferfactory.h"

#include <QDateTime>
#include <QFileInfo>

namespace FileTransfer {

FileTransferController::FileTransferController(QObject *parent)
    : QObject(parent)
{
    registerMetaTypes();
}

FileTransferController::~FileTransferController()
{
    if (m_client) {
        m_client->cancelTransfer();
        m_client->disconnectFromHost();
    }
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

    setClient(createClient(param.protocol));

    if (!m_client) {
        emit statusMessage(QStringLiteral("不支持的协议"));
        transitionTo(State::Idle);
        return;
    }

    m_client->connectToHost(param);
}

void FileTransferController::disconnectFromHost()
{
    if (m_client) {
        m_client->cancelTransfer();
        m_client->disconnectFromHost();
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

    m_client->listFiles(remotePath);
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
    m_transferTimer.start();

    emit stateChanged(currentState());
    emit buttonStateChanged();

    m_client->downloadFile(remotePath, localPath);
}

void FileTransferController::cancelOperation()
{
    if (m_client)
        m_client->cancelTransfer();
    transitionTo(State::Connected);
}

// ====================================================================
// 客户端回调
// ====================================================================

void FileTransferController::onClientConnected()
{
    transitionTo(State::Connected);
    emit statusMessage(QStringLiteral("已连接"));
}

void FileTransferController::onClientDisconnected()
{
    transitionTo(State::Idle);
}

void FileTransferController::onClientFileList(const QString &path, const QList<RemoteFileInfo> &files)
{
    if (currentState() == State::Listing)
        transitionTo(State::Connected);

    emit fileListReceived(path, files);
}

void FileTransferController::onClientProgress(qint64 current, qint64 total)
{
    m_totalBytes = total;
    emit transferProgress(current, total);
}

void FileTransferController::onClientFinished(bool success, const QString &message)
{
    const qint64 duration = m_transferTimer.elapsed();

    if (success && currentState() == State::Downloading) {
        TransferRecord rec;
        rec.startTime = QDateTime::currentDateTime();
        rec.protocol = m_client ? m_client->protocolType() : Protocol::Iec104;
        rec.direction = m_currentDirection;
        rec.fileName = m_currentFileName;
        rec.size = m_totalBytes;
        rec.result = TransferResult::Success;
        rec.durationMs = duration;
        addRecord(rec);
        m_successCount++;
        transitionTo(State::Connected);
    } else if (currentState() == State::Downloading || currentState() == State::Uploading) {
        TransferRecord rec;
        rec.startTime = QDateTime::currentDateTime();
        rec.protocol = m_client ? m_client->protocolType() : Protocol::Iec104;
        rec.direction = m_currentDirection;
        rec.fileName = m_currentFileName;
        rec.result = success ? TransferResult::Success : TransferResult::Cancelled;
        rec.durationMs = duration;
        addRecord(rec);

        if (!success && !message.isEmpty())
            m_failCount++;

        if (success)
            m_successCount++;

        transitionTo(State::Connected);
    } else {
        if (!success && !message.isEmpty())
            addError(message);
    }

    emit transferFinished(success, message);
}

void FileTransferController::onClientError(const QString &error)
{
    addError(error);
    if (currentState() == State::Connecting)
        transitionTo(State::Idle);
    else if (currentState() != State::Connected && currentState() != State::Idle)
        transitionTo(State::Connected);
}

void FileTransferController::onClientProtocolLog(const QString &direction, const QString &message)
{
    emit protocolLog(direction, message);
}

void FileTransferController::onClientRawFrame(bool isTx, const QByteArray &data)
{
    emit rawFrame(isTx, data);
}

// ====================================================================
// 内部方法
// ====================================================================

void FileTransferController::setClient(IFileTransferClient *client)
{
    if (m_client) {
        m_client->cancelTransfer();
        m_client->disconnectFromHost();
        m_client->deleteLater();
    }

    m_client = client;
    if (!m_client)
        return;

    connect(m_client, &IFileTransferClient::connected,
            this, &FileTransferController::onClientConnected);
    connect(m_client, &IFileTransferClient::disconnected,
            this, &FileTransferController::onClientDisconnected);
    connect(m_client, &IFileTransferClient::fileListReceived,
            this, &FileTransferController::onClientFileList);
    connect(m_client, &IFileTransferClient::transferProgress,
            this, &FileTransferController::onClientProgress);
    connect(m_client, &IFileTransferClient::transferFinished,
            this, &FileTransferController::onClientFinished);
    connect(m_client, &IFileTransferClient::errorOccurred,
            this, &FileTransferController::onClientError);
    connect(m_client, &IFileTransferClient::protocolLog,
            this, &FileTransferController::onClientProtocolLog);
    connect(m_client, &IFileTransferClient::rawFrame,
            this, &FileTransferController::onClientRawFrame);
}

void FileTransferController::transitionTo(State state)
{
    m_stateMachine.requestTransition(state);
    emit stateChanged(currentState());
    emit buttonStateChanged();
}

void FileTransferController::addRecord(const TransferRecord &record)
{
    m_records.append(record);
    emit recordAdded(record);
}

void FileTransferController::addError(const QString &error)
{
    const QString entry = QStringLiteral("[%1] %2")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")))
        .arg(error);
    m_errorLog.append(entry);
}

} // namespace FileTransfer
