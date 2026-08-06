#include "goose_subscriber.h"

#include "goose_codec.h"
#include "goose_socket.h"

GooseSubscriber::GooseSubscriber(GooseSocket *socket, QObject *parent)
    : QObject(parent)
    , m_socket(socket)
{
}

void GooseSubscriber::clear()
{
    m_channels.clear();
    m_datSetChannel.clear();
}

void GooseSubscriber::addSubscription(const GooseChannel &ch)
{
    if (ch.datSet.isEmpty())
        return;
    const int idx = m_channels.size();
    m_channels.append(ch);
    m_datSetChannel.insert(ch.datSet, idx);
}

void GooseSubscriber::onFrameReceived(const QByteArray &frame)
{
    quint16 appId = 0;
    QByteArray apdu;
    QString dstMac, srcMac;
    if (!GooseCodec::parseFrame(frame, &appId, &dstMac, &srcMac, &apdu))
        return;

    GoosePdu pdu;
    if (!GooseCodec::decodePdu(apdu, &pdu))
        return;

    emit pduReceived(pdu);

    // 按 datSet 映射回 61850 点引用
    const int idx = m_datSetChannel.value(pdu.datSet, -1);
    if (idx < 0 || pdu.allData.size() > m_channels.at(idx).refs.size())
        return;

    const GooseChannel &ch = m_channels.at(idx);
    for (int i = 0; i < pdu.allData.size(); ++i) {
        const QVariant &v = pdu.allData.at(i);
        if (v.isValid())
            emit refReceived(ch.iedName, ch.refs.at(i), v);
    }
}
