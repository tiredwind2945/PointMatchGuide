#include "goose_engine.h"

#include "goose_socket.h"
#include "goose_publisher.h"
#include "goose_subscriber.h"

#include <QSet>

GooseEngine::GooseEngine(QObject *parent)
    : QObject(parent)
{
}

GooseEngine::~GooseEngine()
{
    stop();
}

bool GooseEngine::start(const QString &ifname, const QString &srcMac,
                        const QVector<GooseChannel> &channels, QString *errMsg)
{
    stop();

    if (ifname.isEmpty()) {
        if (errMsg) *errMsg = QStringLiteral("未指定 GOOSE 网卡。");
        return false;
    }
    if (channels.isEmpty()) {
        if (errMsg) *errMsg = QStringLiteral("SCD 中未发现 GOOSE 控制块。");
        return false;
    }

    // 收集去重的组播订阅 MAC
    QSet<QString> macSet;
    for (const GooseChannel &ch : channels) {
        if (!ch.multicastMac.isEmpty())
            macSet.insert(ch.multicastMac);
    }

    m_socket = new GooseSocket(this);
    connect(m_socket, &GooseSocket::errorOccurred,
            this, &GooseEngine::errorOccurred);
    if (!m_socket->open(ifname, macSet.values(), errMsg)) {
        delete m_socket;
        m_socket = nullptr;
        return false;
    }

    m_publisher = new GoosePublisher(m_socket, this);
    m_publisher->setSourceMac(srcMac);
    for (const GooseChannel &ch : channels)
        m_publisher->addChannel(ch);
    connect(m_publisher, &GoosePublisher::published,
            this, &GooseEngine::published);

    m_subscriber = new GooseSubscriber(m_socket, this);
    for (const GooseChannel &ch : channels)
        m_subscriber->addSubscription(ch);
    connect(m_subscriber, &GooseSubscriber::pduReceived,
            this, [this](const GoosePdu &pdu) {
                ++m_receivedCount;
                emit pduReceived(pdu);
            });
    connect(m_socket, &GooseSocket::frameReceived,
            m_subscriber, &GooseSubscriber::onFrameReceived);

    return true;
}

void GooseEngine::stop()
{
    if (m_subscriber) {
        delete m_subscriber;
        m_subscriber = nullptr;
    }
    if (m_publisher) {
        delete m_publisher;
        m_publisher = nullptr;
    }
    if (m_socket) {
        m_socket->close();
        delete m_socket;
        m_socket = nullptr;
    }
}

bool GooseEngine::isRunning() const
{
    return m_socket && m_socket->isOpen();
}

QString GooseEngine::interfaceName() const
{
    return m_socket ? m_socket->interfaceName() : QString();
}

int GooseEngine::channelCount() const
{
    return m_publisher ? m_publisher->channelCount() : 0;
}

quint32 GooseEngine::publishedCount() const
{
    return m_publisher ? m_publisher->publishedCount() : 0;
}

void GooseEngine::onPointChanged(const QString &ied, const QString &ref,
                                 const QVariant &value, quint8 quality)
{
    // 发布器在套接字未打开时内部忽略发送（publishChannel 已保护）
    if (m_publisher)
        m_publisher->onPointChanged(ied, ref, value, quality);
}
