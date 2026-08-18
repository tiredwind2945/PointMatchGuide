#include "iec104server.h"
#include "iec104serverworker.h"

// ================= 构造 / 析构 =================
Iec104Server::Iec104Server(QObject *parent)
    : QObject(parent)
{
    // 工作线程：承载 lib60870 threadless 从站轮询
    m_thread = new QThread(this);
    m_thread->setObjectName(QStringLiteral("iec104_server_worker"));
    m_worker = new Iec104ServerWorker();
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    // 必须先在工作线程释放 lib60870 资源，再退出事件循环，避免关闭竞态。
    connect(m_worker, &Iec104ServerWorker::shutdownFinished,
            m_thread, &QThread::quit, Qt::DirectConnection);

    // worker 信号 → 本类槽（自动队列连接，跨线程安全）
    connect(m_worker, &Iec104ServerWorker::serverStarted,
            this, &Iec104Server::onServerStarted);
    connect(m_worker, &Iec104ServerWorker::serverStartFailed,
            this, &Iec104Server::onServerStartFailed);
    connect(m_worker, &Iec104ServerWorker::serverStopped,
            this, &Iec104Server::onServerStopped);
    connect(m_worker, &Iec104ServerWorker::clientConnected,
            this, &Iec104Server::onClientConnected);
    connect(m_worker, &Iec104ServerWorker::clientDisconnected,
            this, &Iec104Server::onClientDisconnected);
    connect(m_worker, &Iec104ServerWorker::eventOccurred,
            this, &Iec104Server::eventOccurred);
    connect(m_worker, &Iec104ServerWorker::commandReceived,
            this, &Iec104Server::commandReceived);
    connect(m_worker, &Iec104ServerWorker::pointUpdated,
            this, &Iec104Server::pointUpdated);
    connect(m_worker, &Iec104ServerWorker::frameSent,
            this, &Iec104Server::onFrameSent);
    connect(m_worker, &Iec104ServerWorker::frameReceived,
            this, &Iec104Server::onFrameReceived);

    m_thread->start();
}

Iec104Server::~Iec104Server()
{
    if (m_thread && m_thread->isRunning()) {
        // shutdownFinished 仅在工作线程完成资源释放后触发 quit，避免清理任务被跳过。
        QMetaObject::invokeMethod(m_worker, "shutdown", Qt::QueuedConnection);
        m_thread->wait();
    }
    m_worker = nullptr;
}

// ================= 服务端管理 =================
void Iec104Server::start(const QString &ip, int port, quint16 asduAddr)
{
    const QString bindIp = ip.trimmed().isEmpty() ? QStringLiteral("0.0.0.0") : ip.trimmed();
    setRunning(false);
    emit eventOccurred(QString("启动 104 服务端 %1:%2 ...").arg(bindIp).arg(port));
    QMetaObject::invokeMethod(m_worker, "startServer", Qt::QueuedConnection,
                              Q_ARG(QString, bindIp), Q_ARG(int, port),
                              Q_ARG(quint16, asduAddr));
}

void Iec104Server::stop()
{
    setRunning(false);
    QMetaObject::invokeMethod(m_worker, "stopServer", Qt::QueuedConnection);
}

qint64 Iec104Server::onlineSeconds() const
{
    if (!m_running || !m_startTime.isValid())
        return 0;
    return m_startTime.secsTo(QDateTime::currentDateTime());
}

void Iec104Server::setPointValue(int ioa, int type, bool yxOn, float ycValue,
                                 quint8 quality, bool spontaneous)
{
    QMetaObject::invokeMethod(m_worker, "setPointValue", Qt::QueuedConnection,
                              Q_ARG(int, ioa), Q_ARG(int, type), Q_ARG(bool, yxOn),
                              Q_ARG(float, ycValue), Q_ARG(quint8, quality),
                              Q_ARG(bool, spontaneous));
}

void Iec104Server::removePoint(int ioa)
{
    QMetaObject::invokeMethod(m_worker, "removePoint", Qt::QueuedConnection,
                              Q_ARG(int, ioa));
}

// ================= 状态 =================
void Iec104Server::setRunning(bool running)
{
    if (m_running == running)
        return;
    m_running = running;
    if (running)
        m_startTime = QDateTime::currentDateTime();
    emit stateChanged(running);
}

// ================= 工作线程回调桥接 =================
void Iec104Server::onServerStarted()
{
    setRunning(true);
}

void Iec104Server::onServerStartFailed(const QString &reason)
{
    setRunning(false);
    emit eventOccurred(reason);
}

void Iec104Server::onServerStopped()
{
    setRunning(false);
    // 库停止时直接关闭连接、不逐条回调 CLOSED，这里统一清零客户端计数
    m_clientCount = 0;
}

void Iec104Server::onClientConnected(const QString &ip)
{
    ++m_clientCount;
    emit clientConnected(ip);
}

void Iec104Server::onClientDisconnected(const QString &ip)
{
    if (m_clientCount > 0)
        --m_clientCount;
    emit clientDisconnected(ip);
}

void Iec104Server::onFrameSent(const QByteArray &raw)
{
    ++m_txCount;
    emit frameSent(raw);
}

void Iec104Server::onFrameReceived(const QByteArray &raw)
{
    ++m_rxCount;
    emit frameReceived(raw);
}
