#include "iec61850client.h"

#include <QDateTime>
#include <QTimer>
#include <cstring>

// ================= BER / 报文构造（对齐 61850 冒烟测试验证过的编码） =================
QByteArray Iec61850Client::berLen(int len)
{
    QByteArray out;
    if (len <= 127) {
        out.append(char(len));
    } else if (len <= 0xFF) {
        out.append(char(0x81));
        out.append(char(len));
    } else {
        out.append(char(0x82));
        out.append(char((len >> 8) & 0xFF));
        out.append(char(len & 0xFF));
    }
    return out;
}

QByteArray Iec61850Client::tlv(quint8 tag, const QByteArray &content)
{
    QByteArray out;
    out.append(char(tag));
    out.append(berLen(content.size()));
    out.append(content);
    return out;
}

QByteArray Iec61850Client::cospLen(int len)
{
    QByteArray out;
    if (len <= 254) {
        out.append(char(len));
    } else {
        out.append(char(0xFF));
        out.append(char((len >> 8) & 0xFF));
        out.append(char(len & 0xFF));
    }
    return out;
}

QByteArray Iec61850Client::tpktData(const QByteArray &payload)
{
    QByteArray cotp;
    cotp.append(char(0x02));   // LI
    cotp.append(char(0xF0));   // DT
    cotp.append(char(0x80));   // EOT=1, TPDU-NR=0
    cotp.append(payload);

    QByteArray tpkt;
    tpkt.append(char(0x03));
    tpkt.append(char(0x00));
    tpkt.append(char((4 + cotp.size()) >> 8));
    tpkt.append(char((4 + cotp.size()) & 0xFF));
    tpkt.append(cotp);
    return tpkt;
}

QByteArray Iec61850Client::buildSessionData(const QByteArray &coppData)
{
    QByteArray spdu;
    spdu.append(QByteArray::fromHex("01000100"));
    spdu.append(coppData);
    return spdu;
}

QByteArray Iec61850Client::buildCoppData(const QByteArray &mmsPdu)
{
    return tlv(0x61, tlv(0x30,
        QByteArray::fromHex("020103") + tlv(0xA0, mmsPdu)));
}

QByteArray Iec61850Client::buildCp(const QByteArray &aarq)
{
    const QByteArray hcList = QByteArray::fromHex(
        "300f020101060452010001300406025101"
        "3010020103060528ca220201300406025101");

    QByteArray userData;
    userData.append(tlv(0x30,
        QByteArray::fromHex("020101") + tlv(0xA0, aarq)));

    QByteArray inner;
    inner.append(tlv(0x81, QByteArray::fromHex("00000001")));
    inner.append(tlv(0x82, QByteArray::fromHex("00000001")));
    inner.append(tlv(0xA4, hcList));
    inner.append(QByteArray::fromHex("88020600"));
    inner.append(tlv(0x61, userData));

    QByteArray cp;
    cp.append(QByteArray::fromHex("a003800101"));
    cp.append(tlv(0xA2, inner));
    return tlv(0x31, cp);
}

QByteArray Iec61850Client::buildSessionConnect(const QByteArray &cp)
{
    QByteArray fixed = QByteArray::fromHex("050613010016010214020002");
    QByteArray spdu;
    spdu.append(char(0x0D));
    spdu.append(cospLen(12 + 4 + 2 + cp.size()));
    spdu.append(fixed);
    spdu.append(QByteArray::fromHex("34020001"));
    spdu.append(char(0xC1));
    spdu.append(cospLen(cp.size()));
    spdu.append(cp);
    return spdu;
}

QByteArray Iec61850Client::buildAarq()
{
    QByteArray mmsDetail;
    mmsDetail.append(QByteArray::fromHex("80020001"));
    mmsDetail.append(QByteArray::fromHex("8103050000"));
    mmsDetail.append(QByteArray::fromHex("820c03ffffffffffffffffffffff"));
    const QByteArray initDetail = tlv(0xA4, mmsDetail);

    QByteArray initBody;
    initBody.append(tlv(0x80, QByteArray::fromHex("00fa00")));
    initBody.append(tlv(0x81, QByteArray::fromHex("05")));
    initBody.append(tlv(0x82, QByteArray::fromHex("05")));
    initBody.append(tlv(0x83, QByteArray::fromHex("05")));
    initBody.append(initDetail);
    const QByteArray mmsInitReq = tlv(0xA8, initBody);

    const QByteArray external = tlv(0x28,
        QByteArray::fromHex("020103") + tlv(0xA0, mmsInitReq));

    QByteArray aarqBody;
    aarqBody.append(QByteArray::fromHex("80020780"));
    aarqBody.append(tlv(0xA1, QByteArray::fromHex("06052b0a030001")));
    aarqBody.append(tlv(0xA2, QByteArray::fromHex("06042b4e0f21")));
    aarqBody.append(tlv(0xA3, QByteArray::fromHex("020121")));
    aarqBody.append(tlv(0xA6, QByteArray::fromHex("06042b4e0f69")));
    aarqBody.append(tlv(0xA7, QByteArray::fromHex("020169")));
    aarqBody.append(tlv(0xBE, external));
    return tlv(0x60, aarqBody);
}

QByteArray Iec61850Client::buildGetNameList(int invokeId, const QByteArray &afterName)
{
    const QByteArray objClass = tlv(0xA0, tlv(0x80, QByteArray::fromHex("09")));
    const QByteArray objScope = tlv(0xA1, tlv(0x80, QByteArray()));
    QByteArray body = objClass + objScope;
    if (!afterName.isEmpty())
        body += tlv(0x82, afterName);
    const QByteArray service  = tlv(0xA1, body);
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

QByteArray Iec61850Client::buildGetNameListDom(const QByteArray &domain, int invokeId,
                                               const QByteArray &afterName)
{
    const QByteArray objClass = tlv(0xA0, tlv(0x80, QByteArray::fromHex("00")));
    const QByteArray objScope = tlv(0xA1, tlv(0x81, domain));
    QByteArray body = objClass + objScope;
    if (!afterName.isEmpty())
        body += tlv(0x82, afterName);
    const QByteArray service = tlv(0xA1, body);
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

QByteArray Iec61850Client::buildRead(const QByteArray &domain, const QByteArray &item,
                                     int invokeId)
{
    const QByteArray domSpec = tlv(0xA1, tlv(0x1A, domain) + tlv(0x1A, item));
    const QByteArray varSpec = tlv(0xA0, domSpec);
    const QByteArray vaList  = tlv(0x30, varSpec);
    const QByteArray vaSpec  = tlv(0xA1, tlv(0xA0, vaList));
    const QByteArray service = tlv(0xA4, vaSpec);
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

QByteArray Iec61850Client::buildWrite(const QByteArray &domain, const QByteArray &item,
                                      const QByteArray &data, int invokeId)
{
    const QByteArray objName = tlv(0xA1, tlv(0x1A, domain) + tlv(0x1A, item));
    const QByteArray varSpec = tlv(0xA0, objName);
    const QByteArray spec    = tlv(0xA0, tlv(0x30, varSpec));
    const QByteArray service = tlv(0xA5, spec + tlv(0xA0, data));
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

QByteArray Iec61850Client::buildBoolData(bool v)
{
    return tlv(0x82, QByteArray(1, char(v ? 1 : 0)));
}

QByteArray Iec61850Client::buildFloatData(float v)
{
    quint32 bits;
    memcpy(&bits, &v, 4);
    QByteArray out = QByteArray::fromHex("87 05 08");
    out.append(char((bits >> 24) & 0xFF));
    out.append(char((bits >> 16) & 0xFF));
    out.append(char((bits >> 8) & 0xFF));
    out.append(char(bits & 0xFF));
    return out;
}

QByteArray Iec61850Client::buildIntData(qint32 v)
{
    QByteArray out;
    out.append(char((v >> 24) & 0xFF));
    out.append(char((v >> 16) & 0xFF));
    out.append(char((v >> 8) & 0xFF));
    out.append(char(v & 0xFF));
    return tlv(0x84, out);
}

QStringList Iec61850Client::extractNames(const QByteArray &payload)
{
    QStringList names;
    for (int i = 0; i + 1 < payload.size(); ++i) {
        if (quint8(payload.at(i)) != 0x1A)
            continue;
        int lenBytes = 0;
        int strLen = 0;
        const quint8 first = quint8(payload.at(i + 1));
        if (first <= 127) {
            lenBytes = 1;
            strLen = first;
        } else if ((first & 0x7F) == 1 && i + 2 < payload.size()) {
            lenBytes = 2;
            strLen = quint8(payload.at(i + 2));
        } else {
            continue;
        }
        if (strLen > 0 && i + 1 + lenBytes + strLen <= payload.size())
            names << QString::fromUtf8(payload.mid(i + 1 + lenBytes, strLen));
    }
    return names;
}

QByteArray Iec61850Client::unwrapMmsPdu(const QByteArray &payload)
{
    // 收到的载荷：01 00 01 00（COSP GIVE-TOKEN）| 61(COPP){ 30{ 02 01 03 A0{ MMS PDU } } }
    auto contentOf = [](const QByteArray &p, quint8 expectTag) -> QByteArray {
        if (p.size() < 2 || quint8(p.at(0)) != expectTag)
            return QByteArray();
        const quint8 lenByte = quint8(p.at(1));
        int len = 0, lenBytes = 1;
        if (lenByte <= 127) {
            len = lenByte;
        } else {
            const int n = lenByte & 0x7F;
            if (n < 1 || n > 2 || p.size() < 2 + n)
                return QByteArray();
            for (int i = 0; i < n; ++i)
                len = (len << 8) | quint8(p.at(2 + i));
            lenBytes = 1 + n;
        }
        if (p.size() < 1 + lenBytes + len)
            return QByteArray();
        return p.mid(1 + lenBytes, len);
    };

    QByteArray p = payload;
    if (p.startsWith(QByteArray::fromHex("01000100")))
        p = p.mid(4);
    // 依次取 61、30、A0 的内容（逐层进入）
    p = contentOf(p, 0x61);      // 61 → 内容（30 TLV）
    if (p.isEmpty())
        return QByteArray();
    p = contentOf(p, 0x30);      // 30 → 内容（02 01 03 A0{ MMS }）
    if (p.isEmpty())
        return QByteArray();
    if (!p.startsWith(QByteArray::fromHex("020103")))
        return QByteArray();
    p = p.mid(3);                // 跳过 02 01 03 → A0{ MMS }
    p = contentOf(p, 0xA0);      // A0 → 内容即 MMS PDU
    return p;
}

bool Iec61850Client::decodeData(const QByteArray &d, QVariant *out)
{
    if (d.size() < 2)
        return false;
    const quint8 tag = quint8(d.at(0));
    const QByteArray c = d.mid(2);   // 忽略长度字节（简化：假定短格式）
    switch (tag) {
    case 0x82:   // boolean
        if (out) *out = QVariant(!c.isEmpty() && c.at(0) != 0);
        return true;
    case 0x84:   // integer（1~4 字节有符号，大端）
        if (c.isEmpty() || c.size() > 4)
            return false;
        {
            qint32 v = (c.at(0) & 0x80) ? -1 : 0;
            for (int i = 0; i < c.size(); ++i)
                v = (v << 8) | quint8(c.at(i));
            if (out) *out = QVariant(v);
        }
        return true;
    case 0x85:   // unsigned
        if (c.isEmpty() || c.size() > 4)
            return false;
        {
            quint32 v = 0;
            for (int i = 0; i < c.size(); ++i)
                v = (v << 8) | quint8(c.at(i));
            if (out) *out = QVariant(v);
        }
        return true;
    case 0x87:   // SISCO real：05 08 + IEEE754 单精度大端
        if (c.size() >= 6 && quint8(c.at(0)) == 0x05 && quint8(c.at(1)) == 0x08) {
            quint32 bits = (quint32(quint8(c.at(2))) << 24)
                         | (quint32(quint8(c.at(3))) << 16)
                         | (quint32(quint8(c.at(4))) << 8)
                         | quint32(quint8(c.at(5)));
            float f;
            memcpy(&f, &bits, 4);
            if (out) *out = QVariant(double(f));
            return true;
        }
        return false;
    case 0x89:   // visible-string
        if (out) *out = QVariant(QString::fromUtf8(c));
        return true;
    default:
        return false;
    }
}

// ================= 连接 / 关联 =================
Iec61850Client::Iec61850Client(QObject *parent)
    : QObject(parent)
{
    connect(&m_sock, &QTcpSocket::connected, this, &Iec61850Client::onSocketConnected);
    connect(&m_sock, &QTcpSocket::readyRead, this, &Iec61850Client::onReadyRead);
    connect(&m_sock, &QTcpSocket::disconnected, this, &Iec61850Client::onSocketDisconnected);
    connect(&m_sock, &QTcpSocket::errorOccurred, this, &Iec61850Client::onSocketError);
    m_requestTimer.setSingleShot(true);
    m_requestTimer.setInterval(10000);
    connect(&m_requestTimer, &QTimer::timeout, this, [this]() {
        emit eventOccurred("请求超时（10s）");
        failPending("请求超时（10s）");
    });
}

void Iec61850Client::connectTo(const QString &ip, int port)
{
    if (m_state != Disconnected)
        disconnect();
    m_rx.clear();
    m_associated = false;
    m_requestPending = false;
    m_pendingOperation = PendingOperation::None;
    m_requestTimer.stop();
    m_gnlNames.clear();
    setState(Connecting);
    emit eventOccurred(QString("连接 %1:%2 ...").arg(ip).arg(port));
    m_sock.connectToHost(ip, port);
}

void Iec61850Client::disconnect()
{
    m_sock.disconnectFromHost();
    setState(Disconnected);
}

// ================= 请求接口 =================
bool Iec61850Client::requestNameList(const QString &domain)
{
    if (!isAssociated() || m_requestPending)
        return false;
    m_requestPending = true;
    m_pendingOperation = PendingOperation::NameList;
    m_pendingDomain = domain;
    m_pendingItem.clear();
    m_pendingInvoke = nextInvokeId();
    m_requestTimer.start();
    m_gnlDomain = domain;
    m_gnlNames.clear();
    sendMms(domain.isEmpty() ? buildGetNameList(m_pendingInvoke)
                             : buildGetNameListDom(domain.toUtf8(), m_pendingInvoke));
    return true;
}

bool Iec61850Client::readVariable(const QString &domain, const QString &item)
{
    if (!isAssociated() || m_requestPending || domain.isEmpty() || item.isEmpty())
        return false;
    m_requestPending = true;
    m_pendingOperation = PendingOperation::Read;
    m_pendingDomain = domain;
    m_pendingItem = item;
    m_pendingInvoke = nextInvokeId();
    m_requestTimer.start();
    sendMms(buildRead(domain.toUtf8(), item.toUtf8(), m_pendingInvoke));
    return true;
}

bool Iec61850Client::writeVariable(const QString &domain, const QString &item,
                                   const QVariant &value)
{
    if (!isAssociated() || m_requestPending || domain.isEmpty() || item.isEmpty())
        return false;
    QByteArray data;
    switch (value.type()) {
    case QVariant::Bool:
        data = buildBoolData(value.toBool());
        break;
    case QVariant::Int:
    case QVariant::LongLong:
        data = buildIntData(static_cast<qint32>(value.toInt()));
        break;
    case QVariant::Double:
        data = buildFloatData(static_cast<float>(value.toDouble()));
        break;
    default:
        emit writeFinished(domain, item, false,
                           QString("不支持的写入类型：%1").arg(value.typeName()));
        return false;
    }
    m_requestPending = true;
    m_pendingOperation = PendingOperation::Write;
    m_pendingDomain = domain;
    m_pendingItem = item;
    m_pendingInvoke = nextInvokeId();
    m_requestTimer.start();
    sendMms(buildWrite(domain.toUtf8(), item.toUtf8(), data, m_pendingInvoke));
    return true;
}

// ================= 收发 =================
void Iec61850Client::sendMms(const QByteArray &mmsPdu)
{
    const QByteArray frame = buildSessionData(buildCoppData(mmsPdu));
    emit eventOccurred(QString("TX MMS invokeId=%1").arg(m_pendingInvoke));
    sendFrame(tpktData(frame));
}

void Iec61850Client::sendFrame(const QByteArray &raw)
{
    if (raw.isEmpty())
        return;
    emit frameSent(raw);
    m_sock.write(raw);
}

void Iec61850Client::onSocketConnected()
{
    emit eventOccurred("TCP 已连接，发送 COTP CR");
    // COTP CR：与 61850 冒烟测试一致（MMSLite TP0 校验要求）
    sendFrame(QByteArray::fromHex(
        "0300001611e00000000100c0010dc1020001c2020001"));
}

void Iec61850Client::onReadyRead()
{
    m_rx += m_sock.readAll();
    while (m_rx.size() >= 4) {
        const int frameLen = (quint8(m_rx.at(2)) << 8) | quint8(m_rx.at(3));
        if (frameLen < 4 || frameLen > 65535) {
            m_rx.clear();
            return;
        }
        if (m_rx.size() < frameLen)
            break;
        const QByteArray frame = m_rx.left(frameLen);
        m_rx.remove(0, frameLen);
        emit frameReceived(frame);
        if (quint8(frame.at(0)) != 0x03)
            continue;
        const int li = quint8(frame.at(4));
        if (li < 2 || frame.size() < 4 + 1 + li)
            continue;
        const quint8 tpdu = quint8(frame.at(5));
        if (tpdu == 0xD0) {
            // COTP CC → 发送会话层 CONNECT（含 CP + AARQ + MMS Initiate）
            emit eventOccurred("收到 COTP CC，发送 CONNECT");
            sendFrame(tpktData(buildSessionConnect(buildCp(buildAarq()))));
            continue;
        }
        if (tpdu != 0xF0)
            continue;
        processPayload(frame.mid(4 + 1 + li));
    }
}

void Iec61850Client::processPayload(const QByteArray &payload)
{
    if (!m_associated) {
        // 会话层 ACCEPT（0x0E，含 CPA + AARE + MMS Initiate A9）
        if (quint8(payload.at(0)) == 0x0E
            && payload.contains(QByteArray::fromHex("61"))
            && payload.contains(QByteArray::fromHex("a9"))) {
            m_associated = true;
            setState(Associated);
            emit eventOccurred("关联成功（AARE + MMS Initiate）");
        } else {
            emit eventOccurred("关联响应异常：" + payload.toHex(' '));
        }
        return;
    }
    processAssociatedPayload(payload);
}

void Iec61850Client::processAssociatedPayload(const QByteArray &payload)
{
    const QByteArray mms = unwrapMmsPdu(payload);
    if (mms.isEmpty()) {
        emit eventOccurred("响应包装解析失败：" + payload.toHex(' '));
        return;
    }

    // InformationReport（UnconfirmedPDU [3] = 0xA3）：仅提示
    if (quint8(mms.at(0)) == 0xA3) {
        emit eventOccurred("收到 InformationReport（未解码）");
        emit reportReceived(mms);
        return;
    }

    if (!m_requestPending)
        return;
    const quint8 tag = quint8(mms.at(0));
    if (tag == 0xA2) {
        // confirmed-ErrorPDU：请求失败
        const QString err = QString("MMS 错误响应：%1")
                                .arg(QString::fromLatin1(mms.toHex(' ')));
        emit eventOccurred(err);
        failPending(err);
        return;
    }
    if (tag != 0xA1) {
        emit eventOccurred("未识别响应：" + mms.toHex(' '));
        return;
    }

    // Write 成功响应（Write-Response A5）优先判定
    if (m_pendingOperation == PendingOperation::Write
        && mms.contains(QByteArray::fromHex("a5"))) {
        m_requestTimer.stop();
        m_requestPending = false;
        m_pendingOperation = PendingOperation::None;
        emit writeFinished(m_pendingDomain, m_pendingItem, true, QString());
        emit eventOccurred(QString("Write %1/%2 成功")
                               .arg(m_pendingDomain).arg(m_pendingItem));
        return;
    }

    if (m_pendingOperation == PendingOperation::NameList) {
        // GetNameList 响应
        const QStringList page = extractNames(mms);
        m_gnlNames += page;
        const bool lastPage = mms.contains(QByteArray::fromHex("810100"));
        if (lastPage) {
            m_requestTimer.stop();
            m_requestPending = false;
            m_pendingOperation = PendingOperation::None;
            emit nameListReceived(m_gnlDomain, m_gnlNames, true);
            emit eventOccurred(QString("GetNameList 完成：%1 个名称").arg(m_gnlNames.size()));
        } else {
            // 翻页：以本页最后一个名称为 continueAfter 续传
            if (page.isEmpty()) {
                failPending("GetNameList 续传响应不含名称");
                return;
            }
            const int nextInvoke = nextInvokeId();
            m_pendingInvoke = nextInvoke;
            m_requestTimer.start();
            // VMD 域列表与域内变量列表使用各自的对象范围编码。
            sendMms(m_gnlDomain.isEmpty()
                        ? buildGetNameList(nextInvoke, page.last().toUtf8())
                        : buildGetNameListDom(m_gnlDomain.toUtf8(), nextInvoke,
                                              page.last().toUtf8()));
            emit eventOccurred(QString("GetNameList 续传（已累计 %1）").arg(m_gnlNames.size()));
        }
        return;
    }

    // Read 响应：Read-Response（SISCO A4）内的 [1] success（A1 构造标签）内容即 Data 元素
    const int a4 = mms.indexOf(QByteArray::fromHex("a4"));
    const int successIdx = a4 >= 0 ? mms.indexOf(QByteArray::fromHex("a1"), a4) : -1;
    if (successIdx >= 0 && successIdx + 2 <= mms.size()) {
        const quint8 lenByte = quint8(mms.at(successIdx + 1));
        int len = 0, lenBytes = 1;
        if (lenByte <= 127) {
            len = lenByte;
        } else {
            const int n = lenByte & 0x7F;
            if (n < 1 || n > 2 || successIdx + 2 + n > mms.size())
                len = -1;
            else {
                len = 0;
                for (int i = 0; i < n; ++i)
                    len = (len << 8) | quint8(mms.at(successIdx + 2 + i));
                lenBytes = 1 + n;
            }
        }
        if (len > 0 && successIdx + 1 + lenBytes + len <= mms.size()) {
            const QByteArray dataTlv = mms.mid(successIdx + 1 + lenBytes, len);
            QVariant v;
            if (decodeData(dataTlv, &v)) {
                m_requestTimer.stop();
                m_requestPending = false;
                m_pendingOperation = PendingOperation::None;
                emit valueRead(m_pendingDomain, m_pendingItem, true, v, QString());
                emit eventOccurred(QString("Read %1/%2 = %3")
                                       .arg(m_pendingDomain).arg(m_pendingItem)
                                       .arg(v.toString()));
                return;
            }
        }
    }
    const QString err = QString("响应解析失败：%1")
                            .arg(QString::fromLatin1(mms.toHex(' ')));
    emit eventOccurred(err);
    failPending(err);
}

void Iec61850Client::failPending(const QString &error)
{
    const QString domain = m_pendingDomain;
    const QString item = m_pendingItem;
    const PendingOperation operation = m_pendingOperation;
    m_requestTimer.stop();
    m_requestPending = false;
    m_pendingOperation = PendingOperation::None;
    if (operation == PendingOperation::Write)
        emit writeFinished(domain, item, false, error);
    else if (operation == PendingOperation::NameList)
        emit nameListReceived(m_gnlDomain, QStringList(), false);
    else if (operation == PendingOperation::Read)
        emit valueRead(domain, item, false, QVariant(), error);
}

void Iec61850Client::onSocketDisconnected()
{
    if (m_requestPending) {
        emit eventOccurred("连接断开，在途请求取消");
        failPending("连接断开");
    }
    emit eventOccurred("连接断开");
    setState(Disconnected);
}

void Iec61850Client::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error);
    if (m_requestPending) {
        failPending(QString("socket 错误：%1").arg(m_sock.errorString()));
    }
    emit eventOccurred(QString("socket 错误：%1").arg(m_sock.errorString()));
    setState(Disconnected);
}

void Iec61850Client::setState(State s)
{
    if (m_state == s)
        return;
    m_state = s;
    emit stateChanged(s);
}
