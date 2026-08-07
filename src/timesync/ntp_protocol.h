#ifndef NTP_PROTOCOL_H
#define NTP_PROTOCOL_H

#include <QByteArray>
#include <QtGlobal>

// ====================================================================
// NTP/SNTP 协议层（RFC 5905 / RFC 4330）
// 仅包含报文构造、解析与时差计算等纯逻辑，不依赖 Qt Widget，可独立测试。
// 业务约定：所有"Unix 毫秒"均指自 1970-01-01T00:00:00Z 起的毫秒数，
// 与 QDateTime::currentMSecsSinceEpoch() 保持一致。
// ====================================================================
namespace NtpProtocol {

/// NTP 客户端请求模式（Mode=3）
constexpr quint8 NTP_MODE_CLIENT = 3;
/// NTP 服务器应答模式（Mode=4）
constexpr quint8 NTP_MODE_SERVER = 4;
/// 本次使用的 NTP 协议版本（v4）
constexpr quint8 NTP_VERSION = 4;
/// 默认 NTP 端口
constexpr quint16 NTP_DEFAULT_PORT = 123;
/// NTP 时间戳零点(1900) 与 Unix 零点(1970) 之间的秒差
constexpr qint64 NTP_UNIX_OFFSET_SECS = 2208988800LL;

/// 64 位 NTP 时间戳：32 位整数秒（自 1900 年）+ 32 位秒内小数
struct NtpTimestamp {
    quint32 seconds = 0;   ///< 整数秒（自 1900-01-01，2036 年回绕）
    quint32 fraction = 0;  ///< 秒内小数部分

    /// 转换为 Unix 毫秒时间戳（处理 2036 年回绕）
    qint64 toMSecsSinceEpoch() const;
    /// 从 Unix 毫秒时间戳构造
    static NtpTimestamp fromMSecsSinceEpoch(qint64 msecs);
};

/// NTP 应答报文解析结果
struct NtpResponse {
    bool valid = false;   ///< 报文是否合法且为可用的服务器应答
    quint8 leap = 0;      ///< 闰秒指示（2 位）
    quint8 version = 0;   ///< 应答使用的 NTP 版本
    quint8 mode = 0;      ///< 应答模式（应为 4=服务器）
    quint8 stratum = 0;   ///< 时钟层数（1~15 有效，0=Kiss-of-Death，16+=未同步）
    NtpTimestamp originTime;    ///< T1 客户端发送时刻（服务端回显）
    NtpTimestamp recvTime;      ///< T2 服务端接收时刻
    NtpTimestamp transmitTime;  ///< T3 服务端发送时刻
};

/// 构造 NTP 客户端请求报文（48 字节），t1 为发送时刻（Unix 毫秒）
QByteArray buildRequest(qint64 t1MSecsSinceEpoch);

/// 解析服务端应答报文；报文合法时返回 true 并填充 out
bool parseResponse(const QByteArray &data, NtpResponse *out);

/// 计算时钟偏移（毫秒）：offset = ((T2-T1) + (T3-T4)) / 2，参数均为 Unix 毫秒
qint64 computeOffsetMs(qint64 t1Msecs, qint64 t2Msecs, qint64 t3Msecs, qint64 t4Msecs);

/// 计算往返延迟（毫秒）：delay = (T4-T1) - (T3-T2)，参数均为 Unix 毫秒
qint64 computeRttMs(qint64 t1Msecs, qint64 t2Msecs, qint64 t3Msecs, qint64 t4Msecs);

} // namespace NtpProtocol

#endif // NTP_PROTOCOL_H
