#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace Simu61850FramePolicyDetail {

/// 只解析报文分类需要的 BER TLV 边界；异常或截断数据返回无效结果。
struct BerTlv {
    quint8 tag = 0;
    int contentOffset = 0;
    int contentLength = 0;
    bool valid = false;
};

inline BerTlv readBerTlv(const QByteArray &data, int offset)
{
    BerTlv tlv;
    if (offset < 0 || offset + 2 > data.size())
        return tlv;
    tlv.tag = static_cast<quint8>(data.at(offset++));
    const quint8 firstLength = static_cast<quint8>(data.at(offset++));
    if (firstLength <= 0x7f) {
        tlv.contentLength = firstLength;
    } else {
        const int lengthBytes = firstLength & 0x7f;
        if (lengthBytes < 1 || lengthBytes > 3 || offset + lengthBytes > data.size())
            return tlv;
        for (int i = 0; i < lengthBytes; ++i) {
            tlv.contentLength = (tlv.contentLength << 8)
                | static_cast<quint8>(data.at(offset++));
        }
    }
    if (tlv.contentLength < 0 || tlv.contentLength > data.size() - offset)
        return tlv;
    tlv.contentOffset = offset;
    tlv.valid = true;
    return tlv;
}

inline QByteArray extractMmsPdu(const QByteArray &raw)
{
    // 已关联会话中的 MMS PDU 位于 Presentation context 3 的 A0 包装内。
    const QByteArray context = QByteArray::fromHex("020103");
    const int contextOffset = raw.indexOf(context);
    if (contextOffset < 0)
        return {};
    const BerTlv presentation = readBerTlv(raw, contextOffset + context.size());
    if (!presentation.valid || presentation.tag != 0xa0 || presentation.contentLength == 0)
        return {};
    return raw.mid(presentation.contentOffset, presentation.contentLength);
}

} // namespace Simu61850FramePolicyDetail

/// 根据 MMS/OSI 报文内容返回界面功能分类；不完整报文安全归入“MMS通信”。
inline QString simu61850FrameFunction(const QByteArray &raw,
                                      bool generalInterrogationActive = false)
{
    using namespace Simu61850FramePolicyDetail;
    if (generalInterrogationActive || raw.contains("$GI"))
        return QStringLiteral("总召");
    if (raw.contains("$Oper") || raw.contains("$SBOw") || raw.contains("$Cancel"))
        return QStringLiteral("遥控/遥调");
    if (raw.contains("$RptEna") || raw.contains("$TrgOps")
        || raw.contains("$IntgPd") || raw.contains("$BufTm")) {
        return QStringLiteral("报告控制");
    }

    const QByteArray mms = extractMmsPdu(raw);
    const BerTlv pdu = readBerTlv(mms, 0);
    if (!pdu.valid) {
        // COTP CR/CC 及 Presentation context 1 属于关联建立阶段。
        const quint8 tpdu = raw.size() > 5
            ? static_cast<quint8>(raw.at(5)) & 0xf0 : 0;
        return tpdu == 0xe0 || tpdu == 0xd0
            || raw.contains(QByteArray::fromHex("020101"))
            ? QStringLiteral("关联") : QStringLiteral("MMS通信");
    }
    if (pdu.tag == 0xa3)
        return QStringLiteral("变位");
    if (pdu.tag == 0xa8 || pdu.tag == 0xa9)
        return QStringLiteral("关联");
    if (pdu.tag != 0xa0 && pdu.tag != 0xa1 && pdu.tag != 0xa2)
        return QStringLiteral("MMS通信");

    const BerTlv invoke = readBerTlv(mms, pdu.contentOffset);
    if (!invoke.valid)
        return QStringLiteral("MMS通信");
    const BerTlv service = readBerTlv(mms, invoke.contentOffset + invoke.contentLength);
    if (!service.valid)
        return QStringLiteral("MMS通信");
    switch (service.tag) {
    case 0xa1: return QStringLiteral("模型查询");
    case 0xa4: return QStringLiteral("数据读取");
    case 0xa5: return QStringLiteral("数据写入");
    case 0xa6: return QStringLiteral("模型查询");
    default: return QStringLiteral("MMS通信");
    }
}

inline QStringList simu61850FrameFunctionFilters()
{
    return {QStringLiteral("总召"), QStringLiteral("变位"),
            QStringLiteral("数据读取"), QStringLiteral("数据写入"),
            QStringLiteral("报告控制"), QStringLiteral("遥控/遥调"),
            QStringLiteral("模型查询"), QStringLiteral("关联"),
            QStringLiteral("MMS通信")};
}
