#include "goose_publisher.h"

#include "goose_codec.h"
#include "goose_socket.h"

#include <QTimer>
#include <QDateTime>

GoosePublisher::GoosePublisher(GooseSocket *socket, QObject *parent)
    : QObject(parent)
    , m_socket(socket)
{
}

void GoosePublisher::clear()
{
    for (QTimer *t : m_timers) {
        if (t)
            t->stop();
    }
    m_channels.clear();
    m_stNum.clear();
    m_sqNum.clear();
    m_values.clear();
    m_timers.clear();
    m_refChannel.clear();
    m_refIndex.clear();
}

void GoosePublisher::addChannel(const GooseChannel &ch)
{
    const int idx = m_channels.size();
    m_channels.append(ch);
    m_stNum.append(0);
    m_sqNum.append(0);
    m_values.append(QVector<QVariant>(ch.refs.size()));

    // 建立点引用 → 通道/索引映射
    for (int i = 0; i < ch.refs.size(); ++i) {
        m_refChannel.insert(ch.refs.at(i), idx);
        m_refIndex.insert(ch.refs.at(i), i);
    }

    // 心跳定时器：按 maxTime（默认 1000ms）周期重发，sqNum 递增
    int interval = static_cast<int>(ch.maxTime > 0 ? ch.maxTime : 1000);
    if (interval < 100)
        interval = 100;
    auto *timer = new QTimer(this);
    timer->setInterval(interval);
    connect(timer, &QTimer::timeout, this, [this, idx]() { publishChannel(idx, false); });
    timer->start();
    m_timers.append(timer);
}

void GoosePublisher::onPointChanged(const QString &ied, const QString &ref,
                                    const QVariant &value, quint8 quality)
{
    Q_UNUSED(ied)
    Q_UNUSED(quality)

    const int idx = m_refChannel.value(ref, -1);
    if (idx < 0)
        return;

    m_values[idx][m_refIndex.value(ref)] = value;
    publishChannel(idx, true);
}

void GoosePublisher::publishChannel(int idx, bool dataChanged)
{
    if (idx < 0 || idx >= m_channels.size() || !m_socket || !m_socket->isOpen())
        return;

    const GooseChannel &ch = m_channels[idx];

    if (dataChanged) {
        // 数据变化：stNum +1、sqNum 清零
        m_stNum[idx] += 1;
        m_sqNum[idx] = 0;
    } else {
        // 心跳：sqNum +1
        m_sqNum[idx] += 1;
    }

    GoosePdu pdu;
    pdu.gocbRef = ch.gocbRef;
    pdu.timeAllowedToLive = ch.maxTime > 0 ? ch.maxTime : 1000;
    pdu.datSet = ch.datSet;
    pdu.goID = ch.goID.isEmpty() ? ch.gocbRef : ch.goID;
    pdu.timestampMs = quint64(QDateTime::currentMSecsSinceEpoch());
    pdu.stNum = m_stNum[idx];
    pdu.sqNum = m_sqNum[idx];
    pdu.test = false;
    pdu.confRev = ch.confRev;
    pdu.ndsCom = false;
    pdu.numDatSetEntries = static_cast<quint32>(ch.refs.size());
    pdu.allData = m_values[idx];

    const QByteArray apdu = GooseCodec::encodePdu(pdu);
    const QByteArray frame = GooseCodec::buildFrame(
        apdu, GooseCodec::appIdToU16(ch.appId),
        ch.multicastMac, m_srcMac, ch.vlanId, ch.vlanPriority);

    if (m_socket->sendFrame(frame) >= 0) {
        ++m_publishedCount;
        emit published(ch.gocbRef);
    }
}
