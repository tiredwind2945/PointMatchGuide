#include "iec103asdu.h"
#include "iec103defs.h"
#include "logging/logcategories.h"

#include <QDebug>
#include <cstring>

// ====================================================================
// 时标解码
// ====================================================================

Iec103Time24 Iec103AsduDecoder::decodeTime24(const QByteArray &data, int offset)
{
    Iec103Time24 t;
    if (offset < 0 || offset + 3 > data.size())
        return t;
    t.valid = true;

    const quint8 b0 = static_cast<quint8>(data.at(offset));
    const quint8 b1 = static_cast<quint8>(data.at(offset + 1));
    const quint8 b2 = static_cast<quint8>(data.at(offset + 2));

    // 16 位毫秒值内含秒：second*1000 + ms（与 lib60870 编码一致）
    const int raw = b0 | (b1 << 8);
    t.second = raw / 1000;
    t.millisecond = raw % 1000;
    t.minute = b2 & 0x3F;
    t.iv = (b2 & 0x80) != 0;
    t.su = (b2 & 0x40) != 0;
    return t;
}

Iec103Time56 Iec103AsduDecoder::decodeTime56(const QByteArray &data, int offset)
{
    Iec103Time56 t;
    if (offset < 0 || offset + 7 > data.size())
        return t;
    t.valid = true;

    const quint8 b0 = static_cast<quint8>(data.at(offset));
    const quint8 b1 = static_cast<quint8>(data.at(offset + 1));
    const quint8 b2 = static_cast<quint8>(data.at(offset + 2));
    const quint8 b3 = static_cast<quint8>(data.at(offset + 3));
    const quint8 b4 = static_cast<quint8>(data.at(offset + 4));
    const quint8 b5 = static_cast<quint8>(data.at(offset + 5));
    const quint8 b6 = static_cast<quint8>(data.at(offset + 6));

    const int raw = b0 | (b1 << 8);
    t.second = raw / 1000;
    t.millisecond = raw % 1000;
    t.minute = b2 & 0x3F;
    t.hour = b3 & 0x1F;
    t.dayOfWeek = b4 & 0x07;
    t.day = (b4 >> 3) & 0x1F;
    t.month = b5 & 0x0F;
    t.year = 2000 + (b6 & 0x7F);
    t.iv = (b2 & 0x80) != 0;
    return t;
}

// ====================================================================
// 时标 → QDateTime
// ====================================================================

QDateTime Iec103Time24::toDateTime() const
{
    if (!valid)
        return {};
    const QTime t(0, qBound(0, minute, 59), qBound(0, second, 59), qBound(0, millisecond, 999));
    return QDateTime(QDate::currentDate(), t);
}

QDateTime Iec103Time56::toDateTime() const
{
    if (!valid)
        return {};
    QDate date(qBound(2000, year, 2099), qBound(1, month, 12), qBound(1, day, 31));
    if (!date.isValid())
        date = QDate::currentDate();
    const QTime t(qBound(0, hour, 23), qBound(0, minute, 59),
                  qBound(0, second, 59), qBound(0, millisecond, 999));
    return QDateTime(date, t);
}

// ====================================================================
// ASDU 解码
// ====================================================================

int Iec103AsduDecoder::objectTypeFromTypeId(quint8 typeId)
{
    switch (typeId) {
    case TYP_TIME_TAGGED:  return Iec103ObjectType::Message;
    case TYP_TIME_SYNC:    return Iec103ObjectType::TimeSync;
    case TYP_MEASURED:     return Iec103ObjectType::Measured;
    case TYP_STATUS:       return Iec103ObjectType::Status;
    case TYP_EVENT:        return Iec103ObjectType::Event;
    case TYP_GENERIC_DATA: return Iec103ObjectType::GenericData;
    case TYP_GENERIC_CMD:  return Iec103ObjectType::GenericCmd;
    default:               return Iec103ObjectType::Unknown;
    }
}

/// 16 位小端有符号整数（归一化/标度化值）
static qint16 readInt16(const QByteArray &data, int offset)
{
    if (offset < 0 || offset + 2 > data.size())
        return 0;
    const quint8 lo = static_cast<quint8>(data.at(offset));
    const quint8 hi = static_cast<quint8>(data.at(offset + 1));
    return static_cast<qint16>(lo | (hi << 8));
}

/// 32 位小端无符号整数
static quint32 readUInt32(const QByteArray &data, int offset)
{
    if (offset < 0 || offset + 4 > data.size())
        return 0;
    quint32 v = 0;
    for (int i = 3; i >= 0; --i)
        v = (v << 8) | static_cast<quint8>(data.at(offset + i));
    return v;
}

/// 32 位小端 IEEE754 浮点
static float readFloat32(const QByteArray &data, int offset)
{
    if (offset < 0 || offset + 4 > data.size())
        return 0.0f;
    quint32 raw = readUInt32(data, offset);
    float v = 0.0f;
    memcpy(&v, &raw, sizeof(v));
    return v;
}

Iec103Asdu Iec103AsduDecoder::decode(const QByteArray &asduBytes)
{
    Iec103Asdu asdu;

    // ---- ASDU 头：TypeID VSQ COT CA（各 1 字节）----
    if (asduBytes.size() < 4) {
        asdu.error = QStringLiteral("ASDU 长度不足（%1 字节）").arg(asduBytes.size());
        return asdu;
    }

    asdu.header.typeId = static_cast<quint8>(asduBytes.at(0));
    asdu.header.vsq    = static_cast<quint8>(asduBytes.at(1));
    asdu.header.cot    = static_cast<quint8>(asduBytes.at(2));
    asdu.header.ca     = static_cast<quint8>(asduBytes.at(3));

    const int objectType = objectTypeFromTypeId(asdu.header.typeId);
    const int count = asdu.header.objectCount();
    const QByteArray body = asduBytes.mid(4);

    // 信息体总长 = FUN(1)+INF(1)+数据。FUN=0 时表示该对象无信息体（异常保护）
    int pos = 0;
    int decoded = 0;
    bool stopDecode = false;   // 未知类型/未知通用典型：无法推断对象长度，停止解析后续字节
    while (pos + 2 <= body.size() && decoded < count) {
        Iec103InfoObject obj;
        obj.fun = static_cast<quint8>(body.at(pos));
        obj.inf = static_cast<quint8>(body.at(pos + 1));
        obj.type = objectType;
        pos += 2;

        const int remaining = body.size() - pos;

        switch (asdu.header.typeId) {
        case TYP_TIME_TAGGED: {
            // 报文：FUN INF + CP24Time2a(3)。报文内容由 INF 序号表达，INF 即消息代码
            if (remaining < 3) {
                asdu.error = QStringLiteral("报文对象数据不足");
                return asdu;
            }
            const Iec103Time24 t = decodeTime24(body, pos);
            obj.value.type = Iec103ObjectType::Message;
            obj.value.text = QStringLiteral("报文 INF=%1").arg(obj.inf);
            obj.time = t.toDateTime();
            pos += 3;
            break;
        }
        case TYP_TIME_SYNC: {
            // 时间同步：FUN INF + CP24Time2a(3) 或 CP56Time2a(7)。
            // 注意：这里用"剩余字节 >=7 优先按 CP56 解析"的启发式，
            // 若厂商只发 CP24 且后续紧跟其他对象，可能被误读为 CP56，
            // 需按实际装置确认时标长度后再收紧此逻辑。
            if (remaining >= 7) {
                const Iec103Time56 t = decodeTime56(body, pos);
                obj.value.type = Iec103ObjectType::TimeSync;
                obj.value.text = QStringLiteral("时钟同步 %1").arg(t.toDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz"));
                obj.time = t.toDateTime();
                pos += 7;
            } else if (remaining >= 3) {
                const Iec103Time24 t = decodeTime24(body, pos);
                obj.value.type = Iec103ObjectType::TimeSync;
                obj.value.text = QStringLiteral("时钟同步 %1").arg(t.toDateTime().toString("HH:mm:ss.zzz"));
                obj.time = t.toDateTime();
                pos += 3;
            } else {
                asdu.error = QStringLiteral("时间同步对象数据不足");
                return asdu;
            }
            break;
        }
        case TYP_MEASURED: {
            // 测量值：FUN INF + 归一化值 NVA(2 字节有符号小端)
            if (remaining < 2) {
                asdu.error = QStringLiteral("测量值对象数据不足");
                return asdu;
            }
            obj.value.type = Iec103ObjectType::Measured;
            obj.value.number = readInt16(body, pos);
            obj.value.payload = body.mid(pos, 2);
            pos += 2;
            break;
        }
        case TYP_STATUS: {
            // 状态量：FUN INF + SPI(1)。bit0=状态，其余为品质/保留位
            if (remaining < 1) {
                asdu.error = QStringLiteral("状态量对象数据不足");
                return asdu;
            }
            const quint8 spi = static_cast<quint8>(body.at(pos));
            obj.value.type = Iec103ObjectType::Status;
            obj.value.boolean = (spi & 0x01) != 0;
            obj.value.payload = body.mid(pos, 1);
            pos += 1;
            break;
        }
        case TYP_EVENT: {
            // 事件：FUN INF + 值(1) + CP24Time2a(3)
            if (remaining < 4) {
                asdu.error = QStringLiteral("事件对象数据不足");
                return asdu;
            }
            const quint8 val = static_cast<quint8>(body.at(pos));
            obj.value.type = Iec103ObjectType::Event;
            obj.value.boolean = (val & 0x01) != 0;
            obj.value.number = val;
            const Iec103Time24 t = decodeTime24(body, pos + 1);
            obj.time = t.toDateTime();
            obj.value.payload = body.mid(pos, 4);
            pos += 4;
            break;
        }
        case TYP_GENERIC_DATA:
        case TYP_GENERIC_CMD: {
            // 通用分类：FUN INF + GIN(4) + 典型类型(1) + 数据
            if (remaining < 5) {
                asdu.error = QStringLiteral("通用分类对象数据不足");
                return asdu;
            }
            // Type 6=通用分类数据，Type 7=通用分类命令，需区分
            obj.value.type = (asdu.header.typeId == TYP_GENERIC_CMD)
                                 ? Iec103ObjectType::GenericCmd
                                 : Iec103ObjectType::GenericData;
            // GIN = 功能类型(2 小端) + 信息序号(2 小端)，构造 "FUN:INF" 文本便于展示；
            // 通用分类寻址基于 GIN，不修改对象的 FUN/INF 字段（点表匹配仅覆盖常规点）
            const quint16 ginFun = readUInt32(body, pos) & 0xFFFF;
            const quint16 ginInf = (readUInt32(body, pos) >> 16) & 0xFFFF;
            const quint8 typ = static_cast<quint8>(body.at(pos + 4));

            pos += 5;
            // 数据起始位置：payload 只截取本对象的数据字节，不含后续对象
            const int ginDataStart = pos;

            switch (typ) {
            case GEN_TYP_NVA:
            case GEN_TYP_SCALED:
                if (pos + 2 <= body.size()) {
                    obj.value.number = readInt16(body, pos);
                    pos += 2;
                }
                break;
            case GEN_TYP_FLOAT:
                if (pos + 4 <= body.size()) {
                    obj.value.number = readFloat32(body, pos);
                    pos += 4;
                }
                break;
            case GEN_TYP_INT32:
                if (pos + 4 <= body.size()) {
                    obj.value.number = static_cast<qint32>(readUInt32(body, pos));
                    pos += 4;
                }
                break;
            case GEN_TYP_UINT32:
                if (pos + 4 <= body.size()) {
                    obj.value.number = readUInt32(body, pos);
                    pos += 4;
                }
                break;
            case GEN_TYP_ASCII: {
                if (pos + 1 <= body.size()) {
                    const int len = qBound(0, static_cast<int>(static_cast<quint8>(body.at(pos))),
                                           body.size() - pos - 1);
                    obj.value.text = QString::fromLatin1(body.mid(pos + 1, len));
                    pos += 1 + len;
                }
                break;
            }
            case GEN_TYP_STATUS:
                if (pos + 1 <= body.size()) {
                    obj.value.boolean = (static_cast<quint8>(body.at(pos)) & 0x01) != 0;
                    obj.value.number = static_cast<quint8>(body.at(pos));
                    pos += 1;
                }
                break;
            default:
                // 未知典型类型：无法推断数据长度，保留原始字节并停止后续解析
                stopDecode = true;
                break;
            }

            // 已知典型类型：仅截取本对象数据；未知典型类型：保留剩余全部字节
            obj.value.payload = stopDecode ? body.mid(ginDataStart)
                                           : body.mid(ginDataStart, pos - ginDataStart);
            // ASCII 字符串类型已存 text；其余类型补 GIN 地址文本便于展示
            if (obj.value.text.isEmpty())
                obj.value.text = QStringLiteral("GIN %1.%2").arg(ginFun).arg(ginInf);
            break;
        }
        default:
            // 未识别 TypeID：无法推断对象长度，仅记录 FUN/INF 并停止后续解析，
            // 避免把数据字节按 FUN/INF 逐对拆成垃圾对象
            obj.value.type = Iec103ObjectType::Unknown;
            stopDecode = true;
            break;
        }

        asdu.objects.append(obj);
        ++decoded;

        // 未知类型停止解析后直接结束循环
        if (stopDecode)
            break;
    }

    if (decoded == 0 && asdu.header.typeId != 0) {
        asdu.error = QStringLiteral("未能解析出任何信息对象");
        return asdu;
    }

    asdu.valid = true;
    return asdu;
}
