#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

// ====================================================================
// IEC 60870-5-103 ASDU 解析（ASDU 结构 + 信息对象解码）
//
// ASDU 结构（与 101/104 不同：COT 与公共地址均为 1 字节）：
//   TypeID | VSQ | COT | 公共地址(CA) | 信息体
//
// 信息体（信息对象）：
//   FUN(1) INF(1) [数据...]
//   测量值(Type3)：FUN INF + 归一化值 NVA(2)
//   状态量(Type4)：FUN INF + 单点 SPI(1)
//   事件  (Type5)：FUN INF + 值(1) + CP24Time2a(3)
//   报文  (Type1)：FUN INF + CP24Time2a(3)
//   对时  (Type2)：FUN INF + CP24Time2a(3) 或 CP56Time2a(7)
//   通用分类(Type6/7)：FUN INF + GIN(4) + 典型类型(1) + 数据
// ====================================================================

/// CP24Time2a 三字节时标（毫秒含秒，与 lib60870 编码一致）
struct Iec103Time24
{
    bool valid = false;        ///< 时标是否有效（字节数足够）
    int millisecond = 0;       ///< 毫秒（0-999）
    int second = 0;            ///< 秒（0-59）
    int minute = 0;            ///< 分（0-59）
    bool iv = false;           ///< 无效位（bit7）
    bool su = false;           ///< 夏令时位（bit6）

    /// 转换为 QDateTime（仅时分秒有效，日期取今天）
    QDateTime toDateTime() const;
};

/// CP56Time2a 七字节时标（完整日期时间，编码与 104 模块一致）
struct Iec103Time56
{
    bool valid = false;
    int millisecond = 0;
    int second = 0;
    int minute = 0;
    int hour = 0;
    int day = 0;
    int dayOfWeek = 0;
    int month = 0;
    int year = 0;            ///< 完整年份（如 2025）
    bool iv = false;         ///< 无效位

    QDateTime toDateTime() const;
};

/// 信息对象值（多态数据载体）
struct Iec103ObjectValue
{
    int type = 0;            ///< 取值见 Iec103ObjectType（报文/测量/状态/事件/通用数据）
    double number = 0.0;     ///< 数值（测量值/通用分类定值）
    bool boolean = false;    ///< 状态量（SPI）
    QString text;            ///< 文本（报文/通用分类字符串）
    QByteArray payload;      ///< 原始数据（未识别或通用分类原始字节）
};

/// 信息对象（FUN+INF 寻址）
struct Iec103InfoObject
{
    quint8 fun = 0;          ///< 功能类型
    quint8 inf = 0;          ///< 信息序号
    int type = 0;            ///< 所属 ASDU 类型（1-7，见 TYP_* 常量）
    Iec103ObjectValue value; ///< 解码后的值
    QDateTime time;          ///< 时标（带时标的类型才有效）

    /// FUN+INF 复合地址（点表匹配键）
    quint16 funInfKey() const
    {
        return static_cast<quint16>((static_cast<quint16>(fun) << 8) | inf);
    }

    /// 地址字符串 "FUN:INF"
    QString addressText() const
    {
        return QStringLiteral("%1:%2").arg(fun).arg(inf);
    }
};

/// ASDU 头
struct Iec103AsduHeader
{
    quint8 typeId = 0;       ///< 类型标识（TYP_*）
    quint8 vsq = 0;          ///< 可变结构限定词
    quint8 cot = 0;          ///< 传送原因（COT_*）
    quint8 ca = 0;           ///< 公共地址（从站地址）

    /// 信息体个数（VSQ 低 7 位）
    int objectCount() const { return vsq & 0x7F; }
    /// 是否连续寻址（VSQ bit7；103 通用分类不使用连续寻址）
    bool sequential() const { return (vsq & 0x80) != 0; }
};

/// 完整 ASDU 解析结果
struct Iec103Asdu
{
    Iec103AsduHeader header;
    QVector<Iec103InfoObject> objects;
    bool valid = false;      ///< 解析成功
    QString error;           ///< 解析失败原因
};

/// ASDU 解码器（纯静态工具，无状态，可并发/测试）
class Iec103AsduDecoder
{
public:
    /// 解码一条 ASDU 字节（不含链路层头尾与校验码）
    static Iec103Asdu decode(const QByteArray &asduBytes);

    /// 解码 CP24Time2a（3 字节）
    static Iec103Time24 decodeTime24(const QByteArray &data, int offset);
    /// 解码 CP56Time2a（7 字节）
    static Iec103Time56 decodeTime56(const QByteArray &data, int offset);

    /// 把 ASDU 类型标识转换为 103 内部对象类型（Iec103ObjectType）
    static int objectTypeFromTypeId(quint8 typeId);
};
