#include "goose_codec.h"

#include <QDateTime>
#include <cstring>

namespace {

// 构造一个 BER TLV（tag + 定长内容）
QByteArray berTag(quint8 tag, const QByteArray &content)
{
    QByteArray out;
    out.append(char(tag));

    const int len = content.size();
    if (len < 0x80) {
        out.append(char(len));
    } else {
        QByteArray lb;
        int n = len;
        while (n > 0) {
            lb.prepend(char(n & 0xFF));
            n >>= 8;
        }
        out.append(char(0x80 | lb.size()));
        out.append(lb);
    }
    out.append(content);
    return out;
}

// 非负整数 → 最小 BER INTEGER 内容（正数，高位补 0 保证符号位为 0）
QByteArray berUint(quint32 value)
{
    QByteArray b;
    if (value == 0) {
        b.append(char(0));
        return b;
    }
    while (value > 0) {
        b.prepend(char(value & 0xFF));
        value >>= 8;
    }
    if (b.at(0) & 0x80)
        b.prepend(char(0));
    return b;
}

// 8 字节大端毫秒时间戳内容
QByteArray berUtc(quint64 ms)
{
    QByteArray b;
    for (int i = 7; i >= 0; --i)
        b.append(char((ms >> (8 * i)) & 0xFF));
    return b;
}

// 解析一个 BER TLV；成功返回 true，pos 指向内容之后
bool readTlv(const QByteArray &data, int &pos, quint8 *tag, QByteArray *content)
{
    if (pos >= data.size())
        return false;
    *tag = static_cast<quint8>(data.at(pos++));
    if (pos >= data.size())
        return false;

    const quint8 lenByte = static_cast<quint8>(data.at(pos++));
    int len = 0;
    if ((lenByte & 0x80) == 0) {
        len = lenByte;
    } else {
        const int nbytes = lenByte & 0x7F;
        if (nbytes == 0 || nbytes > 4 || pos + nbytes > data.size())
            return false;
        for (int i = 0; i < nbytes; ++i)
            len = (len << 8) | static_cast<quint8>(data.at(pos++));
    }
    if (len < 0 || pos + len > data.size())
        return false;

    *content = data.mid(pos, len);
    pos += len;
    return true;
}

quint32 berUintOf(const QByteArray &content)
{
    quint32 v = 0;
    for (int i = 0; i < content.size(); ++i)
        v = (v << 8) | static_cast<quint8>(content.at(i));
    return v;
}

quint64 berUtcOf(const QByteArray &content)
{
    quint64 v = 0;
    for (int i = 0; i < content.size(); ++i)
        v = (v << 8) | static_cast<quint8>(content.at(i));
    return v;
}

// 解码 SEQUENCE OF Data（0xAB 的内容），按数据类型标签还原 QVariant
QVector<QVariant> decodeDataValues(const QByteArray &seqContent)
{
    QVector<QVariant> values;
    int pos = 0;
    while (pos < seqContent.size()) {
        quint8 tag = 0;
        QByteArray c;
        if (!readTlv(seqContent, pos, &tag, &c))
            break;
        switch (tag) {
        case 0x83:   // BOOLEAN
            values.append(!c.isEmpty() && c.at(0) != 0);
            break;
        case 0x84:   // BIT STRING（品质等，按字节数组保存）
            values.append(c);
            break;
        case 0x85:   // INTEGER
        case 0x86:   // Unsigned
            values.append(berUintOf(c));
            break;
        case 0x87: { // FLOAT（IEEE 754 单精度）
            float f = 0.0f;
            if (c.size() >= 4) {
                quint32 bits = berUintOf(c.left(4));
                std::memcpy(&f, &bits, 4);
            }
            values.append(double(f));
            break;
        }
        case 0x92: { // UTC 时间
            const quint64 ms = berUtcOf(c);
            values.append(QDateTime::fromMSecsSinceEpoch(qint64(ms)));
            break;
        }
        case 0x8B:   // VisibleString
            values.append(QString::fromUtf8(c));
            break;
        default:
            values.append(QVariant(c));
            break;
        }
    }
    return values;
}

} // namespace

QByteArray GooseCodec::berTag(quint8 tag, const QByteArray &content)
{
    return ::berTag(tag, content);
}

QByteArray GooseCodec::berUint(quint32 value)
{
    return ::berUint(value);
}

QByteArray GooseCodec::berUtc(quint64 ms)
{
    return ::berUtc(ms);
}

bool GooseCodec::readTlv(const QByteArray &data, int &pos, quint8 *tag, QByteArray *content)
{
    return ::readTlv(data, pos, tag, content);
}

quint32 GooseCodec::berUintOf(const QByteArray &content)
{
    return ::berUintOf(content);
}

quint64 GooseCodec::berUtcOf(const QByteArray &content)
{
    return ::berUtcOf(content);
}

QVector<QVariant> GooseCodec::decodeDataValues(const QByteArray &seqContent)
{
    return ::decodeDataValues(seqContent);
}

QByteArray GooseCodec::encodeDataValue(const QVariant &value)
{
    switch (static_cast<QMetaType::Type>(value.type())) {
    case QMetaType::Bool:
        return ::berTag(0x83, QByteArray(1, value.toBool() ? char(0xFF) : char(0)));
    case QMetaType::Double:
    case QMetaType::Float:
    case QMetaType::Int:
    case QMetaType::LongLong:
    case QMetaType::UInt:
    case QMetaType::ULongLong: {
        // FLOAT：IEEE 754 单精度（与参考实现一致）
        const float f = static_cast<float>(value.toDouble());
        quint32 bits = 0;
        std::memcpy(&bits, &f, 4);
        QByteArray b;
        for (int i = 3; i >= 0; --i)
            b.append(char((bits >> (8 * i)) & 0xFF));
        return ::berTag(0x87, b);
    }
    default:
        return ::berTag(0x83, QByteArray(1, char(0)));
    }
}

QByteArray GooseCodec::encodePdu(const GoosePdu &pdu)
{
    QByteArray body;
    body.append(::berTag(0x80, pdu.gocbRef.toUtf8()));                     // gocbRef
    body.append(::berTag(0x81, ::berUint(pdu.timeAllowedToLive)));         // timeAllowedToLive
    body.append(::berTag(0x82, pdu.datSet.toUtf8()));                      // datSet
    body.append(::berTag(0x83, pdu.goID.toUtf8()));                        // goID
    body.append(::berTag(0x84, ::berUtc(pdu.timestampMs)));                // t
    body.append(::berTag(0x85, ::berUint(pdu.stNum)));                     // stNum
    body.append(::berTag(0x86, ::berUint(pdu.sqNum)));                     // sqNum
    body.append(::berTag(0x87, QByteArray(1, pdu.test ? char(0xFF) : char(0)))); // test
    body.append(::berTag(0x88, ::berUint(pdu.confRev)));                   // confRev
    body.append(::berTag(0x89, QByteArray(1, pdu.ndsCom ? char(0xFF) : char(0)))); // ndsCom
    body.append(::berTag(0x8A, ::berUint(pdu.numDatSetEntries)));          // numDatSetEntries

    QByteArray seq;
    for (const QVariant &v : pdu.allData)
        seq.append(encodeDataValue(v));
    body.append(::berTag(0xAB, seq));   // allData

    return ::berTag(0x61, body);        // [APPLICATION 1] IMPLICIT IECGoosePdu
}

bool GooseCodec::decodePdu(const QByteArray &apdu, GoosePdu *out)
{
    if (!out)
        return false;

    int pos = 0;
    quint8 tag = 0;
    QByteArray body;
    if (!readTlv(apdu, pos, &tag, &body) || tag != 0x61)
        return false;

    int p = 0;
    while (p < body.size()) {
        quint8 t = 0;
        QByteArray c;
        if (!readTlv(body, p, &t, &c))
            return false;
        switch (t) {
        case 0x80: out->gocbRef = QString::fromUtf8(c); break;
        case 0x81: out->timeAllowedToLive = ::berUintOf(c); break;
        case 0x82: out->datSet = QString::fromUtf8(c); break;
        case 0x83: out->goID = QString::fromUtf8(c); break;
        case 0x84: out->timestampMs = ::berUtcOf(c); break;
        case 0x85: out->stNum = ::berUintOf(c); break;
        case 0x86: out->sqNum = ::berUintOf(c); break;
        case 0x87: out->test = !c.isEmpty() && c.at(0) != 0; break;
        case 0x88: out->confRev = ::berUintOf(c); break;
        case 0x89: out->ndsCom = !c.isEmpty() && c.at(0) != 0; break;
        case 0x8A: out->numDatSetEntries = ::berUintOf(c); break;
        case 0xAB: out->allData = ::decodeDataValues(c); break;
        default: break;   // 未知标签跳过
        }
    }
    return true;
}

QByteArray GooseCodec::parseMac(const QString &mac)
{
    QString m = mac.trimmed();
    m.replace('-', ':');
    QByteArray out;
    const QStringList parts = m.split(':');
    for (const QString &p : parts) {
        bool ok = false;
        const int v = p.trimmed().toInt(&ok, 16);
        if (ok && v >= 0 && v <= 255)
            out.append(char(v));
    }
    return out;
}

QString GooseCodec::formatMac(const QByteArray &mac)
{
    QStringList parts;
    const int n = qMin(mac.size(), 6);
    for (int i = 0; i < n; ++i)
        parts << QString("%1").arg(static_cast<quint8>(mac.at(i)), 2, 16, QLatin1Char('0')).toUpper();
    return parts.join(':');
}

quint16 GooseCodec::appIdToU16(const QString &hex)
{
    bool ok = false;
    const int v = hex.trimmed().toInt(&ok, 16);
    if (!ok || v < 0 || v > 0xFFFF)
        return 0;
    return static_cast<quint16>(v);
}

QByteArray GooseCodec::buildFrame(const QByteArray &apdu, quint16 appId,
                                  const QString &dstMac, const QString &srcMac,
                                  quint16 vlanId, quint8 vlanPriority)
{
    QByteArray f;
    f.append(parseMac(dstMac).leftJustified(6, char(0), true));
    f.append(parseMac(srcMac).leftJustified(6, char(0), true));

    if (vlanId > 0) {
        f.append(char(0x81));
        f.append(char(0x00));   // EtherType 802.1Q
        const quint16 tci = (quint16((vlanPriority & 0x07) << 13)) | (vlanId & 0x0FFF);
        f.append(char((tci >> 8) & 0xFF));
        f.append(char(tci & 0xFF));
    }

    f.append(char(0x88));
    f.append(char(0xB8));   // GOOSE EtherType

    f.append(char((appId >> 8) & 0xFF));
    f.append(char(appId & 0xFF));

    const quint16 len = static_cast<quint16>(apdu.size() + 4);   // APDU + 保留字段 4 字节
    f.append(char((len >> 8) & 0xFF));
    f.append(char(len & 0xFF));

    f.append(char(0));
    f.append(char(0));   // reserved1
    f.append(char(0));
    f.append(char(0));   // reserved2

    f.append(apdu);
    return f;
}

bool GooseCodec::parseFrame(const QByteArray &raw, quint16 *appId,
                            QString *dstMac, QString *srcMac, QByteArray *apdu)
{
    if (raw.size() < 14)
        return false;

    if (dstMac) *dstMac = formatMac(raw.left(6));
    if (srcMac) *srcMac = formatMac(raw.mid(6, 6));

    int pos = 12;
    quint16 etherType = (static_cast<quint8>(raw.at(pos)) << 8)
                      | static_cast<quint8>(raw.at(pos + 1));
    pos += 2;

    // 可选 VLAN 标签
    if (etherType == 0x8100) {
        pos += 2;   // TCI
        if (pos + 2 > raw.size())
            return false;
        etherType = (static_cast<quint8>(raw.at(pos)) << 8)
                  | static_cast<quint8>(raw.at(pos + 1));
        pos += 2;
    }

    if (etherType != 0x88B8)
        return false;
    if (pos + 2 > raw.size())
        return false;

    if (appId)
        *appId = (static_cast<quint8>(raw.at(pos)) << 8) | static_cast<quint8>(raw.at(pos + 1));
    pos += 2;

    pos += 6;   // 长度 + 保留字段

    if (pos > raw.size())
        return false;
    if (apdu)
        *apdu = raw.mid(pos);
    return true;
}
