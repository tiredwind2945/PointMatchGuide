// NTP/SNTP 协议层单元测试（控制台程序，不依赖 GUI，无需网络）
// 覆盖：
//   1. 客户端请求报文构造（48 字节、VN=4、Mode=3、发送时刻写入 Transmit）
//   2. 服务器应答解析（模式/层数校验、T1/T2/T3 时间戳回读）
//   3. 时钟偏移与往返延迟计算公式
//   4. 1900/1970 纪元转换与 2036 年回绕
//   5. 非法应答拒绝（短报文 / 非服务器模式 / 未同步层数）
#include <limits>   // qendian.h 内部使用 std::numeric_limits，需在使用前包含
#include <QtCore/QByteArray>
#include <QtCore/QtEndian>
#include <QtCore/QtGlobal>

#include "timesync/ntp_protocol.h"

#include <cstdio>

static int g_failures = 0;

#define CHECK(cond, msg)                                                             \
    do {                                                                             \
        if (cond) std::printf("OK:   %s\n", msg);                                    \
        else { std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
               ++g_failures; }                                                       \
    } while (0)

// 把时间戳写入报文指定偏移（大端），用于构造测试应答
static void setTs(QByteArray &buf, int off, const NtpProtocol::NtpTimestamp &ts)
{
    // QByteArray::operator[] 返回 QByteRef（右值），不能对其取地址；改用 data() 指针
    qToBigEndian(ts.seconds, buf.data() + off);
    qToBigEndian(ts.fraction, buf.data() + off + 4);
}

// 依据客户端请求构造一条合法服务器应答
static QByteArray makeResponse(const QByteArray &request,
                               qint64 t2Msecs, qint64 t3Msecs, quint8 stratum)
{
    QByteArray resp = request;
    // LI=0 | VN=4 | Mode=4（服务器）
    resp[0] = static_cast<char>((NtpProtocol::NTP_VERSION << 3)
                                | NtpProtocol::NTP_MODE_SERVER);
    resp[1] = static_cast<char>(stratum);
    // Origin(24) 回显 T1（复制请求的 Transmit），Recv(32)=T2，Transmit(40)=T3
    resp.replace(24, 8, request.mid(40, 8));
    setTs(resp, 32, NtpProtocol::NtpTimestamp::fromMSecsSinceEpoch(t2Msecs));
    setTs(resp, 40, NtpProtocol::NtpTimestamp::fromMSecsSinceEpoch(t3Msecs));
    return resp;
}

int main()
{
    const qint64 t1 = 1780910160000LL;  // 统一作为请求发送时刻
    const qint64 t2 = t1 + 20;          // 服务端接收
    const qint64 t3 = t1 + 35;          // 服务端发送
    const qint64 t4 = t1 + 50;          // 客户端接收

    // ---- 1. 请求报文构造 ----
    const QByteArray req = NtpProtocol::buildRequest(t1);
    CHECK(req.size() == 48, "请求报文为 48 字节");
    const quint8 liVnMode = static_cast<quint8>(req[0]);
    CHECK(((liVnMode >> 3) & 0x07) == NtpProtocol::NTP_VERSION, "请求使用 NTP v4");
    CHECK((liVnMode & 0x07) == NtpProtocol::NTP_MODE_CLIENT, "请求模式为客户端(3)");
    CHECK(req[1] == '\0', "请求 stratum 为 0");
    const quint32 reqSecs = qFromBigEndian<quint32>(req.constData() + 40);
    const quint32 reqFrac = qFromBigEndian<quint32>(req.constData() + 44);
    CHECK(reqSecs == NtpProtocol::NtpTimestamp::fromMSecsSinceEpoch(t1).seconds,
          "请求 Transmit 秒写入正确");
    CHECK(reqFrac == NtpProtocol::NtpTimestamp::fromMSecsSinceEpoch(t1).fraction,
          "请求 Transmit 小数写入正确");

    // ---- 2. 应答解析 ----
    const QByteArray resp = makeResponse(req, t2, t3, 2);
    NtpProtocol::NtpResponse r;
    CHECK(NtpProtocol::parseResponse(resp, &r), "合法应答解析成功");
    CHECK(r.valid && r.version == NtpProtocol::NTP_VERSION, "应答版本为 v4");
    CHECK(r.mode == NtpProtocol::NTP_MODE_SERVER, "应答模式为服务器(4)");
    CHECK(r.stratum == 2, "应答层数为 2");
    CHECK(r.originTime.toMSecsSinceEpoch() == t1, "Origin 回显 T1");
    CHECK(r.recvTime.toMSecsSinceEpoch() == t2, "Recv 为 T2");
    CHECK(r.transmitTime.toMSecsSinceEpoch() == t3, "Transmit 为 T3");

    // ---- 3. 偏移与延迟 ----
    // offset = ((T2-T1)+(T3-T4))/2 = ((20)+(35-50))/2 = (20-15)/2 = 2（整除向零）
    CHECK(NtpProtocol::computeOffsetMs(t1, t2, t3, t4) == 2, "时差公式正确");
    // delay = (T4-T1)-(T3-T2) = 50 - 15 = 35
    CHECK(NtpProtocol::computeRttMs(t1, t2, t3, t4) == 35, "往返延迟公式正确");
    // 用解析结果整体复核：解析出的 T2/T3 与采样 t1/t4 计算出的偏移
    const qint64 offset = NtpProtocol::computeOffsetMs(
        t1, r.recvTime.toMSecsSinceEpoch(), r.transmitTime.toMSecsSinceEpoch(), t4);
    CHECK(offset == 2, "解析结果参与时差计算一致");

    // ---- 4. 纪元转换与回绕 ----
    const qint64 epoch = 1700000000000LL;   // 2023-11-14
    CHECK(NtpProtocol::NtpTimestamp::fromMSecsSinceEpoch(epoch).toMSecsSinceEpoch() == epoch,
          "毫秒时间戳往返一致");
    CHECK(NtpProtocol::NtpTimestamp::fromMSecsSinceEpoch(0).toMSecsSinceEpoch() == 0,
          "Unix 零点往返一致");
    // 2036 年回绕：秒数小于 1900 偏移视为已回绕，需补 2^32
    NtpProtocol::NtpTimestamp wrapped;
    wrapped.seconds = 100000;   // 2000 年后该值只会来自 2036+ 回绕
    const qint64 wrappedUnix = (100000LL + (1LL << 32) - NtpProtocol::NTP_UNIX_OFFSET_SECS) * 1000;
    CHECK(wrapped.toMSecsSinceEpoch() == wrappedUnix, "2036 回绕时间戳换算正确");

    // ---- 5. 非法应答拒绝 ----
    CHECK(!NtpProtocol::parseResponse(QByteArray(), &r), "空报文被拒绝");
    CHECK(!NtpProtocol::parseResponse(QByteArray(47, '\0'), &r), "短报文被拒绝");
    QByteArray badMode = resp;
    badMode[0] = static_cast<char>((NtpProtocol::NTP_VERSION << 3)
                                   | NtpProtocol::NTP_MODE_CLIENT);
    CHECK(!NtpProtocol::parseResponse(badMode, &r), "客户端模式报文被拒绝");
    QByteArray badKiss = resp;
    badKiss[1] = static_cast<char>(0);
    CHECK(!NtpProtocol::parseResponse(badKiss, &r), "Kiss-of-Death(层0)被拒绝");
    QByteArray badUnsync = resp;
    badUnsync[1] = static_cast<char>(16);
    CHECK(!NtpProtocol::parseResponse(badUnsync, &r), "未同步(层16)被拒绝");

    std::printf("\n%s\n", g_failures == 0 ? "ALL PASS" : "HAS FAILURES");
    return g_failures == 0 ? 0 : 1;
}
