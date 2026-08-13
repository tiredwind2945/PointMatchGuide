// IEC 103 冒烟测试（控制台程序，不依赖 GUI）
//
// 覆盖内容：
//   1. FT1.2 固定帧解析（10 C A CS 16）
//   2. FT1.2 可变帧解析（68 L L 68 C A ASDU CS 16）与校验码
//   3. 校验码错误重同步 / 粘包 / 半包续传
//   4. 帧构造工具（buildFixedFrame/buildVariableFrame）往返校验
//   5. ASDU 解码：测量值(Type3)/状态量(Type4)/事件(Type5)/对时(Type2)/报文(Type1)
//   6. 通用分类数据（Type6，GIN + 短浮点）
//   7. 解析门面：FT1.2 → ASDU → 点表匹配 → 统一点模型（倍率/单位应用）
//   8. 模拟器：轮询应答 / 保护动作自发上送事件
#include <QtCore/QCoreApplication>
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QStringList>
#include <QtCore/QVector>

#include "iec103/iec103asdu.h"
#include "iec103/iec103defs.h"
#include "iec103/iec103ft12.h"
#include "iec103/iec103parser.h"
#include "iec103/iec103point.h"
#include "iec103/iec103simulator.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int g_failures = 0;

#define CHECK(cond, msg)                                                             \
    do {                                                                             \
        if (cond) std::printf("OK:   %s\n", msg);                                    \
        else { std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
               ++g_failures; }                                                       \
    } while (0)

// ====================================================================
// 帧构造辅助（手工拼字节，避免与被测代码同源）
// ====================================================================

// 手工构造可变帧：68 L L 68 C A asdu CS 16
static QByteArray rawVariableFrame(quint8 ctrl, quint8 addr, const QByteArray &asdu)
{
    QByteArray frame;
    frame.append(char(0x68));
    frame.append(char(asdu.size() + 2));
    frame.append(char(asdu.size() + 2));
    frame.append(char(0x68));
    frame.append(char(ctrl));
    frame.append(char(addr));
    frame.append(asdu);
    quint32 sum = ctrl + addr;
    for (const char ch : asdu)
        sum += static_cast<quint8>(ch);
    frame.append(char(sum & 0xFF));
    frame.append(char(0x16));
    return frame;
}

// 手工构造固定帧：10 C A CS 16
static QByteArray rawFixedFrame(quint8 ctrl, quint8 addr)
{
    QByteArray frame;
    frame.append(char(0x10));
    frame.append(char(ctrl));
    frame.append(char(addr));
    frame.append(char((ctrl + addr) & 0xFF));
    frame.append(char(0x16));
    return frame;
}

// ASDU 头（TI VSQ COT CA）+ 对象字节
static QByteArray makeAsdu(quint8 typeId, quint8 vsq, quint8 cot, quint8 ca,
                           const QByteArray &objects)
{
    QByteArray a;
    a.append(char(typeId));
    a.append(char(vsq));
    a.append(char(cot));
    a.append(char(ca));
    a.append(objects);
    return a;
}

// 16 位小端 NVA
static QByteArray nva(qint16 v)
{
    QByteArray b;
    b.append(char(v & 0xFF));
    b.append(char((v >> 8) & 0xFF));
    return b;
}

// ====================================================================
// Qt 5.15 的 QByteArray 没有 operator<<（仅 QDataStream 版本），
// 这里为本测试补充按值传递的 << 重载，支持 QByteArray() << char << qba 链式拼接。
// ====================================================================
static QByteArray operator<<(QByteArray ba, char c)
{
    ba.append(c);
    return ba;
}

static QByteArray operator<<(QByteArray ba, const QByteArray &other)
{
    ba.append(other);
    return ba;
}

// ====================================================================
// 测试 1：FT1.2 固定帧
// ====================================================================
static void testFixedFrame()
{
    std::printf("--- FT1.2 固定帧 ---\n");
    Iec103Ft12Parser parser;
    QVector<Iec103Frame> got;
    QStringList errs;
    QObject::connect(&parser, &Iec103Ft12Parser::frameReceived,
                     [&](const Iec103Frame &f) { got.append(f); });
    QObject::connect(&parser, &Iec103Ft12Parser::parseError,
                     [&](const QString &m) { errs << m; });

    parser.appendData(rawFixedFrame(0x40, 0x09));   // 复位链路
    CHECK(got.size() == 1, "固定帧解析出一帧");
    CHECK(got.size() == 1 && got[0].fixed, "固定帧类型标记正确");
    CHECK(got.size() == 1 && got[0].control == 0x40 && got[0].address == 0x09,
          "固定帧控制域/地址域正确");
    CHECK(errs.isEmpty(), "固定帧无误报");

    // 错误校验码：应报错并重同步丢弃该字节
    QByteArray bad = rawFixedFrame(0x40, 0x09);
    bad[3] = char(0x00);   // 改坏校验码
    parser.appendData(bad);
    // 校验失败后按字节逐位重同步，每丢弃一个字节会报告一次解析错误，
    // 因此只需验证至少报告了一次校验失败
    CHECK(errs.size() >= 1 && errs.first().contains("校验"), "校验失败触发错误");
}

// ====================================================================
// 测试 2：FT1.2 可变帧 + 校验
// ====================================================================
static void testVariableFrame()
{
    std::printf("--- FT1.2 可变帧 ---\n");
    Iec103Ft12Parser parser;
    QVector<Iec103Frame> got;
    QObject::connect(&parser, &Iec103Ft12Parser::frameReceived,
                     [&](const Iec103Frame &f) { got.append(f); });

    // 测量值 ASDU：Type3 COT=5(请求) CA=1 FUN=32 INF=1 NVA=4096
    const QByteArray asdu = makeAsdu(TYP_MEASURED, 1, COT_REQUEST, 1,
                                     QByteArray() << char(32) << char(1) << nva(4096));
    parser.appendData(rawVariableFrame(0x08, 0x01, asdu));
    CHECK(got.size() == 1, "可变帧解析出一帧");
    CHECK(got.size() == 1 && !got[0].fixed, "可变帧类型标记正确");
    CHECK(got.size() == 1 && got[0].control == 0x08 && got[0].address == 0x01,
          "可变帧控制域/地址域正确");
    CHECK(got.size() == 1 && got[0].asdu == asdu, "ASDU 内容一致");

    // 帧构造往返：buildVariableFrame 输出再解析应还原
    const QByteArray built = Iec103Ft12Parser::buildVariableFrame(0x08, 0x01, asdu);
    Iec103Ft12Parser parser2;
    QVector<Iec103Frame> got2;
    QObject::connect(&parser2, &Iec103Ft12Parser::frameReceived,
                     [&](const Iec103Frame &f) { got2.append(f); });
    parser2.appendData(built);
    CHECK(got2.size() == 1 && got2[0].asdu == asdu, "buildVariableFrame 往返一致");
}

// ====================================================================
// 测试 3：粘包 / 半包 / 噪声重同步
// ====================================================================
static void testPacketStream()
{
    std::printf("--- 粘包/半包/噪声 ---\n");
    Iec103Ft12Parser parser;
    QVector<Iec103Frame> got;
    QStringList errs;
    QObject::connect(&parser, &Iec103Ft12Parser::frameReceived,
                     [&](const Iec103Frame &f) { got.append(f); });
    QObject::connect(&parser, &Iec103Ft12Parser::parseError,
                     [&](const QString &m) { errs << m; });

    const QByteArray f1 = rawFixedFrame(0x4C, 0x01);   // 主站轮询
    const QByteArray f2 = rawVariableFrame(0x08, 0x01,
                          makeAsdu(TYP_STATUS, 1, COT_SPONTANEOUS, 1,
                                   QByteArray() << char(48) << char(2) << char(1)));

    // 粘包：两帧一次喂入
    parser.appendData(f1 + f2);
    CHECK(got.size() == 2, "粘包解析出两帧");

    // 半包：先喂前半，再喂剩余
    Iec103Ft12Parser parser3;
    QVector<Iec103Frame> got3;
    QObject::connect(&parser3, &Iec103Ft12Parser::frameReceived,
                     [&](const Iec103Frame &f) { got3.append(f); });
    const QByteArray half1 = f2.left(5);
    const QByteArray half2 = f2.mid(5);
    parser3.appendData(half1);
    CHECK(got3.isEmpty(), "半包时不触发帧");
    parser3.appendData(half2);
    CHECK(got3.size() == 1, "半包补全后成帧");

    // 噪声重同步：噪声字节 + 合法帧
    Iec103Ft12Parser parser4;
    QVector<Iec103Frame> got4;
    QObject::connect(&parser4, &Iec103Ft12Parser::frameReceived,
                     [&](const Iec103Frame &f) { got4.append(f); });
    parser4.appendData(QByteArray("\x55\xAA") + f1);
    CHECK(got4.size() == 1, "噪声字节重同步后正常成帧");
}

// ====================================================================
// 测试 4：ASDU 解码（测量/状态/事件/对时/报文）
// ====================================================================
static void testAsduDecode()
{
    std::printf("--- ASDU 解码 ---\n");

    // 测量值：FUN=32 INF=1 NVA=4096
    const QByteArray aMeas = makeAsdu(TYP_MEASURED, 1, COT_REQUEST, 1,
                                      QByteArray() << char(32) << char(1) << nva(4096));
    Iec103Asdu r1 = Iec103AsduDecoder::decode(aMeas);
    CHECK(r1.valid && r1.header.typeId == TYP_MEASURED, "测量值 ASDU 有效");
    CHECK(r1.valid && r1.objects.size() == 1, "测量值对象数正确");
    CHECK(r1.valid && r1.objects[0].fun == 32 && r1.objects[0].inf == 1,
          "测量值 FUN/INF 正确");
    CHECK(r1.valid && r1.objects[0].value.number == 4096.0, "测量值解码正确");

    // 状态量：FUN=48 INF=2 SPI=1
    const QByteArray aStatus = makeAsdu(TYP_STATUS, 1, COT_SPONTANEOUS, 1,
                                        QByteArray() << char(48) << char(2) << char(1));
    Iec103Asdu r2 = Iec103AsduDecoder::decode(aStatus);
    CHECK(r2.valid && r2.objects[0].value.boolean == true, "状态量合位解码正确");

    // 事件：FUN=48 INF=3 值=1 CP24=F4 01 1E（500ms / 30 分）
    const QByteArray evTime = QByteArray("\xF4\x01\x1E");
    const QByteArray aEvent = makeAsdu(TYP_EVENT, 1, COT_SPONTANEOUS, 1,
                                       QByteArray() << char(48) << char(3) << char(1) << evTime);
    Iec103Asdu r3 = Iec103AsduDecoder::decode(aEvent);
    CHECK(r3.valid && r3.objects[0].value.boolean == true, "事件值解码正确");
    CHECK(r3.valid && r3.objects[0].time.isValid(), "事件时标有效");
    CHECK(r3.valid && r3.objects[0].time.time().minute() == 30, "事件时标分钟正确");

    // 对时：FUN=240 INF=2 CP24=F4 01 1E
    const QByteArray aSync = makeAsdu(TYP_TIME_SYNC, 1, COT_ACTIVATION, 1,
                                      QByteArray() << char(FUN_SYSTEM) << char(INF_SYS_CLOCK) << evTime);
    Iec103Asdu r4 = Iec103AsduDecoder::decode(aSync);
    CHECK(r4.valid && r4.objects[0].time.isValid(), "对时时标有效");

    // 报文：FUN=240 INF=0 CP24
    const QByteArray aMsg = makeAsdu(TYP_TIME_TAGGED, 1, COT_SPONTANEOUS, 1,
                                     QByteArray() << char(FUN_SYSTEM) << char(INF_SYS_INIT) << evTime);
    Iec103Asdu r5 = Iec103AsduDecoder::decode(aMsg);
    CHECK(r5.valid && r5.objects[0].value.type == Iec103ObjectType::Message,
          "报文对象类型正确");

    // 通用分类数据：FUN=254 INF=1 GIN(1,2) TYP=3 float=12.5
    QByteArray gin;
    gin.append(char(1)).append(char(0)).append(char(2)).append(char(0));
    QByteArray flt;
    {
        float v = 12.5f;
        quint32 raw;
        memcpy(&raw, &v, 4);
        flt.append(char(raw & 0xFF)).append(char((raw >> 8) & 0xFF))
           .append(char((raw >> 16) & 0xFF)).append(char((raw >> 24) & 0xFF));
    }
    const QByteArray aGen = makeAsdu(TYP_GENERIC_DATA, 1, COT_REQUEST, 1,
                                     QByteArray() << char(FUN_GENERIC) << char(1)
                                                  << gin << char(GEN_TYP_FLOAT) << flt);
    Iec103Asdu r6 = Iec103AsduDecoder::decode(aGen);
    CHECK(r6.valid && r6.objects.size() == 1, "通用分类对象数正确");
    CHECK(r6.valid && std::fabs(r6.objects[0].value.number - 12.5) < 0.001,
          "通用分类短浮点解码正确");
}

// ====================================================================
// 测试 5：解析门面 → 点表匹配 → 统一点模型
// ====================================================================
static void testParserFacade()
{
    std::printf("--- 解析门面/点表匹配 ---\n");

    Iec103PointTable table;
    Iec103Point m;
    m.fun = 32; m.inf = 1; m.name = QStringLiteral("电流A");
    m.type = PointType::YC; m.unit = QStringLiteral("A"); m.scale = 0.1;
    table.addPoint(m);
    Iec103Point s;
    s.fun = 48; s.inf = 2; s.name = QStringLiteral("断路器");
    s.type = PointType::YX;
    table.addPoint(s);

    Iec103Parser parser;
    parser.setPointTable(table);
    QVector<DevicePoint> pts;
    QObject::connect(&parser, &Iec103Parser::pointValueUpdated,
                     [&](const DevicePoint &dp) { pts.append(dp); });

    // 测量帧：4096 × 0.1 = 409.600 A
    const QByteArray aMeas = makeAsdu(TYP_MEASURED, 1, COT_REQUEST, 1,
                                      QByteArray() << char(32) << char(1) << nva(4096));
    parser.appendData(rawVariableFrame(0x08, 0x01, aMeas));
    CHECK(pts.size() == 1, "测量帧产生一个点");
    if (pts.size() == 1) {
        CHECK(pts[0].protocol == "IEC103", "协议标识正确");
        CHECK(pts[0].address == "32:1", "地址为 FUN:INF");
        CHECK(pts[0].name == "电流A", "点表名称应用正确");
        CHECK(pts[0].value == "409.600 A", "倍率换算 + 单位正确");
        CHECK(pts[0].pointType == PointType::YC, "点类型为遥测");
    }

    // 状态帧
    pts.clear();
    const QByteArray aStatus = makeAsdu(TYP_STATUS, 1, COT_SPONTANEOUS, 1,
                                        QByteArray() << char(48) << char(2) << char(1));
    parser.appendData(rawVariableFrame(0x08, 0x01, aStatus));
    CHECK(pts.size() == 1 && pts[0].value == "合", "状态点值=合");
    CHECK(pts.size() == 1 && pts[0].pointType == PointType::YX, "状态点类型为遥信");

    // 地址校验：期望地址 1，收到地址 2 的帧应丢弃
    pts.clear();
    Iec103Parser parserAddr;
    parserAddr.setExpectedAddress(1);
    QObject::connect(&parserAddr, &Iec103Parser::pointValueUpdated,
                     [&](const DevicePoint &dp) { pts.append(dp); });
    parserAddr.appendData(rawVariableFrame(0x08, 0x02, aMeas));
    CHECK(pts.isEmpty(), "地址不匹配帧被丢弃");
}

// ====================================================================
// 测试 6：模拟器轮询应答 + 保护动作自发事件
// ====================================================================
static void testSimulator()
{
    std::printf("--- 模拟器 ---\n");

    Iec103PointTable table;
    Iec103Point m;
    m.fun = 32; m.inf = 1; m.name = QStringLiteral("电流A");
    m.type = PointType::YC; m.unit = QStringLiteral("A"); m.scale = 0.1;
    table.addPoint(m);
    Iec103Point s;
    s.fun = 48; s.inf = 2; s.name = QStringLiteral("断路器");
    s.type = PointType::YX;
    table.addPoint(s);

    Iec103Simulator sim;
    sim.setAddress(1);
    sim.setPointTable(table);
    QVector<QByteArray> out;
    QObject::connect(&sim, &Iec103Simulator::frameToSend,
                     [&](const QByteArray &f) { out.append(f); });

    // 主站轮询（固定帧 FC=3）→ 模拟器回测量数据帧
    out.clear();
    sim.feedFrame(Iec103Frame{true, 0x4C, 0x01, {}});
    CHECK(out.size() == 1, "轮询产生一帧应答");
    if (out.size() == 1) {
        // 回放应答帧，验证内容为测量值 ASDU
        Iec103Ft12Parser echo;
        QVector<Iec103Frame> frames;
        QObject::connect(&echo, &Iec103Ft12Parser::frameReceived,
                         [&](const Iec103Frame &f) { frames.append(f); });
        echo.appendData(out[0]);
        CHECK(frames.size() == 1 && !frames[0].asdu.isEmpty(), "应答帧可解析");
        if (frames.size() == 1) {
            const Iec103Asdu a = Iec103AsduDecoder::decode(frames[0].asdu);
            CHECK(a.valid && a.header.typeId == TYP_MEASURED, "应答为测量值 ASDU");
            CHECK(a.valid && a.objects.size() == 1 && a.objects[0].fun == 32,
                  "应答包含测量对象 FUN=32");
        }
    }

    // 修改测量值后轮询应回送新值
    out.clear();
    sim.setMeasuredValue(32, 1, 8000);
    sim.feedFrame(Iec103Frame{true, 0x4C, 0x01, {}});
    if (out.size() == 1) {
        Iec103Ft12Parser echo;
        QVector<Iec103Frame> frames;
        QObject::connect(&echo, &Iec103Ft12Parser::frameReceived,
                         [&](const Iec103Frame &f) { frames.append(f); });
        echo.appendData(out[0]);
        if (frames.size() == 1) {
            const Iec103Asdu a = Iec103AsduDecoder::decode(frames[0].asdu);
            CHECK(a.valid && a.objects[0].value.number == 8000.0, "修改后的测量值回送正确");
        }
    }

    // 模拟保护动作 → 自发上送事件帧
    out.clear();
    sim.simulateProtectionAction(48, 2, true);
    CHECK(out.size() >= 1, "保护动作产生自发事件帧");
    if (!out.isEmpty()) {
        Iec103Ft12Parser echo;
        QVector<Iec103Frame> frames;
        QObject::connect(&echo, &Iec103Ft12Parser::frameReceived,
                         [&](const Iec103Frame &f) { frames.append(f); });
        echo.appendData(out[0]);
        if (frames.size() == 1) {
            const Iec103Asdu a = Iec103AsduDecoder::decode(frames[0].asdu);
            CHECK(a.valid && a.header.typeId == TYP_EVENT, "自发帧为事件 ASDU");
            CHECK(a.valid && a.objects.size() == 1 && a.objects[0].value.boolean == true,
                  "事件值=动作");
        }
    }
}

// ====================================================================
// 测试 7：帧构造工具往返 + 固定帧构建
// ====================================================================
static void testBuilders()
{
    std::printf("--- 帧构造工具 ---\n");

    const QByteArray fixed = Iec103Ft12Parser::buildFixedFrame(0x49, 0x01);
    CHECK(fixed.size() == 5 && static_cast<quint8>(fixed[0]) == 0x10
          && static_cast<quint8>(fixed[4]) == 0x16, "固定帧结构正确");

    const QByteArray asdu = makeAsdu(TYP_STATUS, 1, COT_SPONTANEOUS, 1,
                                     QByteArray() << char(48) << char(2) << char(1));
    const QByteArray vf = Iec103Ft12Parser::buildVariableFrame(0x08, 0x01, asdu);
    CHECK(static_cast<quint8>(vf[1]) == asdu.size() + 2
          && static_cast<quint8>(vf[2]) == asdu.size() + 2, "可变帧长度正确");
    // 校验码 = (C+A+sum(asdu)) mod 256
    quint32 sum = 0x08 + 0x01;
    for (const char ch : asdu)
        sum += static_cast<quint8>(ch);
    CHECK(static_cast<quint8>(vf[vf.size() - 2]) == static_cast<quint8>(sum & 0xFF),
          "可变帧校验码正确");
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    testFixedFrame();
    testVariableFrame();
    testPacketStream();
    testAsduDecode();
    testParserFacade();
    testSimulator();
    testBuilders();

    std::printf("\n%s: %s\n", (g_failures == 0 ? "PASS" : "FAIL"),
                (g_failures == 0 ? "全部用例通过" : QString("失败 %1 项").arg(g_failures).toUtf8().constData()));
    return g_failures == 0 ? 0 : 1;
}
