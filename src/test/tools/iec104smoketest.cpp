// IEC 104 客户端冒烟测试（控制台程序，不依赖 GUI）
// 底层为 lib60870 主站（threadless + 工作线程轮询），TCP/APCI 序列号由库维护，
// 因此测试服务器必须按 IEC 60870-5-104 语义管理收发序号：
//   服务端 I 帧 N(S) 从 0 起递增；N(R)=已收到的客户端 I 帧数（库用其确认 k 缓冲）。
// 覆盖 6 类真实缺陷 + 命令状态机的回归验证：
//   1. TI 表（30/3/12/13/34/35/36）解析
//   2. 遥控/遥调激活确认 COT P/N 位（否定不再当成功）
//   3. 公共地址（ASDU）校验
//   4. 遥调（C_SE_NC_1）确认信号
//   5. 发送侧 24 位 IOA 编码
//   6. M_ME_NA_1（TI=9）无品质字节解析
//   7. 命令状态机：单飞/繁忙拒绝/确认超时/串联选择→执行
//   8. SCO/SEP 编码格式可配置（国标 bit0 / 南网 bit7）
//   9. 品质字节透传（QDS IV=bit7=0x80，供模型/PtmVerifier 判 BAD 使用）
//  10. 多对象遥信省略 QDS 不丢点（SQ=0/SQ=1）；标准 TI=30 无 QDS；TI=2 短时标 CP24Time2a
//  11. 确认帧回读 IOA 严格匹配（回读 IOA=0 不误完成在途命令）
//  12. TI=13 标准无 QDS（4 字节）单/多对象解析；重复链路复位防重入与自动恢复
//  13. 撤销抢占：命令在途时 sendRemoteCancel 撤销并等 DEACT_CON
//  14. Iec104Server 回环：总召应答（点值+ACT_TERM）、自发上送、遥控/遥调确认
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QPair>
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QStringList>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include "integration/powercomm/communicationfacades.h"

// 冒烟服务器只需要线上的类型标识值，不包含 PowerCommCore 私有协议头。
namespace {
constexpr quint8 M_SP_NA_1 = 1;
constexpr quint8 M_SP_TA_1 = 2;
constexpr quint8 M_DP_NA_1 = 3;
constexpr quint8 M_ME_NA_1 = 9;
constexpr quint8 M_ME_NB_1 = 11;
constexpr quint8 M_ME_NC_1 = 13;
constexpr quint8 M_ME_ND_1 = 21;
constexpr quint8 M_SP_TB_1 = 30;
constexpr quint8 M_ME_TD_1 = 34;
constexpr quint8 M_ME_TF_1 = 36;
constexpr quint8 C_SC_NA_1 = 45;
constexpr quint8 C_SE_NC_1 = 50;
constexpr quint8 C_CS_NA_1 = 103;
constexpr quint8 PMG_M_ME_ND_1 = 12;
constexpr quint8 COT_SPONT = 3;
constexpr quint8 COT_ACT_CON = 7;
constexpr quint8 COT_DEACT_CON = 9;
} // namespace
#include "projectdata/pointtypes.h"
#include "pointmatch/common/core/ptmverifier.h"

#include <cmath>
#include <cstdio>
#include <functional>

static int g_failures = 0;

#define CHECK(cond, msg)                                                             \
    do {                                                                             \
        if (cond) std::printf("OK:   %s\n", msg);                                    \
        else { std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
               ++g_failures; }                                                       \
    } while (0)

// 简单事件循环旋转，驱动主线程上的信号/服务器 socket 回调
// （客户端工作线程独立运行，其事件循环无需此处驱动）
static void spin(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

// 测试从站状态：管理服务端 I 帧 N(S) 与 N(R)
struct TestSlave {
    int ns = 0;            // 服务端下一个 I 帧发送序号 N(S)
    int clientFrames = 0;  // 已收到的客户端 I 帧数（用于 N(R)，等价于库的 sendCount）
    QByteArray buf;        // 粘包解析缓冲
};

// IOA（24 位，小端）
static QByteArray ioa24(quint32 ioa)
{
    QByteArray b;
    b.append(char(ioa & 0xFF));
    b.append(char((ioa >> 8) & 0xFF));
    b.append(char((ioa >> 16) & 0xFF));
    return b;
}

// 小端 float
static QByteArray f32(float v)
{
    QByteArray b(4, 0);
    quint32 raw;
    memcpy(&raw, &v, sizeof(raw));
    b[0] = char(raw & 0xFF);
    b[1] = char((raw >> 8) & 0xFF);
    b[2] = char((raw >> 16) & 0xFF);
    b[3] = char((raw >> 24) & 0xFF);
    return b;
}

// CP56Time2a（7 字节）：2025-06-15 12:30:00.500
static QByteArray cp56()
{
    QByteArray b;
    b.append(char(0xF4));  // 毫秒低 500 & 0xFF
    b.append(char(0x01));  // 毫秒高 (500>>8)
    b.append(char(0x1E));  // 分钟 30
    b.append(char(0x0C));  // 小时 12
    b.append(char(0x78));  // 日 15<<3
    b.append(char(0x06));  // 月 6
    b.append(char(0x19));  // 年 25 → 2025
    return b;
}

// 命令完成记录（commandFinished 信号）
struct CmdFinish {
    quint8 type = 0;
    quint32 ioa = 0;
    bool ok = false;
    QString desc;
};

struct Sink {
    QList<QPair<quint32, bool>> yx;
    QList<QPair<quint32, float>> yc;
    QList<quint8> yxq;   // 遥信品质字节（与 yx 一一对应）
    QList<quint8> ycq;   // 遥测品质字节（与 yc 一一对应）
    QList<CmdFinish> cmd;
    QStringList events;
    QList<QByteArray> sent;
};

// 提取 APDU 中的 ASDU 与字段（TI/CA/IOA/SCO 或 SEP）
static QByteArray asduOf(const QByteArray &apdu) { return apdu.mid(6); }

// 统计某 TI+IOA 的发送帧，返回最后一条的命令字（第 10 字节，SCO/SEP）
static bool findSentByte(const QList<QByteArray> &sent, quint8 ti, quint32 ioa,
                         quint8 *cmdByte)
{
    bool found = false;
    for (const QByteArray &raw : sent) {
        const QByteArray a = asduOf(raw);
        if (a.size() < 10) continue;
        const quint8 t  = static_cast<quint8>(a.at(0));
        const quint32 ia = static_cast<quint8>(a.at(6))
                         | (static_cast<quint8>(a.at(7)) << 8)
                         | (static_cast<quint8>(a.at(8)) << 16);
        if (t == ti && ia == ioa) {
            *cmdByte = static_cast<quint8>(a.at(9));
            found = true;
        }
    }
    return found;
}

// 是否存在某 TI+IOA 且命令字满足谓词的发送帧（用于区分选择/执行等不同 S/E 位）
static bool anySentByte(const QList<QByteArray> &sent, quint8 ti, quint32 ioa,
                        const std::function<bool(quint8)> &pred)
{
    for (const QByteArray &raw : sent) {
        const QByteArray a = asduOf(raw);
        if (a.size() < 10) continue;
        const quint8 t  = static_cast<quint8>(a.at(0));
        const quint32 ia = static_cast<quint8>(a.at(6))
                         | (static_cast<quint8>(a.at(7)) << 8)
                         | (static_cast<quint8>(a.at(8)) << 16);
        if (t == ti && ia == ioa && pred(static_cast<quint8>(a.at(9))))
            return true;
    }
    return false;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    // ===== PtmVerifier 品质判定：requireGood 时 IV/OV/BL/SB/NT 任一位置位均不合格 =====
    CHECK(!PtmVerifier::verifyYX(true, true, 0x80, true), "品质 IV 置位时遥信判定不合格");
    CHECK(!PtmVerifier::verifyYX(true, true, 0x10, true), "品质 BL 置位时遥信判定不合格");
    CHECK(!PtmVerifier::verifyYX(true, true, 0x08, true), "品质 SB 置位时遥信判定不合格");
    CHECK(!PtmVerifier::verifyYX(true, true, 0x04, true), "品质 NT 置位时遥信判定不合格");
    CHECK(!PtmVerifier::verifyYC(10.0, 10.0, 0.5, 0x40, true, nullptr),
          "品质 OV 置位时遥测判定不合格");
    CHECK(PtmVerifier::verifyYX(true, true, 0x00, true), "品质 GOOD 时遥信判定通过");
    CHECK(PtmVerifier::verifyYX(true, true, 0x80, false),
          "requireGood=false 时不拦截 IV 位（透传场景）");

    // ===== 测试从站：QTcpServer 上的小型 104 从站（带序号管理）=====
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) {
        std::printf("FAIL: 无法启动测试服务器\n");
        return 1;
    }
    QTcpSocket *peer = nullptr;
    TestSlave slave;
    QObject::connect(&server, &QTcpServer::newConnection, [&]() {
        peer = server.nextPendingConnection();
        QObject::connect(peer, &QTcpSocket::readyRead, [&]() {
            if (!peer || !peer->isWritable())
                return;
            slave.buf.append(peer->readAll());
            // 逐帧解析（客户端可能发来 U/S/I 帧）
            while (slave.buf.size() >= 6) {
                if (static_cast<quint8>(slave.buf.at(0)) != 0x68) {
                    slave.buf.clear();
                    return;
                }
                const int len = static_cast<quint8>(slave.buf.at(1));
                if (len < 4) {
                    slave.buf.clear();
                    return;
                }
                const int total = len + 2;
                if (slave.buf.size() < total)
                    return;
                const QByteArray frame = slave.buf.left(total);
                slave.buf.remove(0, total);

                const quint8 ctrl1 = static_cast<quint8>(frame.at(2));
                if ((ctrl1 & 0x03) == 0x03) {
                    // U 帧
                    if (ctrl1 == 0x07)          // STARTDT_ACT → 应答 CON
                        peer->write(QByteArray::fromHex("68040B000000"));
                    else if (ctrl1 == 0x43)     // TESTFR_ACT → 应答 CON
                        peer->write(QByteArray::fromHex("680483000000"));
                    else if (ctrl1 == 0x13)     // STOPDT_ACT → 应答 CON
                        peer->write(QByteArray::fromHex("680423000000"));
                } else if ((ctrl1 & 0x01) == 0x00) {
                    slave.clientFrames++;       // 客户端 I 帧计数（N(R) 用）
                }
                // S 帧忽略（客户端对服务端 I 帧的确认）
            }
        });
    });

    // 服务端发送 I 帧：自动填写 N(S)（递增）与 N(R)（= 已收客户端 I 帧数）
    auto sendI = [&](quint8 ti, quint8 vsq, quint8 cot, quint16 ca,
                     const QByteArray &objects) {
        QByteArray asdu;
        asdu.append(char(ti));
        asdu.append(char(vsq));
        asdu.append(char(cot));
        asdu.append(char(0));                       // OA
        asdu.append(char(ca & 0xFF));
        asdu.append(char((ca >> 8) & 0xFF));
        asdu.append(objects);

        QByteArray apdu;
        apdu.append(char(0x68));
        apdu.append(char(asdu.size() + 4));
        const quint16 ns = static_cast<quint16>((slave.ns % 32768) << 1);
        const quint16 nr = static_cast<quint16>((slave.clientFrames % 32768) << 1);
        apdu.append(char(ns & 0xFF));
        apdu.append(char((ns >> 8) & 0xFF));
        apdu.append(char(nr & 0xFF));
        apdu.append(char((nr >> 8) & 0xFF));
        apdu.append(asdu);
        if (peer)
            peer->write(apdu);
        slave.ns++;
    };

    // ===== 客户端 =====
    Iec104Client client;
    client.setAsduAddr(1);
    Sink sink;
    QObject::connect(&client, &Iec104Client::yxDataReceived, [&](quint32 ioa, bool v, quint8 q, const QDateTime &) {
        sink.yx.append({ioa, v});
        sink.yxq.append(q);
    });
    QObject::connect(&client, &Iec104Client::ycDataReceived, [&](quint32 ioa, float v, quint8 q, const QDateTime &) {
        sink.yc.append({ioa, v});
        sink.ycq.append(q);
    });
    QObject::connect(&client, &Iec104Client::commandFinished,
        [&](quint8 t, quint32 ioa, bool ok, const QString &desc, bool) {
            sink.cmd.append({t, ioa, ok, desc});
        });
    QObject::connect(&client, &Iec104Client::eventOccurred, [&](const QString &e) {
        sink.events.append(e);
    });
    QObject::connect(&client, &Iec104Client::frameSent, [&](const QByteArray &raw) {
        sink.sent.append(raw);
    });

    client.connectTo("127.0.0.1", server.serverPort());
    QElapsedTimer wait;
    wait.start();
    while (!client.isConnected() && wait.elapsed() < 3000)
        spin(10);
    CHECK(client.isConnected(), "104 握手（STARTDT）成功");

    // ---- 1. 单点遥信（TI=1）----
    sendI(M_SP_NA_1, 1, COT_SPONT, 1, ioa24(0x123456) + QByteArray(1, 1) + QByteArray(1, 0x00));
    // ---- 2. 双点遥信（TI=3）：DPI=2（合）----
    sendI(M_DP_NA_1, 1, COT_SPONT, 1, ioa24(5) + QByteArray(1, 2) + QByteArray(1, 0x00));
    // ---- 3. 双点遥信（TI=3）：DPI=1（分）----
    sendI(M_DP_NA_1, 1, COT_SPONT, 1, ioa24(6) + QByteArray(1, 1) + QByteArray(1, 0x00));
    // ---- 4. 单点遥信带时标（TI=30）----
    sendI(M_SP_TB_1, 1, COT_SPONT, 1, ioa24(9) + QByteArray(1, 0) + QByteArray(1, 0x00) + cp56());
    // ---- 5. M_ME_NA_1（TI=9）无品质字节：NVA=0x4000（16384）----
    sendI(M_ME_NA_1, 1, COT_SPONT, 1, ioa24(11) + QByteArray(1, 0x00) + QByteArray(1, 0x40));
    // ---- 6. M_ME_NC_1（TI=13）短浮点：3.14f ----
    sendI(M_ME_NC_1, 1, COT_SPONT, 1, ioa24(12) + f32(3.14f) + QByteArray(1, 0x00));
    // ---- 7. M_ME_ND_1（TI=12）短浮点带品质：2.5f，品质 0x20 ----
    sendI(PMG_M_ME_ND_1, 1, COT_SPONT, 1, ioa24(13) + f32(2.5f) + QByteArray(1, 0x20));
    // ---- 8. M_ME_TF_1（TI=36）短浮点带时标：1.5f ----
    sendI(M_ME_TF_1, 1, COT_SPONT, 1, ioa24(14) + f32(1.5f) + QByteArray(1, 0x00) + cp56());
    // ---- 9. M_ME_TD_1（TI=34）归一化带时标：NVA=0x2000 ----
    sendI(M_ME_TD_1, 1, COT_SPONT, 1, ioa24(15) + QByteArray(1, 0x00) + QByteArray(1, 0x20) + QByteArray(1, 0x00) + cp56());
    // ---- 9b. 标准标度化 M_ME_NB_1（TI=11，lib 取值）：SVA=0x4000（16384）+QDS ----
    sendI(11, 1, COT_SPONT, 1, ioa24(16) + QByteArray(1, 0x00) + QByteArray(1, 0x40) + QByteArray(1, 0x00));
    // ---- 9c. 标准短浮点 M_ME_ND_1（TI=21，lib 取值）：7.5f +QDS ----
    sendI(21, 1, COT_SPONT, 1, ioa24(17) + f32(7.5f) + QByteArray(1, 0x00));
    // ---- 9d. 品质透传：TI=1 遥信 QDS=0x80（IV）、TI=13 遥测 QDS=0x80（IV）----
    sendI(M_SP_NA_1, 1, COT_SPONT, 1, ioa24(18) + QByteArray(1, 1) + QByteArray(1, static_cast<char>(0x80)));
    sendI(M_ME_NC_1, 1, COT_SPONT, 1, ioa24(19) + f32(9.9f) + QByteArray(1, static_cast<char>(0x80)));
    // ---- 9e. 多对象（SQ=0）遥信省略 QDS：IOA=20/21 不得错位丢点 ----
    sendI(M_SP_NA_1, 0x02, COT_SPONT, 1, ioa24(20) + QByteArray(1, 1) + ioa24(21) + QByteArray(1, 0));
    // ---- 9e2. 多对象（SQ=1）遥信省略 QDS：IOA=30/31/32 三个对象 ----
    sendI(M_SP_NA_1, 0x83, COT_SPONT, 1,
          ioa24(30) + QByteArray(1, 1) + QByteArray(1, 0) + QByteArray(1, 1));
    // ---- 9f. 标准 M_SP_TB_1（TI=30）无 QDS：IOA=22 + CP56Time2a ----
    sendI(M_SP_TB_1, 1, COT_SPONT, 1, ioa24(22) + QByteArray(1, 0) + cp56());
    // ---- 9g. M_SP_TA_1（TI=2）短时标 CP24Time2a：IOA=23，毫秒=30s+500ms、分钟=30 ----
    sendI(M_SP_TA_1, 1, COT_SPONT, 1,
          ioa24(23) + QByteArray(1, 1) + QByteArray::fromHex("2477") + QByteArray(1, 0x1E));
    // ---- 9h. 标准 M_ME_NC_1（TI=13）无 QDS：R32(4) 单对象，IOA=24，2.0f ----
    sendI(M_ME_NC_1, 1, COT_SPONT, 1, ioa24(24) + f32(2.0f));
    // ---- 9i. 标准 TI=13 无 QDS 连续多对象：IOA=25/26，1.0f/2.0f ----
    sendI(M_ME_NC_1, 0x82, COT_SPONT, 1, ioa24(25) + f32(1.0f) + f32(2.0f));
    // 19 帧 I 帧经 20ms 轮询逐帧处理，等待时间需覆盖全部
    spin(1000);

    CHECK(sink.yx.size() == 12, "遥信共收到 12 条（含多对象省略QDS/标准30/短时标2）");
    if (sink.yx.size() == 12) {
        CHECK(sink.yx[0].first == 0x123456 && sink.yx[0].second == true, "单点遥信 IOA=0x123456 值=1");
        CHECK(sink.yx[1].first == 5 && sink.yx[1].second == true, "双点遥信 DPI=2 → 合");
        CHECK(sink.yx[2].first == 6 && sink.yx[2].second == false, "双点遥信 DPI=1 → 分");
        CHECK(sink.yx[3].first == 9 && sink.yx[3].second == false, "单点带时标 IOA=9");
        CHECK(sink.yx[4].first == 18 && sink.yx[4].second == true, "单点遥信 IOA=18 值=1（IV 品质）");
        CHECK(sink.yx[5].first == 20 && sink.yx[5].second == true, "SQ=0 多对象无QDS：IOA=20 合");
        CHECK(sink.yx[6].first == 21 && sink.yx[6].second == false, "SQ=0 多对象无QDS：IOA=21 分");
        CHECK(sink.yx[7].first == 30 && sink.yx[7].second == true, "SQ=1 多对象无QDS：IOA=30 合");
        CHECK(sink.yx[8].first == 31 && sink.yx[8].second == false, "SQ=1 多对象无QDS：IOA=31 分");
        CHECK(sink.yx[9].first == 32 && sink.yx[9].second == true, "SQ=1 多对象无QDS：IOA=32 合");
        CHECK(sink.yx[10].first == 22 && sink.yx[10].second == false, "标准TI=30无QDS：IOA=22 分");
        CHECK(sink.yx[11].first == 23 && sink.yx[11].second == true, "TI=2短时标：IOA=23 合");
    }
    CHECK(sink.yxq.size() == 12 && sink.yxq[4] == 0x80, "遥信 QDS=0x80（IV）原样透传");
    CHECK(sink.yc.size() == 11, "遥测共收到 11 条（含标准TI=13无QDS单/多对象）");
    if (sink.yc.size() == 11) {
        CHECK(sink.yc[0].first == 11 && std::fabs(sink.yc[0].second - 16384.0f / 32767.0f) < 1e-5f,
              "TI=9 归一化无品质解析正确");
        CHECK(sink.yc[1].first == 12 && std::fabs(sink.yc[1].second - 3.14f) < 1e-5f, "TI=13 短浮点解析正确");
        CHECK(sink.yc[2].first == 13 && std::fabs(sink.yc[2].second - 2.5f) < 1e-5f, "TI=12 短浮点带品质解析正确");
        CHECK(sink.yc[3].first == 14 && std::fabs(sink.yc[3].second - 1.5f) < 1e-5f, "TI=36 短浮点带时标解析正确");
        CHECK(sink.yc[4].first == 15 && std::fabs(sink.yc[4].second - 8192.0f / 32767.0f) < 1e-5f,
              "TI=34 归一化带时标解析正确");
        CHECK(sink.yc[5].first == 16 && std::fabs(sink.yc[5].second - 16384.0f / 32767.0f) < 1e-5f,
              "TI=11 标准标度化解析正确");
        CHECK(sink.yc[6].first == 17 && std::fabs(sink.yc[6].second - 7.5f) < 1e-5f,
              "TI=21 标准短浮点解析正确");
        CHECK(sink.yc[7].first == 19 && std::fabs(sink.yc[7].second - 9.9f) < 1e-5f,
              "TI=13 IV 品质遥测解析正确");
        CHECK(sink.yc[8].first == 24 && std::fabs(sink.yc[8].second - 2.0f) < 1e-5f,
              "TI=13 标准无QDS单对象解析正确");
        CHECK(sink.yc[9].first == 25 && std::fabs(sink.yc[9].second - 1.0f) < 1e-5f,
              "TI=13 无QDS连续对象：IOA=25 值=1.0");
        CHECK(sink.yc[10].first == 26 && std::fabs(sink.yc[10].second - 2.0f) < 1e-5f,
              "TI=13 无QDS连续对象：IOA=26 值=2.0");
    }
    CHECK(sink.ycq.size() == 11 && sink.ycq[7] == 0x80, "遥测 QDS=0x80（IV）原样透传");
    CHECK(sink.ycq.size() == 11 && sink.ycq[8] == 0 && sink.ycq[9] == 0 && sink.ycq[10] == 0,
          "标准TI=13无QDS对象品质按 GOOD(0) 处理");

    // ---- 10. 公共地址不匹配（CA=2 ≠ 1）应被丢弃 ----
    sendI(M_SP_NA_1, 1, COT_SPONT, 2, ioa24(0x555555) + QByteArray(1, 1) + QByteArray(1, 0x00));
    spin(200);
    CHECK(sink.yx.size() == 12, "公共地址不匹配的 ASDU 被丢弃（遥信条数不变）");
    bool asduDropped = false;
    for (const QString &e : sink.events)
        if (e.contains("公共地址不匹配"))
            asduDropped = true;
    CHECK(asduDropped, "丢弃事件已记录到日志");

    // ---- 11. 遥调肯定确认：先发送预置命令，再收到肯定确认（TI=50, COT=7）----
    client.sendSetpointCommand(0x070809, 5.0f, true);
    spin(50);
    sink.cmd.clear();
    sendI(C_SE_NC_1, 1, COT_ACT_CON, 1,
          ioa24(0x070809) + QByteArray(1, 0x01) + f32(5.0f) + QByteArray(1, 0x00));
    spin(200);
    CHECK(sink.cmd.size() == 1, "遥调肯定确认 → commandFinished 1 条");
    if (sink.cmd.size() == 1) {
        CHECK(sink.cmd[0].type == C_SE_NC_1 && sink.cmd[0].ioa == 0x070809
              && sink.cmd[0].ok == true, "遥调肯定确认（P/N=0）→ ok=true");
    }
    CHECK(!client.isCommandBusy(), "肯定确认后命令通道空闲");

    // ---- 12. 遥调否定确认（TI=50, COT=0x47：P/N=1）----
    client.sendSetpointCommand(0x070809, 5.0f, true);
    spin(50);
    sink.cmd.clear();
    sendI(C_SE_NC_1, 1, static_cast<quint8>(COT_ACT_CON | 0x40), 1,
          ioa24(0x070809) + QByteArray(1, 0x01) + f32(5.0f) + QByteArray(1, 0x00));
    spin(200);
    CHECK(sink.cmd.size() == 1 && !sink.cmd[0].ok, "遥调否定确认（P/N=1）→ ok=false");
    CHECK(!client.isCommandBusy(), "否定确认后命令通道空闲");

    // ---- 13. 发送侧：24 位 IOA 编码 + 类型/公共地址 + 繁忙拒绝 ----
    client.sendYX(0x010203, true);
    client.sendYC(0x010204, 1.0f);
    client.sendRemoteSelect(0x030405, true);    // 选择：进入 busy
    spin(50);
    client.sendRemoteExecute(0x030405, false);  // 忙 → 应被拒绝（不发送）
    spin(50);
    // 确认选择，清空状态机
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030405) + QByteArray(1, 0x11));
    spin(100);
    client.sendRemoteExecute(0x030405, false);  // 执行
    spin(50);
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030405) + QByteArray(1, 0x10));
    spin(100);
    client.sendSetpointCommand(0x070809, 5.0f, true);  // 遥调预置
    spin(50);
    sendI(C_SE_NC_1, 1, COT_ACT_CON, 1,
          ioa24(0x070809) + QByteArray(1, 0x01) + f32(5.0f) + QByteArray(1, 0x00));
    spin(100);

    bool yxOk = false, ycOk = false, selectOk = false, execOk = false, setptOk = false;
    quint8 b = 0;
    for (const QByteArray &raw : sink.sent) {
        const QByteArray a = asduOf(raw);
        if (a.size() < 6) continue;
        const quint8 ti  = static_cast<quint8>(a.at(0));
        const quint16 ca = static_cast<quint16>(static_cast<quint8>(a.at(4)))
                         | (static_cast<quint16>(static_cast<quint8>(a.at(5))) << 8);
        const quint32 ioa = static_cast<quint8>(a.at(6))
                          | (static_cast<quint8>(a.at(7)) << 8)
                          | (static_cast<quint8>(a.at(8)) << 16);
        if (ti == M_SP_NA_1 && ioa == 0x010203 && ca == 1) yxOk = true;
        if (ti == M_ME_NC_1 && ioa == 0x010204 && ca == 1) ycOk = true;
        if (ti == C_SC_NA_1 && ioa == 0x030405 && (a.at(9) & 0x01) == 0x01) selectOk = true;
        if (ti == C_SC_NA_1 && ioa == 0x030405 && (a.at(9) & 0x01) == 0x00) execOk = true;
        if (ti == C_SE_NC_1 && ioa == 0x070809 && (a.at(9) & 0x01) == 0x01) setptOk = true;
    }
    CHECK(yxOk, "发送遥信：TI=1、IOA=0x010203（24 位）、CA=1");
    CHECK(ycOk, "发送遥测：TI=13、IOA=0x010204（24 位）、CA=1");
    CHECK(selectOk, "发送遥控选择：SCO S/E=1（标准 bit0）");
    CHECK(execOk, "发送遥控执行：SCO S/E=0（标准 bit0）");
    CHECK(setptOk, "发送遥调预置：SEP S/E=1、IOA=0x070809");
    int busyRejects = 0;
    for (const QString &e : sink.events)
        if (e.contains("命令通道繁忙")) busyRejects++;
    CHECK(busyRejects >= 1, "命令通道繁忙时单步命令被拒绝并记录事件");

    // ---- 14. 南网格式 SCO/SEP（南瑞 PCS 系装置）：
    //          SCO bit0=SCS（0=分 1=合）、bit7=S/E（选择=0x80/执行=0x00）；
    //          SEP 同为国标 S/E 移至 bit7（预置=0x80/执行=0x00）----
    client.setCommandFormat(Iec104Client::CmdFormatNARI);
    // 控合：选择=0x81、执行=0x01
    client.sendRemoteSelect(0x030406, true);
    spin(50);
    if (findSentByte(sink.sent, C_SC_NA_1, 0x030406, &b))
        CHECK(b == 0x81, "南网格式遥控控合选择：SCO=0x81（SCS合+S/E bit7）");
    else
        CHECK(false, "南网格式遥控控合选择：未找到发送帧");
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1,
          ioa24(0x030406) + QByteArray(1, static_cast<char>(0x81)));
    spin(100);
    client.sendRemoteExecute(0x030406, true);
    spin(50);
    if (findSentByte(sink.sent, C_SC_NA_1, 0x030406, &b))
        CHECK(b == 0x01, "南网格式遥控控合执行：SCO=0x01（SCS合+S/E=0）");
    else
        CHECK(false, "南网格式遥控控合执行：未找到发送帧");
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030406) + QByteArray(1, 0x01));
    spin(100);
    // 控分：选择=0x80、执行=0x00
    client.sendRemoteSelect(0x030408, false);
    spin(50);
    if (findSentByte(sink.sent, C_SC_NA_1, 0x030408, &b))
        CHECK(b == 0x80, "南网格式遥控控分选择：SCO=0x80（SCS分+S/E bit7）");
    else
        CHECK(false, "南网格式遥控控分选择：未找到发送帧");
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030408) + QByteArray(1, 0x80));
    spin(100);
    client.sendRemoteExecute(0x030408, false);
    spin(50);
    if (findSentByte(sink.sent, C_SC_NA_1, 0x030408, &b))
        CHECK(b == 0x00, "南网格式遥控控分执行：SCO=0x00（SCS分+S/E=0）");
    else
        CHECK(false, "南网格式遥控控分执行：未找到发送帧");
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030408) + QByteArray(1, 0x00));
    spin(100);
    client.sendSetpointCommand(0x07080A, 5.0f, true);  // 遥调预置
    spin(50);
    if (findSentByte(sink.sent, C_SE_NC_1, 0x07080A, &b))
        CHECK(b == 0x80, "南网格式遥调预置：SEP=0x80（S/E bit7）");
    else
        CHECK(false, "南网格式遥调预置：未找到发送帧");
    sendI(C_SE_NC_1, 1, COT_ACT_CON, 1,
          ioa24(0x07080A) + QByteArray(1, static_cast<char>(0x80))
          + f32(5.0f) + QByteArray(1, 0x00));
    spin(100);
    client.setCommandFormat(Iec104Client::CmdFormatStandard);

    // ---- 15. 串联命令（sendRemoteControl）：选择确认后才发送执行 ----
    sink.sent.clear();
    sink.cmd.clear();
    client.sendRemoteControl(0x030407, true);   // 控合：选择+执行
    spin(50);
    quint8 selB = 0;
    const bool selSent = findSentByte(sink.sent, C_SC_NA_1, 0x030407, &selB);
    const bool exeSentEarly = anySentByte(sink.sent, C_SC_NA_1, 0x030407,
        [](quint8 byte) { return (byte & 0x01) == 0x00; });   // S/E=0 执行
    CHECK(selSent && (selB & 0x01) == 0x01, "串联命令：先发送选择帧");
    CHECK(!exeSentEarly, "串联命令：选择确认前不发送执行帧");
    // 服务端确认选择 → 自动发出执行帧
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030407) + QByteArray(1, 0x21));
    spin(100);
    const bool exeSent2 = anySentByte(sink.sent, C_SC_NA_1, 0x030407,
        [](quint8 byte) { return (byte & 0x01) == 0x00; });
    CHECK(exeSent2, "串联命令：选择确认后自动发送执行帧");
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030407) + QByteArray(1, 0x20));
    spin(100);
    CHECK(sink.cmd.size() == 2 && sink.cmd[0].ok && sink.cmd[1].ok
          && sink.cmd[0].type == C_SC_NA_1 && sink.cmd[1].type == C_SC_NA_1,
          "串联命令：选择/执行均确认通过");

    // ---- 16. 命令确认超时（300ms 无确认 → ok=false，通道恢复）----
    client.setCommandTimeoutMs(300);
    sink.cmd.clear();
    client.sendRemoteSelect(0x030408, true);
    spin(500);
    CHECK(sink.cmd.size() == 1 && !sink.cmd[0].ok, "命令确认超时 → commandFinished ok=false");
    bool timeoutLogged = false;
    for (const QString &e : sink.events)
        if (e.contains("确认超时")) timeoutLogged = true;
    CHECK(timeoutLogged, "超时事件已记录");
    CHECK(!client.isCommandBusy(), "超时后命令通道空闲");
    const bool accepted = client.sendRemoteSelect(0x030408, true);
    CHECK(accepted, "超时后再次发送被接受");
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030408) + QByteArray(1, 0x11));
    spin(100);
    client.setCommandTimeoutMs(5000);

    // ---- 17. 杂散确认（无待确认命令）仅记录日志，不触发 commandFinished ----
    sink.cmd.clear();
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0xFFFF01) + QByteArray(1, 0x11));
    spin(200);
    CHECK(sink.cmd.isEmpty(), "杂散确认不触发 commandFinished");
    bool strayLogged = false;
    for (const QString &e : sink.events)
        if (e.contains("无待确认命令")) strayLogged = true;
    CHECK(strayLogged, "杂散确认已记录到事件");

    // ---- 17b. 确认帧回读 IOA=0 不得错误完成在途命令（严格按 IOA 匹配）----
    sink.cmd.clear();
    client.sendRemoteSelect(0x03040A, true);
    spin(50);
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0) + QByteArray(1, static_cast<char>(0x11)));
    spin(200);
    CHECK(sink.cmd.isEmpty(), "回读 IOA=0 的激活确认不完成在途命令");
    CHECK(client.isCommandBusy(), "IOA=0 确认后命令仍在等待");
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x03040A) + QByteArray(1, static_cast<char>(0x11)));
    spin(200);
    CHECK(sink.cmd.size() == 1 && sink.cmd[0].ok && !client.isCommandBusy(),
          "正确回读 IOA 后命令完成且通道空闲");

    // ---- 18. 遥控激活确认事件（TI=45, COT=7）----
    client.sendRemoteSelect(0x030409, true);
    spin(50);
    sink.cmd.clear();
    sendI(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030409) + QByteArray(1, 0x11));
    spin(200);
    bool rcConfirmed = false;
    for (const QString &e : sink.events)
        if (e.contains("遥控") && e.contains("肯定"))
            rcConfirmed = true;
    CHECK(sink.cmd.size() == 1 && sink.cmd[0].ok, "遥控肯定确认 → commandFinished ok=true");
    CHECK(rcConfirmed, "遥控肯定确认事件已记录");

    // ---- 19. 测试帧往返：发送 TESTFR_ACT，从站应答 TESTFR_CON，事件可见 ----
    const int eventsBefore = sink.events.size();
    client.sendTestFrame();
    spin(300);
    bool testfrCon = false;
    for (int i = eventsBefore; i < sink.events.size(); ++i)
        if (sink.events[i].contains("测试帧确认"))
            testfrCon = true;
    CHECK(testfrCon, "收到测试帧确认事件已记录（TESTFR 往返）");

    // ---- 20. 对时：发送 C_CS_NA_1（TI=103），从站应答 COT=7，确认事件可见 ----
    const int csEvents = sink.events.size();
    client.sendClockSync();
    spin(100);
    bool csSent = false;
    for (const QByteArray &raw : sink.sent) {
        const QByteArray a = asduOf(raw);
        if (a.size() >= 6 && static_cast<quint8>(a.at(0)) == C_CS_NA_1)
            csSent = true;
    }
    CHECK(csSent, "发送对时：TI=103（C_CS_NA_1）");
    sendI(C_CS_NA_1, 1, COT_ACT_CON, 1, ioa24(0) + cp56());
    spin(300);
    bool csCon = false;
    for (int i = csEvents; i < sink.events.size(); ++i)
        if (sink.events[i].contains("时钟同步确认"))
            csCon = true;
    CHECK(csCon, "对时确认事件已记录（C_CS_NA_1 COT=7）");

    // ---- 21. 链路复位：STOPDT→STOPDT_CON→STARTDT→STARTDT_CON，链路恢复 ----
    const int lrEvents = sink.events.size();
    client.sendLinkReset();
    spin(600);
    bool stopCon = false, resetDone = false;
    for (int i = lrEvents; i < sink.events.size(); ++i) {
        if (sink.events[i].contains("停止确认")) stopCon = true;
        if (sink.events[i].contains("链路复位")) resetDone = true;
    }
    CHECK(stopCon, "链路复位：收到 STOPDT_CON");
    CHECK(resetDone, "链路复位：重新发送 STARTDT 激活");
    CHECK(client.isConnected(), "链路复位后仍保持连接");
    // 链路复位后连接仍可用：发送遥信，从站正常收到（clientFrames 增加）
    const int framesBefore = slave.clientFrames;
    client.sendYX(0x010205, true);
    spin(300);
    CHECK(slave.clientFrames > framesBefore, "链路复位后 I 帧仍可正常收发");

    // ---- 21b. 重复链路复位：防重入；非复位流程 STOPDT_CON 自动重新激活 ----
    client.sendLinkReset();
    client.sendLinkReset();   // 第二次应被防重入忽略（不发第二个 STOPDT）
    spin(600);
    bool reactivated = false;
    for (const QString &e : sink.events)
        if (e.contains("重新激活"))
            reactivated = true;
    CHECK(reactivated, "重复链路复位后重新激活数据");
    CHECK(client.isConnected(), "重复链路复位后仍保持连接");
    // 服务端主动发 STOPDT_CON（无复位流程）→ 客户端应自动补发 STARTDT 恢复激活
    if (peer)
        peer->write(QByteArray::fromHex("680423000000"));
    spin(300);
    const int framesBefore3 = slave.clientFrames;
    client.sendYX(0x010207, true);
    spin(300);
    CHECK(slave.clientFrames > framesBefore3, "非复位流程 STOPDT_CON 后链路自动恢复且可收发");

    // ---- 22. 撤销抢占：命令在途时 sendRemoteCancel 直接撤销并等 DEACT_CON ----
    sink.cmd.clear();
    client.sendRemoteSelect(0x03040B, true);
    spin(50);
    CHECK(client.isCommandBusy(), "选择命令在途");
    const bool cancelAccepted = client.sendRemoteCancel(0x03040B, C_SC_NA_1);
    CHECK(cancelAccepted, "撤销抢占在途命令被接受");
    CHECK(client.isCommandBusy(), "撤销命令在途（等待撤销确认）");
    sendI(C_SC_NA_1, 1, COT_DEACT_CON, 1, ioa24(0x03040B) + QByteArray(1, 0));
    spin(200);
    CHECK(sink.cmd.size() == 1 && sink.cmd[0].ok && !client.isCommandBusy(),
          "撤销确认后命令完成且通道空闲");
    bool cancelLogged = false;
    for (const QString &e : sink.events)
        if (e.contains("撤销确认"))
            cancelLogged = true;
    CHECK(cancelLogged, "撤销确认事件已记录");

    // ================= 104 服务端（Iec104Server）回环测试 =================
    // 用本地 Iec104Server 模拟远动装置，主站模拟客户端直连，验证：
    //   启动/连接、总召应答（点值+ACT_TERM）、自发上送、遥控/遥调确认
    std::printf("\n== Iec104Server round-trip ==\n");
    {
        // 探测一个空闲端口
        QTcpServer portProbe;
        portProbe.listen(QHostAddress::LocalHost, 0);
        const quint16 serverPort = portProbe.serverPort();
        portProbe.close();

        Iec104Server server;
        server.setPointValue(100, PointType::YX, true, 0.0f);    // 遥信 合
        server.setPointValue(101, PointType::YX, false, 0.0f);   // 遥信 分
        server.setPointValue(200, PointType::YC, false, 3.14f);  // 遥测 3.14
        server.start("127.0.0.1", serverPort, 1);

        Iec104Client client2;
        client2.setAsduAddr(1);
        QList<QPair<quint32, bool>> srvYx;
        QList<quint8> srvYxQ;
        QList<QPair<quint32, float>> srvYc;
        bool srvGiDone = false;
        QList<CmdFinish> srvCmd;
        QObject::connect(&client2, &Iec104Client::yxDataReceived,
            [&](quint32 ioa, bool v, quint8 q, const QDateTime &) {
                srvYx.append({ioa, v});
                srvYxQ.append(q);
            });
        QObject::connect(&client2, &Iec104Client::ycDataReceived,
            [&](quint32 ioa, float v, quint8, const QDateTime &) { srvYc.append({ioa, v}); });
        QObject::connect(&client2, &Iec104Client::generalInterrogationComplete,
            [&]() { srvGiDone = true; });
        QObject::connect(&client2, &Iec104Client::commandFinished,
            [&](quint8 t, quint32 ioa, bool ok, const QString &, bool) {
                srvCmd.append({t, ioa, ok, QString()});
            });

        QElapsedTimer srvWait;
        srvWait.start();
        while (!server.isRunning() && srvWait.elapsed() < 3000)
            spin(10);
        CHECK(server.isRunning(), "104 服务端启动成功");

        client2.connectTo("127.0.0.1", serverPort);
        srvWait.restart();
        while (!client2.isConnected() && srvWait.elapsed() < 3000)
            spin(10);
        CHECK(client2.isConnected(), "主站模拟客户端连上 104 服务端");

        // 总召：服务端应答点值 + ACT_TERM
        client2.sendGeneralInterrogation();
        srvWait.restart();
        while (!srvGiDone && srvWait.elapsed() < 3000)
            spin(20);
        CHECK(srvGiDone, "104 服务端总召应答完成（ACT_TERM）");
        spin(300);   // 排空总召数据
        CHECK(srvYx.size() == 2 && srvYc.size() == 1, "总召收到服务端点值（遥信2/遥测1）");
        if (srvYx.size() == 2 && srvYc.size() == 1) {
            CHECK(srvYx[0].first == 100 && srvYx[0].second == true, "总召遥信 IOA=100 合");
            CHECK(srvYx[1].first == 101 && srvYx[1].second == false, "总召遥信 IOA=101 分");
            CHECK(srvYc[0].first == 200 && std::fabs(srvYc[0].second - 3.14f) < 1e-5f,
                  "总召遥测 IOA=200 值=3.14");
        }

        // 自发上送：服务端更新点值并触发上送
        srvYx.clear();
        server.setPointValue(102, PointType::YX, true, 0.0f, 0, true);
        spin(300);
        CHECK(srvYx.size() == 1 && srvYx[0].first == 102 && srvYx[0].second == true,
              "104 服务端自发上送遥信 IOA=102 合");

        // 品质透传：服务端自发上送 QDS=0x80（IV）→ 客户端原样收到
        srvYx.clear();
        srvYxQ.clear();
        server.setPointValue(103, PointType::YX, true, 0.0f, 0x80, true);
        spin(300);
        CHECK(srvYx.size() == 1 && srvYxQ.size() == 1 && srvYxQ[0] == 0x80,
              "服务端自发上送品质 QDS=0x80（IV）透传");

        // 遥控选择→执行：服务端确认；点表含同 IOA 反馈点时执行联动翻转并上送变位
        server.setPointValue(0x030501, PointType::YX, false, 0.0f);
        srvYx.clear();
        srvCmd.clear();
        client2.sendRemoteSelect(0x030501, true);
        spin(500);
        client2.sendRemoteExecute(0x030501, true);
        spin(500);
        CHECK(srvCmd.size() == 2 && srvCmd[0].ok && srvCmd[1].ok,
              "104 服务端确认遥控选择+执行");
        CHECK(!client2.isCommandBusy(), "遥控命令通道空闲");
        CHECK(srvYx.size() == 1 && srvYx[0].first == 0x030501 && srvYx[0].second == true,
              "遥控执行联动：服务端上送变位遥信（控合）");

        // 遥调预置→执行：服务端确认；点表含同 IOA 遥测点时执行联动并上送遥测
        server.setPointValue(0x030601, PointType::YC, false, 0.0f);
        srvYc.clear();
        srvCmd.clear();
        client2.sendSetpointCommand(0x030601, 5.0f, true);
        spin(500);
        client2.sendSetpointCommand(0x030601, 5.0f, false);
        spin(500);
        CHECK(srvCmd.size() == 2 && srvCmd[0].ok && srvCmd[1].ok,
              "104 服务端确认遥调预置+执行");
        CHECK(srvYc.size() == 1 && srvYc[0].first == 0x030601
              && std::fabs(srvYc[0].second - 5.0f) < 1e-5f,
              "遥调执行联动：服务端上送遥测值 5.0");

        server.stop();
        spin(300);
        CHECK(!server.isRunning(), "104 服务端停止成功");
        CHECK(server.clientCount() == 0, "服务端停止后客户端计数归零");
        client2.disconnect();
        spin(100);
    }

    std::printf("\n%s\n", g_failures == 0 ? "ALL PASS" : "HAS FAILURES");
    return g_failures == 0 ? 0 : 1;
}
