// IEC 104 客户端冒烟测试（控制台程序，不依赖 GUI）
// 覆盖 6 类真实缺陷的回归验证：
//   1. TI 表（30/3/12/13/34/35/36）解析
//   2. 遥控/遥调激活确认 COT P/N 位（否定不再当成功）
//   3. 公共地址（ASDU）校验
//   4. 遥调（C_SE_NC_1）确认信号
//   5. 发送侧 24 位 IOA 编码
//   6. M_ME_NA_1（TI=9）无品质字节解析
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

struct Sink {
    QList<QPair<quint32, bool>> yx;
    QList<QPair<quint32, float>> yc;
    QList<QPair<quint8, bool>> setpoint;
    QStringList events;
    QList<QByteArray> sent;
};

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
    QObject::connect(&client, &Iec104Client::setpointConfirmReceived, [&](quint8 t, bool ok) {
        sink.setpoint.append({t, ok});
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

    // ---- 11. 遥调肯定确认（TI=50, COT=7）----
    {
        QByteArray obj = ioa24(0) + QByteArray(1, 0) + f32(5.0f) + QByteArray(1, 0x00);
        peer->write(makeIFrame(C_SE_NC_1, 1, COT_ACT_CON, 1, obj));
        spin(200);
    }
    // ---- 12. 遥调否定确认（TI=50, COT=0x47：P/N=1）----
    {
        QByteArray obj = ioa24(0) + QByteArray(1, 0) + f32(5.0f) + QByteArray(1, 0x00);
        peer->write(makeIFrame(C_SE_NC_1, 1, static_cast<quint8>(COT_ACT_CON | 0x40), 1, obj));
        spin(200);
    }
    CHECK(sink.setpoint.size() == 2, "遥调确认收到 2 条");
    if (sink.setpoint.size() == 2) {
        CHECK(sink.setpoint[0].first == C_SE_NC_1 && sink.setpoint[0].second == true,
              "遥调肯定确认（P/N=0）→ ok=true");
        CHECK(sink.setpoint[1].first == C_SE_NC_1 && sink.setpoint[1].second == false,
              "遥调否定确认（P/N=1）→ ok=false");
    }

    // ---- 13. 发送侧：24 位 IOA 编码 + 类型/公共地址 ----
    client.sendYX(0x010203, true);
    client.sendYC(0x010204, 1.0f);
    client.sendRemoteSelect(0x030405, true);
    client.sendRemoteExecute(0x030405, false);
    client.sendSetpointCommand(0x070809, 5.0f, true);
    spin(200);

    auto asduOf = [](const QByteArray &apdu) -> QByteArray {
        return apdu.mid(6);
    };
    bool yxOk = false, ycOk = false, selectOk = false, execOk = false, setptOk = false;
    for (const QByteArray &raw : sink.sent) {
        if (raw.size() < 6) continue;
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
        if (ti == C_SC_NA_1 && ioa == 0x030405 && (a.at(9) & 0x01) == 0x01) selectOk = true;   // S/E=1 选择
        if (ti == C_SC_NA_1 && ioa == 0x030405 && (a.at(9) & 0x01) == 0x00) execOk = true;    // S/E=0 执行
        if (ti == C_SE_NC_1 && ioa == 0x070809 && (a.at(9) & 0x01) == 0x01) setptOk = true;   // S/E=1 预置
    }
    CHECK(yxOk, "发送遥信：TI=1、IOA=0x010203（24 位）、CA=1");
    CHECK(ycOk, "发送遥测：TI=13、IOA=0x010204（24 位）、CA=1");
    CHECK(selectOk, "发送遥控选择：SCO S/E=1");
    CHECK(execOk, "发送遥控执行：SCO S/E=0");
    CHECK(setptOk, "发送遥调预置：SEP S/E=1、IOA=0x070809");

    // ---- 14. 遥控激活确认事件（TI=45, COT=7）----
    {
        QByteArray obj = ioa24(1) + QByteArray(1, 0x11);
        peer->write(makeIFrame(C_SC_NA_1, 1, COT_ACT_CON, 1, obj));
        spin(200);
    }
    bool rcConfirmed = false;
    for (const QString &e : sink.events)
        if (e.contains("遥控") && e.contains("肯定"))
            rcConfirmed = true;
    CHECK(rcConfirmed, "遥控肯定确认事件已记录");

    std::printf("\n%s\n", g_failures == 0 ? "ALL PASS" : "HAS FAILURES");
    return g_failures == 0 ? 0 : 1;
}
