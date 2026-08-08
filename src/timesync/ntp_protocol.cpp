#include "ntp_protocol.h"

// qendian.h 内部使用 std::numeric_limits，但未自行包含 <limits>，需在使用前包含
#include <limits>
#include <QtEndian>

namespace NtpProtocol {

namespace {
// 32 位 NTP 整数秒(自1900) 转 Unix 秒(自1970)。
// 2036 年 2 月 7 日 NTP 秒回绕：数值 < 1900 基准偏移时视为已回绕，需补 2^32。
qint64 ntpSecondsToUnix(qint64 secs)
{
    if (secs < NTP_UNIX_OFFSET_SECS)
        secs += (1LL << 32);
    return secs - NTP_UNIX_OFFSET_SECS;
}
} // namespace

qint64 NtpTimestamp::toMSecsSinceEpoch() const
{
    const qint64 unixSecs = ntpSecondsToUnix(seconds);
    // 秒内小数(32 位) -> 毫秒：取 (fraction * 1000) >> 32
    const qint64 msecs = (static_cast<qint64>(fraction) * 1000) >> 32;
    return unixSecs * 1000 + msecs;
}

NtpTimestamp NtpTimestamp::fromMSecsSinceEpoch(qint64 msecs)
{
    NtpTimestamp ts;
    // 先除后余，保证负毫秒也正确
    qint64 secs = msecs / 1000 + NTP_UNIX_OFFSET_SECS;
    qint64 msecPart = msecs % 1000;
    if (msecPart < 0) {
        secs -= 1;
        msecPart += 1000;
    }
    ts.seconds = static_cast<quint32>(secs);
    // 毫秒 -> 秒内小数：放大到 32 位定点
    ts.fraction = static_cast<quint32>((msecPart * 0x100000000LL) / 1000);
    return ts;
}

QByteArray buildRequest(qint64 t1MSecsSinceEpoch)
{
    // 标准 NTP 报文头固定 48 字节
    QByteArray buf(48, '\0');
    // 首字节：LI(0) | VN(4) | Mode(3)
    buf[0] = static_cast<char>((NTP_VERSION << 3) | NTP_MODE_CLIENT);
    // 发送时刻填入 Transmit Timestamp（偏移 40），服务端会原样回显到 Origin
    const NtpTimestamp t1 = NtpTimestamp::fromMSecsSinceEpoch(t1MSecsSinceEpoch);
    // QByteArray::operator[] 返回 QByteRef（右值），不能对其取地址；改用 data() 指针
    qToBigEndian(t1.seconds, buf.data() + 40);
    qToBigEndian(t1.fraction, buf.data() + 44);
    return buf;
}

bool parseResponse(const QByteArray &data, NtpResponse *out)
{
    if (out == nullptr || data.size() < 48)
        return false;

    const auto *raw = reinterpret_cast<const uchar *>(data.constData());
    const quint8 liVnMode = raw[0];
    const quint8 mode     = liVnMode & 0x07;
    const quint8 version  = (liVnMode >> 3) & 0x07;
    const quint8 stratum  = raw[1];

    // 仅接受服务器应答；层数 1~15 表示已同步（0=Kiss-of-Death，16+=未同步）
    if (mode != NTP_MODE_SERVER || version < 3 || stratum == 0 || stratum >= 16)
        return false;

    out->valid   = true;
    out->leap    = (liVnMode >> 6) & 0x03;
    out->version = version;
    out->mode    = mode;
    out->stratum = stratum;

    // T1(偏移24) / T2(偏移32) / T3(偏移40)，均按网络字节序（大端）
    auto readTs = [&](int off, NtpTimestamp *ts) {
        ts->seconds  = qFromBigEndian<quint32>(raw + off);
        ts->fraction = qFromBigEndian<quint32>(raw + off + 4);
    };
    readTs(24, &out->originTime);
    readTs(32, &out->recvTime);
    readTs(40, &out->transmitTime);
    return true;
}

qint64 computeOffsetMs(qint64 t1Msecs, qint64 t2Msecs, qint64 t3Msecs, qint64 t4Msecs)
{
    // RFC 5905: offset = ((T2-T1) + (T3-T4)) / 2
    return ((t2Msecs - t1Msecs) + (t3Msecs - t4Msecs)) / 2;
}

qint64 computeRttMs(qint64 t1Msecs, qint64 t2Msecs, qint64 t3Msecs, qint64 t4Msecs)
{
    // RFC 5905: delay = (T4-T1) - (T3-T2)
    return (t4Msecs - t1Msecs) - (t3Msecs - t2Msecs);
}

} // namespace NtpProtocol
