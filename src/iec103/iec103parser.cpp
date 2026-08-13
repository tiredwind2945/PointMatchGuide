#include "iec103parser.h"
#include "iec103defs.h"
#include "logging/logcategories.h"

#include <QDebug>

Iec103Parser::Iec103Parser(QObject *parent)
    : QObject(parent)
    , m_ft12(this)
{
    // 链路层解析结果 → 本类处理（同线程直接连接，线程切换由调用方信号负责）
    connect(&m_ft12, &Iec103Ft12Parser::frameReceived,
            this, &Iec103Parser::handleFrame);
    connect(&m_ft12, &Iec103Ft12Parser::parseError,
            this, &Iec103Parser::parseError);
}

void Iec103Parser::setPointTable(const QVector<Iec103Point> &points)
{
    m_points.clear();
    for (const Iec103Point &p : points)
        m_points.addPoint(p);
}

void Iec103Parser::reset()
{
    m_ft12.reset();
}

void Iec103Parser::appendData(const QByteArray &data)
{
    m_ft12.appendData(data);
}

void Iec103Parser::feedFrame(const Iec103Frame &frame)
{
    handleFrame(frame);
}

void Iec103Parser::handleFrame(const Iec103Frame &frame)
{
    emit frameReceived(frame);

    // 固定帧不含 ASDU，直接忽略（链路确认类由主站/模拟器状态机处理）
    if (frame.fixed || frame.asdu.isEmpty())
        return;

    // 期望地址校验：地址域或公共地址与期望值不一致的帧丢弃
    if (m_expectedAddress > 0) {
        const bool addrMismatch = frame.address != m_expectedAddress;
        const bool caMismatch = frame.asdu.size() > 3
            && static_cast<quint8>(frame.asdu.at(3)) != m_expectedAddress;
        if (addrMismatch || caMismatch) {
            qCWarning(logCommPacket103) << "IEC103 地址不匹配，丢弃帧"
                                        << "期望=" << m_expectedAddress
                                        << "地址域=" << frame.address
                                        << "公共地址=" << (frame.asdu.size() > 3
                                                           ? QString::number(static_cast<quint8>(frame.asdu.at(3)))
                                                           : QStringLiteral("-"));
            return;
        }
    }

    handleAsdu(Iec103AsduDecoder::decode(frame.asdu));
}

void Iec103Parser::handleAsdu(const Iec103Asdu &asdu)
{
    if (!asdu.valid) {
        qCWarning(logCommPacket103) << "ASDU 解析失败：" << asdu.error;
        emit parseError(QStringLiteral("ASDU 解析失败：%1").arg(asdu.error));
        return;
    }

    emit asduParsed(asdu);

    for (const Iec103InfoObject &obj : asdu.objects) {
        emit objectParsed(obj);
        emit pointValueUpdated(toDevicePoint(obj));
    }
}

QString Iec103Parser::formatValue(const Iec103InfoObject &object, double scale)
{
    switch (object.value.type) {
    case Iec103ObjectType::Status:
    case Iec103ObjectType::Event:
        return object.value.boolean ? QStringLiteral("合")
                                    : QStringLiteral("分");
    case Iec103ObjectType::Measured:
        // 归一化值 × 点表倍率 = 工程值（如电流 1250×0.1 = 125A）
        return QString::number(object.value.number * scale, 'f', 3);
    case Iec103ObjectType::Message:
    case Iec103ObjectType::TimeSync:
        return object.value.text;
    case Iec103ObjectType::GenericData:
    case Iec103ObjectType::GenericCmd:
        // 文本型（ASCII/地址）直接展示，数值型显示数值
        if (!object.value.text.isEmpty())
            return object.value.text;
        return QString::number(object.value.number, 'g', 6);
    default:
        return object.value.text;
    }
}

DevicePoint Iec103Parser::toDevicePoint(const Iec103InfoObject &object)
{
    DevicePoint dp;
    dp.protocol = QStringLiteral("IEC103");
    dp.address = object.addressText();
    dp.time = object.time.isValid() ? object.time : QDateTime::currentDateTime();

    // 品质判定：
    //   - 带时标类型（事件/报文/对时）：时标无效 → BAD
    //   - 状态/事件值字节最高位为 1（无效标志）→ BAD
    //   - 测量值（NVA）无品质字节，恒 GOOD
    bool qualityBad = false;
    if (object.value.type == Iec103ObjectType::Event
        || object.value.type == Iec103ObjectType::Message
        || object.value.type == Iec103ObjectType::TimeSync) {
        qualityBad = !object.time.isValid();
    }
    if ((object.value.type == Iec103ObjectType::Status
         || object.value.type == Iec103ObjectType::Event)
        && !object.value.payload.isEmpty()
        && (static_cast<quint8>(object.value.payload.at(0)) & 0x80)) {
        qualityBad = true;
    }
    dp.quality = qualityBad ? QStringLiteral("BAD") : QStringLiteral("GOOD");

    // 点表匹配（FUN+INF 复合地址）
    double scale = 1.0;
    const Iec103Point *pt = m_points.find(object.fun, object.inf);
    if (pt) {
        scale = (pt->scale > 0) ? pt->scale : 1.0;
        dp.name = pt->name;
        dp.address = pt->addressText();
        dp.pointType = pt->type;
    } else {
        dp.name = object.value.text.isEmpty() ? object.addressText() : object.value.text;
        // 未匹配点表时按 ASDU 类型推断点类型
        switch (object.value.type) {
        case Iec103ObjectType::Measured: dp.pointType = PointType::YC; break;
        case Iec103ObjectType::Status:
        case Iec103ObjectType::Event:    dp.pointType = PointType::YX; break;
        default:                         dp.pointType = PointType::Unknown; break;
        }
        if (m_reportUnmatched)
            emit unmatchedObject(object);
    }

    dp.value = formatValue(object, scale);
    // 遥测点追加单位
    if (pt && dp.pointType == PointType::YC && !pt->unit.isEmpty() && !dp.value.isEmpty())
        dp.value += QStringLiteral(" %1").arg(pt->unit);

    return dp;
}
