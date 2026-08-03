#pragma once

#include <QByteArray>
#include <QString>
#include <QVariant>
#include "goose_types.h"

/// GOOSE 协议编解码（IEC 61850-8-1，纯 Qt，可独立测试）
///
/// 报文结构：
///   APDU = [APPLICATION 1](0x61) IMPLICIT IECGoosePdu
///   IECGoosePdu 各字段使用 0x80..0xAB 显式上下文标签（VisibleString/INTEGER/BOOLEAN/UtcTime/SEQUENCE OF）
/// 以太网帧：
///   [目标MAC 6][源MAC 6][可选 VLAN 0x8100+TCI 4][0x88B8 2][APPID 2][长度 2][保留 4][APDU]
///
/// 时间戳 t 采用 8 字节大端毫秒值（1970 纪元，与参考实现 libiec61850 一致）。
class GooseCodec
{
public:
    GooseCodec() = delete;

    /// 编码完整 GOOSE APDU（含 0x61 包裹）
    static QByteArray encodePdu(const GoosePdu &pdu);

    /// 解码 GOOSE APDU；失败返回 false
    static bool decodePdu(const QByteArray &apdu, GoosePdu *out);

    /// 编码单个数据集 Data 值（bool → 0x83，数值 → 0x87 FLOAT）
    static QByteArray encodeDataValue(const QVariant &value);

    /// 构建完整以太网帧
    static QByteArray buildFrame(const QByteArray &apdu, quint16 appId,
                                 const QString &dstMac, const QString &srcMac,
                                 quint16 vlanId = 0, quint8 vlanPriority = 0);

    /// 解析以太网帧（VLAN 可选）；非 GOOSE 帧返回 false
    static bool parseFrame(const QByteArray &raw, quint16 *appId,
                           QString *dstMac, QString *srcMac, QByteArray *apdu);

    /// MAC 字符串 → 6 字节（兼容 "01-0C-CD-01-00-01" / "01:0c:cd:01:00:01"）
    static QByteArray parseMac(const QString &mac);

    /// 6 字节 → MAC 字符串（大写冒号分隔）
    static QString formatMac(const QByteArray &mac);

    /// 十六进制字符串 → uint16（如 "0001"）；非法返回 0
    static quint16 appIdToU16(const QString &hex);

private:
    // BER TLV 编码/解码（静态工具）
    static QByteArray berTag(quint8 tag, const QByteArray &content);
    static QByteArray berUint(quint32 value);
    static QByteArray berUtc(quint64 ms);
    static bool readTlv(const QByteArray &data, int &pos, quint8 *tag, QByteArray *content);
    static quint32 berUintOf(const QByteArray &content);
    static quint64 berUtcOf(const QByteArray &content);
    static QVector<QVariant> decodeDataValues(const QByteArray &seqContent);
};
