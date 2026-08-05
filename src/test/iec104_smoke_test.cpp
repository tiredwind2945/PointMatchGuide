// IEC 104 客户端冒烟测试（控制台程序，不依赖 GUI）
// 覆盖 6 类真实缺陷 + 命令状态机的回归验证：
//   1. TI 表（30/3/12/13/34/35/36）解析
//   2. 遥控/遥调激活确认 COT P/N 位（否定不再当成功）
//   3. 公共地址（ASDU）校验
//   4. 遥调（C_SE_NC_1）确认信号
//   5. 发送侧 24 位 IOA 编码
//   6. M_ME_NA_1（TI=9）无品质字节解析
//   7. 命令状态机：单飞/繁忙拒绝/确认超时/串联选择→执行
//   8. SCO/SEP 编码格式可配置（国标 bit0 / 南网 bit7）
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QPair>
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QStringList>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include "iec104/iec104client.h"
#include "iec104/iec104defs.h"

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

// 简单事件循环旋转，驱动 socket/信号回调
static void spin(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

// 构造一条 I 帧 APDU（控制域收发序号均填 0，解析侧不依赖序号值）
static QByteArray makeIFrame(quint8 ti, quint8 vsq, quint8 cot, quint16 ca,
                             const QByteArray &objects)
{
    QByteArray asdu;
    asdu.append(char(ti));
    asdu.append(char(vsq));
    asdu.append(char(cot));
    asdu.append(char(0));
    asdu.append(char(ca & 0xFF));
    asdu.append(char((ca >> 8) & 0xFF));
    asdu.append(objects);

    QByteArray apdu;
    apdu.append(char(0x68));
    apdu.append(char(asdu.size() + 4));
    apdu.append(char(0x00));
    apdu.append(char(0x00));
    apdu.append(char(0x00));
    apdu.append(char(0x00));
    apdu.append(asdu);
    return apdu;
}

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

    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) {
        std::printf("FAIL: 无法启动测试服务器\n");
        return 1;
    }
    QTcpSocket *peer = nullptr;
    QObject::connect(&server, &QTcpServer::newConnection, [&]() {
        peer = server.nextPendingConnection();
        // 客户端连接后先发 STARTDT_ACT，这里应答 STARTDT_CON 完成握手
        QObject::connect(peer, &QTcpSocket::readyRead, [&]() {
            if (peer && peer->bytesAvailable() > 0) {
                peer->readAll();
                if (!peer->isWritable())
                    return;
                const QByteArray startdtCon = QByteArray::fromHex("68040B000000");
                if (peer->state() == QAbstractSocket::ConnectedState)
                    peer->write(startdtCon);
            }
        });
    });

    Iec104Client client;
    client.setAsduAddr(1);
    Sink sink;
    QObject::connect(&client, &Iec104Client::yxDataReceived, [&](quint32 ioa, bool v, quint8, const QDateTime &) {
        sink.yx.append({ioa, v});
    });
    QObject::connect(&client, &Iec104Client::ycDataReceived, [&](quint32 ioa, float v, quint8, const QDateTime &) {
        sink.yc.append({ioa, v});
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
    {
        QByteArray obj = ioa24(0x123456) + QByteArray(1, 1) + QByteArray(1, 0x00);
        peer->write(makeIFrame(M_SP_NA_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 2. 双点遥信（TI=3）：DPI=2（合）----
    {
        QByteArray obj = ioa24(5) + QByteArray(1, 2) + QByteArray(1, 0x00);
        peer->write(makeIFrame(M_DP_NA_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 3. 双点遥信（TI=3）：DPI=1（分）----
    {
        QByteArray obj = ioa24(6) + QByteArray(1, 1) + QByteArray(1, 0x00);
        peer->write(makeIFrame(M_DP_NA_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 4. 单点遥信带时标（TI=30）----
    {
        QByteArray obj = ioa24(9) + QByteArray(1, 0) + QByteArray(1, 0x00) + cp56();
        peer->write(makeIFrame(M_SP_TB_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 5. M_ME_NA_1（TI=9）无品质字节：NVA=0x4000（16384）----
    {
        QByteArray obj = ioa24(11) + QByteArray(1, 0x00) + QByteArray(1, 0x40);
        peer->write(makeIFrame(M_ME_NA_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 6. M_ME_NC_1（TI=13）短浮点：3.14f ----
    {
        QByteArray obj = ioa24(12) + f32(3.14f) + QByteArray(1, 0x00);
        peer->write(makeIFrame(M_ME_NC_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 7. M_ME_ND_1（TI=12）短浮点带品质：2.5f，品质 0x20 ----
    {
        QByteArray obj = ioa24(13) + f32(2.5f) + QByteArray(1, 0x20);
        peer->write(makeIFrame(M_ME_ND_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 8. M_ME_TF_1（TI=36）短浮点带时标：1.5f ----
    {
        QByteArray obj = ioa24(14) + f32(1.5f) + QByteArray(1, 0x00) + cp56();
        peer->write(makeIFrame(M_ME_TF_1, 1, COT_SPONT, 1, obj));
    }
    // ---- 9. M_ME_TD_1（TI=34）归一化带时标：NVA=0x2000 ----
    {
        QByteArray obj = ioa24(15) + QByteArray(1, 0x00) + QByteArray(1, 0x20) + QByteArray(1, 0x00) + cp56();
        peer->write(makeIFrame(M_ME_TD_1, 1, COT_SPONT, 1, obj));
    }
    spin(300);

    CHECK(sink.yx.size() == 4, "遥信共收到 4 条（单点/双点x2/带时标）");
    if (sink.yx.size() == 4) {
        CHECK(sink.yx[0].first == 0x123456 && sink.yx[0].second == true, "单点遥信 IOA=0x123456 值=1");
        CHECK(sink.yx[1].first == 5 && sink.yx[1].second == true, "双点遥信 DPI=2 → 合");
        CHECK(sink.yx[2].first == 6 && sink.yx[2].second == false, "双点遥信 DPI=1 → 分");
        CHECK(sink.yx[3].first == 9 && sink.yx[3].second == false, "单点带时标 IOA=9");
    }
    CHECK(sink.yc.size() == 5, "遥测共收到 5 条（TI=9/13/12/36/34）");
    if (sink.yc.size() == 5) {
        CHECK(sink.yc[0].first == 11 && std::fabs(sink.yc[0].second - 16384.0f / 32767.0f) < 1e-5f,
              "TI=9 归一化无品质解析正确");
        CHECK(sink.yc[1].first == 12 && std::fabs(sink.yc[1].second - 3.14f) < 1e-5f, "TI=13 短浮点解析正确");
        CHECK(sink.yc[2].first == 13 && std::fabs(sink.yc[2].second - 2.5f) < 1e-5f, "TI=12 短浮点带品质解析正确");
        CHECK(sink.yc[3].first == 14 && std::fabs(sink.yc[3].second - 1.5f) < 1e-5f, "TI=36 短浮点带时标解析正确");
        CHECK(sink.yc[4].first == 15 && std::fabs(sink.yc[4].second - 8192.0f / 32767.0f) < 1e-5f,
              "TI=34 归一化带时标解析正确");
    }

    // ---- 10. 公共地址不匹配（CA=2 ≠ 1）应被丢弃 ----
    {
        QByteArray obj = ioa24(0x555555) + QByteArray(1, 1) + QByteArray(1, 0x00);
        peer->write(makeIFrame(M_SP_NA_1, 1, COT_SPONT, 2, obj));
        spin(200);
    }
    CHECK(sink.yx.size() == 4, "公共地址不匹配的 ASDU 被丢弃（遥信条数不变）");
    bool asduDropped = false;
    for (const QString &e : sink.events)
        if (e.contains("公共地址不匹配"))
            asduDropped = true;
    CHECK(asduDropped, "丢弃事件已记录到日志");

    // ---- 11. 遥调肯定确认：先发送预置命令，再收到肯定确认（TI=50, COT=7）----
    client.sendSetpointCommand(0x070809, 5.0f, true);
    spin(50);
    sink.cmd.clear();
    {
        QByteArray obj = ioa24(0x070809) + QByteArray(1, 0x01) + f32(5.0f) + QByteArray(1, 0x00);
        peer->write(makeIFrame(C_SE_NC_1, 1, COT_ACT_CON, 1, obj));
        spin(200);
    }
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
    {
        QByteArray obj = ioa24(0x070809) + QByteArray(1, 0x01) + f32(5.0f) + QByteArray(1, 0x00);
        peer->write(makeIFrame(C_SE_NC_1, 1, static_cast<quint8>(COT_ACT_CON | 0x40), 1, obj));
        spin(200);
    }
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
    peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030405) + QByteArray(1, 0x11)));
    spin(100);
    client.sendRemoteExecute(0x030405, false);  // 执行
    spin(50);
    peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030405) + QByteArray(1, 0x10)));
    spin(100);
    client.sendSetpointCommand(0x070809, 5.0f, true);  // 遥调预置
    spin(50);
    peer->write(makeIFrame(C_SE_NC_1, 1, COT_ACT_CON, 1,
                           ioa24(0x070809) + QByteArray(1, 0x01) + f32(5.0f) + QByteArray(1, 0x00)));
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

    // ---- 14. 南网格式 SCO/SEP：S/E 用 bit7 ----
    client.setCommandFormat(Iec104Client::CmdFormatNARI);
    client.sendRemoteSelect(0x030406, true);    // 控合选择
    spin(50);
    if (findSentByte(sink.sent, C_SC_NA_1, 0x030406, &b))
        CHECK(b == 0xA0, "南网格式遥控选择：SCO=0xA0（DCS合+S/E bit7）");
    else
        CHECK(false, "南网格式遥控选择：未找到发送帧");
    peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1,
                           ioa24(0x030406) + QByteArray(1, static_cast<char>(0xA0))));
    spin(100);
    client.sendRemoteExecute(0x030406, true);   // 控合执行
    spin(50);
    if (findSentByte(sink.sent, C_SC_NA_1, 0x030406, &b))
        CHECK(b == 0x20, "南网格式遥控执行：SCO=0x20（S/E bit7 清 0）");
    else
        CHECK(false, "南网格式遥控执行：未找到发送帧");
    peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030406) + QByteArray(1, 0x20)));
    spin(100);
    client.sendSetpointCommand(0x07080A, 5.0f, true);  // 遥调预置
    spin(50);
    if (findSentByte(sink.sent, C_SE_NC_1, 0x07080A, &b))
        CHECK(b == 0x80, "南网格式遥调预置：SEP=0x80（S/E bit7）");
    else
        CHECK(false, "南网格式遥调预置：未找到发送帧");
    peer->write(makeIFrame(C_SE_NC_1, 1, COT_ACT_CON, 1,
                           ioa24(0x07080A) + QByteArray(1, static_cast<char>(0x80))
                           + f32(5.0f) + QByteArray(1, 0x00)));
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
    peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030407) + QByteArray(1, 0x21)));
    spin(100);
    const bool exeSent2 = anySentByte(sink.sent, C_SC_NA_1, 0x030407,
        [](quint8 byte) { return (byte & 0x01) == 0x00; });
    CHECK(exeSent2, "串联命令：选择确认后自动发送执行帧");
    peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030407) + QByteArray(1, 0x20)));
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
    peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, ioa24(0x030408) + QByteArray(1, 0x11)));
    spin(100);
    client.setCommandTimeoutMs(5000);

    // ---- 17. 杂散确认（无待确认命令）仅记录日志，不触发 commandFinished ----
    sink.cmd.clear();
    {
        QByteArray obj = ioa24(0xFFFF01) + QByteArray(1, 0x11);
        peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, obj));
        spin(200);
    }
    CHECK(sink.cmd.isEmpty(), "杂散确认不触发 commandFinished");
    bool strayLogged = false;
    for (const QString &e : sink.events)
        if (e.contains("无待确认命令")) strayLogged = true;
    CHECK(strayLogged, "杂散确认已记录到事件");

    // ---- 18. 遥控激活确认事件（TI=45, COT=7）----
    {
        client.sendRemoteSelect(0x030409, true);
        spin(50);
        sink.cmd.clear();
        QByteArray obj = ioa24(0x030409) + QByteArray(1, 0x11);
        peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, obj));
        spin(200);
    }
    bool rcConfirmed = false;
    for (const QString &e : sink.events)
        if (e.contains("遥控") && e.contains("肯定"))
            rcConfirmed = true;
    CHECK(sink.cmd.size() == 1 && sink.cmd[0].ok, "遥控肯定确认 → commandFinished ok=true");
    CHECK(rcConfirmed, "遥控肯定确认事件已记录");

    std::printf("\n%s\n", g_failures == 0 ? "ALL PASS" : "HAS FAILURES");
    return g_failures == 0 ? 0 : 1;
}
