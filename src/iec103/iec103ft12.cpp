#include "iec103ft12.h"
#include "iec103defs.h"
#include "logging/logcategories.h"

#include <QDebug>

Iec103Ft12Parser::Iec103Ft12Parser(QObject *parent)
    : QObject(parent)
{
}

void Iec103Ft12Parser::reset()
{
    m_buffer.clear();
}

void Iec103Ft12Parser::appendData(const QByteArray &data)
{
    if (data.isEmpty())
        return;
    m_buffer.append(data);

    // 循环拆帧：每次尝试从头部解析一帧，直至缓冲不足或出现非法起始符
    while (!m_buffer.isEmpty()) {
        // 丢弃头部噪声字节（既非 0x10 也非 0x68 的字节，逐个重同步）
        const quint8 first = static_cast<quint8>(m_buffer.at(0));
        if (first != FRAME_START_FIXED && first != FRAME_START_VARIABLE) {
            dropFirst(m_buffer, QStringLiteral("非法起始符 0x%1").arg(first, 2, 16, QLatin1Char('0')));
            continue;
        }

        const int consumed = tryParseOne(m_buffer);
        if (consumed == 0)
            break;   // 数据不足，等待更多字节
        // consumed > 0：成功解析并消费一帧；consumed < 0：整帧校验失败，丢弃 |consumed| 字节重同步
        m_buffer.remove(0, qAbs(consumed));
    }
}

int Iec103Ft12Parser::tryParseOne(QByteArray &buffer)
{
    // ---- 固定帧：10 C A CS 16 ----
    if (static_cast<quint8>(buffer.at(0)) == FRAME_START_FIXED) {
        constexpr int kFixedLen = 5;
        if (buffer.size() < kFixedLen)
            return 0;   // 半包，等待更多数据

        Iec103Frame frame;
        frame.fixed = true;
        frame.control = static_cast<quint8>(buffer.at(1));
        frame.address = static_cast<quint8>(buffer.at(2));

        const quint8 cs = static_cast<quint8>(buffer.at(3));
        const quint8 end = static_cast<quint8>(buffer.at(4));
        if (end != FRAME_END) {
            failFrame(QStringLiteral("固定帧结束符非法 0x%1").arg(end, 2, 16, QLatin1Char('0')));
            return -kFixedLen;   // 整帧校验失败：丢弃整帧重同步
        }
        if (cs != fixedChecksum(frame.control, frame.address)) {
            failFrame(QStringLiteral("固定帧校验失败"));
            return -kFixedLen;
        }

        emit frameReceived(frame);
        return kFixedLen;
    }

    // ---- 可变帧：68 L L 68 C A ASDU CS 16 ----
    if (buffer.size() < 3)
        return 0;   // 至少需要 68 L L 才能判断长度

    const quint8 len1 = static_cast<quint8>(buffer.at(1));
    const quint8 len2 = static_cast<quint8>(buffer.at(2));
    if (len1 != len2) {
        failFrame(QStringLiteral("可变帧双长度不一致 %1/%2").arg(len1).arg(len2));
        return -3;   // 帧头 68 L L 非法：丢弃这 3 字节
    }
    // 长度上限：最大 ASDU 251 字节（len=253），超过即非法帧
    if (len1 > 253) {
        failFrame(QStringLiteral("可变帧长度非法 %1").arg(len1));
        return -3;
    }
    // 长度下限：len 至少包含控制域+地址域（len>=2），len<2 即非法帧
    if (len1 < 2) {
        failFrame(QStringLiteral("可变帧长度非法 %1").arg(len1));
        return -3;
    }

    // 总帧长 = 1(起始) + 1 + 1(双长度) + 1(第二个 68) + 1(控制) + 1(地址)
    //        + (len-2)(ASDU) + 1(校验) + 1(结束) = len + 6
    const int totalLen = len1 + 6;
    if (buffer.size() < totalLen)
        return 0;   // 半包，等待更多数据

    // 校验第二个起始符
    if (static_cast<quint8>(buffer.at(3)) != FRAME_START_VARIABLE) {
        failFrame(QStringLiteral("可变帧缺少第二个 0x68"));
        return -totalLen;
    }

    Iec103Frame frame;
    frame.fixed = false;
    frame.control = static_cast<quint8>(buffer.at(4));
    frame.address = static_cast<quint8>(buffer.at(5));
    // len 已扣除控制域+地址域，故 ASDU 长度为 len-2
    frame.asdu = buffer.mid(6, len1 - 2);

    const quint8 cs = static_cast<quint8>(buffer.at(totalLen - 2));
    const quint8 end = static_cast<quint8>(buffer.at(totalLen - 1));
    if (end != FRAME_END) {
        failFrame(QStringLiteral("可变帧结束符非法 0x%1").arg(end, 2, 16, QLatin1Char('0')));
        return -totalLen;
    }
    if (cs != variableChecksum(frame.control, frame.address, frame.asdu)) {
        failFrame(QStringLiteral("可变帧校验失败"));
        return -totalLen;
    }

    emit frameReceived(frame);
    return totalLen;
}

/// 报告一次整帧校验失败（供 tryParseOne 在丢弃整帧前调用）
void Iec103Ft12Parser::failFrame(const QString &reason)
{
    qCDebug(logCommPacket103) << "FT1.2 整帧校验失败：" << reason;
    emit parseError(reason);
}

void Iec103Ft12Parser::dropFirst(QByteArray &buffer, const QString &reason)
{
    qCDebug(logCommPacket103) << "FT1.2 重同步：" << reason;
    emit parseError(reason);
    buffer.remove(0, 1);
}

// ====================================================================
// 帧构造与校验
// ====================================================================

quint8 Iec103Ft12Parser::fixedChecksum(quint8 control, quint8 address)
{
    return static_cast<quint8>((control + address) & 0xFF);
}

quint8 Iec103Ft12Parser::variableChecksum(quint8 control, quint8 address,
                                          const QByteArray &asdu)
{
    quint32 sum = control + address;
    for (const char ch : asdu)
        sum += static_cast<quint8>(ch);
    return static_cast<quint8>(sum & 0xFF);
}

QByteArray Iec103Ft12Parser::buildFixedFrame(quint8 control, quint8 address)
{
    QByteArray frame;
    frame.append(static_cast<char>(FRAME_START_FIXED));
    frame.append(static_cast<char>(control));
    frame.append(static_cast<char>(address));
    frame.append(static_cast<char>(fixedChecksum(control, address)));
    frame.append(static_cast<char>(FRAME_END));
    return frame;
}

QByteArray Iec103Ft12Parser::buildVariableFrame(quint8 control, quint8 address,
                                                const QByteArray &asdu)
{
    // 长度上限：ASDU 最多 251 字节（len<=253），超长拒绝组帧并告警，
    // 避免静默截断导致数据无声丢失
    if (asdu.size() > 251) {
        qCWarning(logCommPacket103) << "FT1.2 可变帧 ASDU 超长，拒绝组帧:" << asdu.size();
        return {};
    }
    // 长度 = 控制域(1) + 地址域(1) + ASDU
    const quint8 len = static_cast<quint8>(asdu.size() + 2);

    QByteArray frame;
    frame.append(static_cast<char>(FRAME_START_VARIABLE));
    frame.append(static_cast<char>(len));
    frame.append(static_cast<char>(len));
    frame.append(static_cast<char>(FRAME_START_VARIABLE));
    frame.append(static_cast<char>(control));
    frame.append(static_cast<char>(address));
    frame.append(asdu);
    frame.append(static_cast<char>(variableChecksum(control, address, asdu)));
    frame.append(static_cast<char>(FRAME_END));
    return frame;
}

bool Iec103Ft12Parser::frameValid(const Iec103Frame &frame)
{
    // 校验码在接收解析时已强制校验通过；此处仅复核边界约束，
    // 供模拟器/主站在组帧发送前做一次快速自检。
    if (frame.fixed)
        return true;
    // 可变帧：ASDU 长度不得超过 251（len≤253）
    return frame.asdu.size() <= 251;
}
