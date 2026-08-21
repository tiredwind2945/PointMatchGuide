// IEC 61850 移植内核冒烟测试（完整 OSI 握手 + MMS 服务，可独立运行）
//
// 用法：pmg_61850_smoke [SCD文件] [端口]
//   默认端口 1102；SCD 可选（空则启动空服务）。
//
// 验证链路（对齐 MMSLite lean 栈的完整 OSI 映射）：
//   1) TCP + COTP CR → CC（RFC 1006 传输层）
//   2) COSP 会话层 CONNECT(0D) → ACCEPT(0E)
//   3) COPP 表示层 CP(31) → CPA(12)，内含 ACSE AARQ → AARE（含 MMS Initiate A9）
//   4) MMS GetNameList（VMD 域列表）→ 确认响应，解析返回的域名称
// 退出码：0=全部通过 1=传输/超时 2=服务启动失败 3=关联失败 4=GetNameList 失败

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QTcpSocket>
#include <QTimer>
#include <QtDebug>

#include "iec61850/ported61850server.h"
#include "iec61850/iec61850client.h"
#include "p61850handler.h"

namespace {

// 落盘日志（部分环境下控制台输出不可见，结果以文件为准）
void logToFile(const QString &msg)
{
    QFile f(QCoreApplication::applicationDirPath() + "/pmg_smoke.log");
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        f.write(msg.toUtf8());
        f.write("\n");
    }
}

// ---- BER 工具 ----
QByteArray berLen(int len)
{
    QByteArray out;
    if (len <= 127) {
        out.append(char(len));
    } else if (len <= 0xFF) {
        out.append(char(0x81));
        out.append(char(len));
    } else {
        out.append(char(0x82));
        out.append(char((len >> 8) & 0xFF));
        out.append(char(len & 0xFF));
    }
    return out;
}

QByteArray tlv(quint8 tag, const QByteArray &content)
{
    QByteArray out;
    out.append(char(tag));
    out.append(berLen(content.size()));
    out.append(content);
    return out;
}

// COSP 长度编码：≤254 单字节，否则 0xFF + 2 字节
QByteArray cospLen(int len)
{
    QByteArray out;
    if (len <= 254) {
        out.append(char(len));
    } else {
        out.append(char(0xFF));
        out.append(char((len >> 8) & 0xFF));
        out.append(char(len & 0xFF));
    }
    return out;
}

// TPKT + COTP DT 封装
QByteArray tpktData(const QByteArray &payload)
{
    QByteArray cotp;
    cotp.append(char(0x02));   // LI
    cotp.append(char(0xF0));   // DT
    cotp.append(char(0x80));   // EOT=1, TPDU-NR=0
    cotp.append(payload);

    QByteArray tpkt;
    tpkt.append(char(0x03));
    tpkt.append(char(0x00));
    tpkt.append(char((4 + cotp.size()) >> 8));
    tpkt.append(char((4 + cotp.size()) & 0xFF));
    tpkt.append(cotp);
    return tpkt;
}

// ---- 报文构造 ----

// ACSE AARQ + MMS Initiate-RequestPDU
QByteArray buildAarq()
{
    QByteArray mmsDetail;
    mmsDetail.append(QByteArray::fromHex("80020001"));                  // [0] version=1 (16位)
    mmsDetail.append(QByteArray::fromHex("8103050000"));                // [1] parameterCBB 11位
    mmsDetail.append(QByteArray::fromHex("820c03ffffffffffffffffffffff")); // [2] servicesCBB 85位
    const QByteArray initDetail = tlv(0xA4, mmsDetail);   // [4] 为构造标签（SEQUENCE）

    QByteArray initBody;
    // 注意：MMSLite 解码器不接受 localDetailCalling，首个字段就是 [0]
    initBody.append(tlv(0x80, QByteArray::fromHex("00fa00")));  // [0] maxMmsPduSize=64000(原始INTEGER)
    initBody.append(tlv(0x81, QByteArray::fromHex("05")));      // [1] maxServOutstandingCalling=5
    initBody.append(tlv(0x82, QByteArray::fromHex("05")));      // [2] maxServOutstandingCalled=5
    initBody.append(tlv(0x83, QByteArray::fromHex("05")));      // [3] nestingLevel=5
    initBody.append(initDetail);                                // [4] mmsInitRequestDetail
    // initiate-RequestPDU [8] IMPLICIT SEQUENCE：内容直接是字段，无 0x30 包装
    const QByteArray mmsInitReq = tlv(0xA8, initBody);

    // EXTERNAL { indirect-reference=3, single-ASN1-type A8 }
    const QByteArray external = tlv(0x28,
        QByteArray::fromHex("020103") + tlv(0xA0, mmsInitReq));

    QByteArray aarqBody;
    aarqBody.append(QByteArray::fromHex("80020780"));                     // [0] protocol-version BIT STRING v1
    aarqBody.append(tlv(0xA1, QByteArray::fromHex("06052b0a030001")));    // [1] MMS 应用上下文 OID
    aarqBody.append(tlv(0xA2, QByteArray::fromHex("06042b4e0f21")));      // [2] called-AP-title
    aarqBody.append(tlv(0xA3, QByteArray::fromHex("020121")));            // [3] called-AE-qualifier(INTEGER 33)
    aarqBody.append(tlv(0xA6, QByteArray::fromHex("06042b4e0f69")));      // [6] calling-AP-title
    aarqBody.append(tlv(0xA7, QByteArray::fromHex("020169")));            // [7] calling-AE-qualifier(INTEGER 105)
    aarqBody.append(tlv(0xBE, external));                                 // [30] user-information

    // ACSE AARQ = [APPLICATION 0] IMPLICIT SEQUENCE：内容直接是各字段，无 0x30 包装
    return tlv(0x60, aarqBody);
}

// COPP CP（表示层连接请求）：mode + 调用/被调 psel + 2 个上下文 + P-User-data(AARQ)
QByteArray buildCp(const QByteArray &aarq)
{
    const QByteArray hcList = QByteArray::fromHex(
        "300f020101060452010001300406025101"
        "3010020103060528ca220201300406025101");

    QByteArray userData;
    userData.append(tlv(0x30,
        QByteArray::fromHex("020101") + tlv(0xA0, aarq)));   // pci=1 在前，single-ASN1-type 在后

    QByteArray inner;
    inner.append(tlv(0x81, QByteArray::fromHex("00000001")));   // calling psel
    inner.append(tlv(0x82, QByteArray::fromHex("00000001")));   // called psel
    inner.append(tlv(0xA4, hcList));                            // p-context-def-list
    inner.append(QByteArray::fromHex("88020600"));              // presentation-requirements
    inner.append(tlv(0x61, userData));   // P-User-data [APPLICATION 1] = 0x61（非 0xA1）

    QByteArray cp;
    cp.append(QByteArray::fromHex("a003800101"));               // mode normal
    cp.append(tlv(0xA2, inner));                                // enclosed SEQUENCE
    return tlv(0x31, cp);                                       // SET
}

// COSP 会话层 CONNECT：固定块 + 被调 SSEL + 用户数据(CP)
QByteArray buildSessionConnect(const QByteArray &cp)
{
    QByteArray fixed = QByteArray::fromHex("050613010016010214020002");
    QByteArray spdu;
    spdu.append(char(0x0D));                     // COSP_SI_CONNECT
    spdu.append(cospLen(12 + 4 + 2 + cp.size()));  // fixed+ssel+udata头+数据
    spdu.append(fixed);
    // 注意：SSEL PI 码为十进制 51/52（0x33/0x34），不是十六进制 0x51/0x52
    spdu.append(QByteArray::fromHex("34020001")); // called SSEL PI(52)=00 01
    spdu.append(char(0xC1));                     // 用户数据 PGI
    spdu.append(cospLen(cp.size()));
    spdu.append(cp);
    return spdu;
}

// 会话数据：GIVE-TOKEN + DT（对齐 cosp_enc_dt），内含 COPP P-User-data
QByteArray buildSessionData(const QByteArray &coppData)
{
    QByteArray spdu;
    spdu.append(QByteArray::fromHex("01000100"));
    spdu.append(coppData);
    return spdu;
}

// COPP P-User-data：A1 { 30 { A0 { MMS PDU }, 02 01 03 } }
QByteArray buildCoppData(const QByteArray &mmsPdu)
{
    return tlv(0x61, tlv(0x30,
        QByteArray::fromHex("020103") + tlv(0xA0, mmsPdu)));
}

// MMS GetNameList（VMD 域列表）
QByteArray buildGetNameList(int invokeId)
{
    const QByteArray objClass = tlv(0xA0, tlv(0x80, QByteArray::fromHex("09")));  // domain=9
    const QByteArray objScope = tlv(0xA1, tlv(0x80, QByteArray()));
    const QByteArray service  = tlv(0xA1, objClass + objScope);
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

// MMS GetNameList（指定域内的变量列表；域作用域时对象类应为变量(0)）
// afterName 非空时带上 continueAfter[2]（IMPLICIT Identifier，裸字节），
// MMSLite 每页最多 MVL_MAX_GNL_NAMES(100) 个，需翻页取全量。
QByteArray buildGetNameListDom(const QByteArray &domain, int invokeId,
                               const QByteArray &afterName = QByteArray())
{
    const QByteArray objClass = tlv(0xA0, tlv(0x80, QByteArray::fromHex("00")));  // variable=0
    const QByteArray objScope = tlv(0xA1, tlv(0x81, domain));                     // domainSpecific
    QByteArray body = objClass + objScope;
    if (!afterName.isEmpty())
        body += tlv(0x82, afterName);   // continueAfter: Identifier raw bytes
    const QByteArray service  = tlv(0xA1, body);
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

// MMS Read（domainSpecific 单变量）
QByteArray buildRead(const QByteArray &domain, const QByteArray &item, int invokeId)
{
    // IEC 61850 / MMSLite Read 请求结构：
    //   Read[4] { [1] variableAccessSpecification {
    //              [0] listOfVariable { SEQUENCE {
    //                VariableSpecification[0]=ObjectName { domainSpecific[1]{ dom, item } } } } } }
    // ObjectName.domainSpecific [1] 是 IMPLICIT SEQUENCE → 构造标签 0xA1（非 0x81）
    const QByteArray domSpec = tlv(0xA1, tlv(0x1A, domain) + tlv(0x1A, item));
    const QByteArray varSpec = tlv(0xA0, domSpec);      // VariableSpecification name[0] ObjectName
    const QByteArray vaList  = tlv(0x30, varSpec);      // SEQUENCE OF VariableSpecification
    const QByteArray vaSpec  = tlv(0xA1, tlv(0xA0, vaList));  // [1] spec { [0] listOfVariable }
    const QByteArray service = tlv(0xA4, vaSpec);       // Read [4]
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

// MMS Write（domainSpecific 单变量，值 Data 为原始 BER 元素）
// SISCO 编码顺序：先 variableAccessSpecification[0]（目标列表），
// 再 listOfData[0]（SEQUENCE OF Data，只含值，不含每项 varSpec）。
QByteArray buildWrite(const QByteArray &domain, const QByteArray &item,
                      const QByteArray &data, int invokeId)
{
    const QByteArray objName = tlv(0xA1, tlv(0x1A, domain) + tlv(0x1A, item));
    const QByteArray varSpec = tlv(0xA0, objName);       // VariableSpecification name
    const QByteArray spec    = tlv(0xA0, tlv(0x30, varSpec));  // [0] listOfVariable
    const QByteArray service = tlv(0xA5, spec + tlv(0xA0, data));  // Write[5]
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

// MMS FileOpen：BF 48（长格式上下文构造标签 72）{ [0]{ FileName(19) }, [1]{ initPos } }
QByteArray buildFileOpen(const QByteArray &filename, int invokeId)
{
    const QByteArray fname = tlv(0x19, filename);                // GraphicString
    const QByteArray body = tlv(0xA0, fname)
                          + tlv(0x81, QByteArray(4, '\0'));
    const QByteArray service = QByteArray::fromHex("bf 48")
                             + berLen(body.size()) + body;
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

// MMS FileRead：9F 49（长格式上下文原始标签 73）<frsmid i32>
QByteArray buildFileRead(quint32 frsmid, int invokeId)
{
    QByteArray id;
    id.append(char((frsmid >> 24) & 0xFF));
    id.append(char((frsmid >> 16) & 0xFF));
    id.append(char((frsmid >> 8) & 0xFF));
    id.append(char(frsmid & 0xFF));
    const QByteArray service = QByteArray::fromHex("9f 49")
                             + berLen(id.size()) + id;
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

// MMS FileClose：9F 4A（长格式上下文原始标签 74）<frsmid i32>
QByteArray buildFileClose(quint32 frsmid, int invokeId)
{
    QByteArray id;
    id.append(char((frsmid >> 24) & 0xFF));
    id.append(char((frsmid >> 16) & 0xFF));
    id.append(char((frsmid >> 8) & 0xFF));
    id.append(char(frsmid & 0xFF));
    const QByteArray service = QByteArray::fromHex("9f 4a")
                             + berLen(id.size()) + id;
    return tlv(0xA0, tlv(0x02, QByteArray(1, char(invokeId))) + service);
}

// SISCO float Data：[7] 05 08 <IEEE-754 单精度 4 字节大端>
QByteArray buildFloatData(float v)
{
    quint32 bits;
    memcpy(&bits, &v, 4);
    QByteArray out = QByteArray::fromHex("87 05 08");
    out.append(char((bits >> 24) & 0xFF));
    out.append(char((bits >> 16) & 0xFF));
    out.append(char((bits >> 8) & 0xFF));
    out.append(char(bits & 0xFF));
    return out;
}

// 提取 GetNameList 响应中的 VisibleString 名称
QStringList extractNames(const QByteArray &payload)
{
    QStringList names;
    for (int i = 0; i + 1 < payload.size(); ++i) {
        if (quint8(payload.at(i)) != 0x1A)
            continue;
        int lenBytes = 0;
        int strLen = 0;
        const quint8 first = quint8(payload.at(i + 1));
        if (first <= 127) {
            lenBytes = 1;
            strLen = first;
        } else if ((first & 0x7F) == 1 && i + 2 < payload.size()) {
            lenBytes = 2;
            strLen = quint8(payload.at(i + 2));
        } else {
            continue;
        }
        if (strLen > 0 && i + 1 + lenBytes + strLen <= payload.size())
            names << QString::fromUtf8(payload.mid(i + 1 + lenBytes, strLen));
    }
    return names;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    QFile::remove(QCoreApplication::applicationDirPath() + "/pmg_smoke.log");

    const QString scdFile = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    const int port = argc > 2 ? QString::fromLocal8Bit(argv[2]).toInt() : 1102;
    QElapsedTimer clock;
    clock.start();
    auto elapsed = [&]() { return QString::number(clock.elapsed() / 1000.0, 'f', 1); };

    Ported61850Server server;
    server.setScdFile(scdFile);
    logToFile(QString("T+%1s: 服务器已创建，等待异步启动").arg(elapsed()));

    QObject::connect(&server, &Ported61850Server::clientConnected,
                     &server, [](const QString &ip, const QString &iedName) {
        logToFile(QString("SIGNAL clientConnected: %1 (IED=%2)").arg(ip, iedName));
    });
    QObject::connect(&server, &Ported61850Server::eventOccurred,
                     &server, [](const QString &e) {
        logToFile("SIGNAL event: " + e);
    });

    QString errMsg;
    if (!server.startServer("127.0.0.1", port, &errMsg)) {
        qCritical() << "FAIL: 服务启动失败:" << errMsg;
        logToFile("FAIL: 服务启动失败: " + errMsg);
        return 2;
    }
    logToFile(QString("T+%1s: startServer 已受理（异步）").arg(elapsed()));

    // 服务异步启动（工作线程加载 SCD/初始化协议栈），等待 Running
    {
        QEventLoop loop;
        QTimer startTimeout;
        QTimer poll;
        startTimeout.setSingleShot(true);
        QObject::connect(&server, &Ported61850Server::stateChanged, &loop,
                         [&](Ported61850Server::ServerState s) {
            logToFile(QString("T+%1s: stateChanged=%2").arg(elapsed()).arg(int(s)));
            if (s == Ported61850Server::Running)
                loop.quit();
        }, Qt::QueuedConnection);
        QObject::connect(&server, &Ported61850Server::errorOccurred, &loop,
                         [&](const QString &e) {
            errMsg = e;
            loop.quit();
        });
        QObject::connect(&startTimeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        // 兜底轮询：即使信号跨线程投递异常，也能感知服务已运行
        poll.setInterval(100);
        QObject::connect(&poll, &QTimer::timeout, &loop, [&]() {
            if (server.state() == Ported61850Server::Running) {
                logToFile(QString("T+%1s: 轮询发现 Running").arg(elapsed()));
                loop.quit();
            }
        });
        poll.start();
        startTimeout.start(180000);   // 大 SCD 加载可能较久
        loop.exec();
    }
    logToFile(QString("T+%1s: 等待结束，state=%2").arg(elapsed()).arg(int(server.state())));
    if (server.state() != Ported61850Server::Running) {
        logToFile("FAIL: 服务启动未完成: " + errMsg);
        return 2;
    }
    logToFile(QString("OK: 服务已启动 %1 (SCD=%2)").arg(port).arg(scdFile));
    logToFile(QString("INFO: 加载 IED 数量=%1").arg(
        server.getP61850Handler()->m_lstIED.size()));
    for (P6IED *ied : server.getP61850Handler()->m_lstIED)
        logToFile("   IED: " + ied->GetName());

    // 引用解析验证：从模型发现第一个 ST stVal / MX mag.f 叶子，
    // 校验 ST 精确命中与 MX 遥测 stVal→mag.f 别名回退（兼容任意 SCD）
    QString stRef, mxRef;
    for (P6IED *ied : server.getP61850Handler()->m_lstIED) {
        const auto datas = ied->findChildren<P6Data *>();
        for (P6Data *d : datas) {
            if (!d->children().isEmpty())
                continue;
            const QString r = d->GetFullRef();
            if (stRef.isEmpty() && r.contains("$ST$") && r.endsWith("$stVal"))
                stRef = r;
            if (mxRef.isEmpty() && r.contains("$MX$") && r.endsWith("$mag$f"))
                mxRef = r;
        }
        if (!stRef.isEmpty() && !mxRef.isEmpty())
            break;
    }
    if (stRef.isEmpty()) {
        logToFile("FAIL: 模型内未找到 ST stVal 叶子");
        return 7;
    }
    P6Data *stNode = server.findP6Data(stRef);
    if (!stNode) {
        logToFile("FAIL: findP6Data 解析异常（ST 精确）");
        return 7;
    }
    logToFile("OK: findP6Data 解析 ST=" + stNode->GetFullRef());
    if (!mxRef.isEmpty()) {
        // MX 别名：把 $mag$f 换成 $stVal（长度一致），验证回退解析
        const QString mxAliasRef = mxRef.left(mxRef.size() - 6) + "$stVal";
        P6Data *mxAliasNode = server.findP6Data(mxAliasRef);
        if (!mxAliasNode) {
            logToFile("FAIL: findP6Data 解析异常（MX 别名）");
            return 7;
        }
        logToFile("OK: findP6Data 解析 MX 别名=" + mxAliasNode->GetFullRef()
                  + "（原始引用 " + mxAliasRef + "）");
    }

    QTcpSocket sock;
    QByteArray rx;
    QStringList names;
    QStringList items;
    QString stValItem;   // 遥信叶子（ST 类型 stVal）
    QString mxItem;      // 遥测叶子（MX 类型 mag.f）
    bool readStOk = false;
    bool readMxOk = false;
    QByteArray readRespSt;
    QByteArray readRespMx;
    int gnlInvoke = 2;   // GetNameList invokeId 自增
    int svcInvoke = 5;   // Write/文件服务 invokeId 自增
    QString rptEnaRef;   // RCB RptEna 引用（LLN0$BR$...$RptEna）
    quint32 frsmid = 0;  // FileOpen 返回的文件句柄
    QString ytDomain;    // 遥调 setMag 所在域
    QString ytItem;      // 遥调 setMag 引用
    QString ytFull;      // 遥调 setMag 完整引用（LD/...，供 onDataChanged）
    QStringList ytRcbs;  // setMag 所在域内的 RCB RptEna 完整引用
    int ytRcbIdx = 0;    // RCB 启用计数
    int ytWrite = 0;     // 遥调连续写入计数（复现"几次后崩溃"）
    int stage = 0;       // 0=CR 1=CONNECT 2=VMD-GNL 3=域GNL(翻页) 4=Read(ST)
                         // 5=Read(MX) 6=跨IED-GNL 7=跨IED-Read
                         // 8=写RptEna 9=读RptEna 10=写GI 11=收InformationReport
                         // 12=FOpen 13=FRead 14=FClose 15=越界FOpen
                         // 16=遥调连续写入复现 17=完成
    int stepFail = 0;

    auto processFrames = [&]() -> bool {
        while (rx.size() >= 4) {
            const int frameLen = (quint8(rx.at(2)) << 8) | quint8(rx.at(3));
            if (frameLen < 4 || frameLen > 65535)
                return false;
            if (rx.size() < frameLen)
                break;
            QByteArray frame = rx.left(frameLen);
            rx.remove(0, frameLen);
            logToFile("RX frame: " + frame.toHex(' '));
            if (quint8(frame.at(0)) != 0x03)
                continue;

            const int li = quint8(frame.at(4));
            if (li < 2 || frame.size() < 4 + 1 + li)
                continue;
            const quint8 tpdu = quint8(frame.at(5));
            if (tpdu == 0xD0) {
                logToFile("OK: COTP CC 收到");
                stage = 1;
                const QByteArray connect = buildSessionConnect(buildCp(buildAarq()));
                logToFile("TX CONNECT: " + connect.toHex(' '));
                sock.write(tpktData(connect));
                continue;
            }
            if (tpdu != 0xF0)
                continue;
            const QByteArray payload = frame.mid(4 + 1 + li);

            if (stage == 1) {
                // 会话层 ACCEPT(0x0E)，用户数据含 CPA + AARE(0x61) + Initiate(A9)
                if (quint8(payload.at(0)) == 0x0E
                    && payload.contains(QByteArray::fromHex("61"))
                    && payload.contains(QByteArray::fromHex("a9"))) {
                    logToFile("OK: 会话 ACCEPT 收到（含 CPA+AARE+A9）");
                    stage = 2;
                    const QByteArray gnl = buildSessionData(
                        buildCoppData(buildGetNameList(1)));
                    logToFile("TX GetNameList(VMD): " + gnl.toHex(' '));
                    sock.write(tpktData(gnl));
                    continue;
                }
                logToFile("FAIL: 关联响应异常: " + payload.toHex(' '));
                stepFail = 3;
                return false;
            }
            if (stage == 2) {
                // VMD GetNameList 响应：取域列表后查询第一个域内的变量
                if (payload.contains(QByteArray::fromHex("a1"))) {
                    names = extractNames(payload);
                    if (names.isEmpty()) {
                        logToFile("FAIL: VMD GetNameList 空列表");
                        stepFail = 4;
                        return false;
                    }
                    logToFile(QString("OK: VMD GetNameList 域数量=%1").arg(names.size()));
                    stage = 3;
                    const QByteArray gnl = buildSessionData(
                        buildCoppData(buildGetNameListDom(names.first().toUtf8(), 2)));
                    logToFile("TX GetNameList(域): " + gnl.toHex(' '));
                    sock.write(tpktData(gnl));
                    return true;
                }
                logToFile("FAIL: VMD GetNameList 响应异常: " + payload.toHex(' '));
                stepFail = 4;
                return false;
            }
            if (stage == 3) {
                // 域内 GetNameList 响应：MMSLite 每页上限 100 个，末页带
                // moreFollows=FALSE（SISCO 编码为 81 01 00），否则带 afterName 续传。
                if (payload.contains(QByteArray::fromHex("a1"))) {
                    const QStringList page = extractNames(payload);
                    if (page.isEmpty()) {
                        logToFile("FAIL: 域 GetNameList 空页");
                        stepFail = 5;
                        return false;
                    }
                    items += page;
                    logToFile(QString("OK: 域 %1 第 %2 页变量=%3（累计 %4）")
                                  .arg(names.first())
                                  .arg(items.size() / page.size())
                                  .arg(page.size())
                                  .arg(items.size()));
                    const bool lastPage =
                        payload.contains(QByteArray::fromHex("810100"));
                    if (!lastPage) {
                        ++gnlInvoke;
                        const QByteArray gnl = buildSessionData(buildCoppData(
                            buildGetNameListDom(names.first().toUtf8(), gnlInvoke,
                                                page.last().toUtf8())));
                        logToFile("TX GetNameList(续传): " + gnl.toHex(' '));
                        sock.write(tpktData(gnl));
                        return true;
                    }
                    logToFile(QString("OK: 域 %1 全部变量数量=%2").arg(names.first())
                                  .arg(items.size()));
                    // 选取遥信/遥测叶子：优先读 stVal 与 mag.f，验证两类都可达
                    for (const QString &it : items) {
                        if (stValItem.isEmpty() && it.endsWith("$stVal"))
                            stValItem = it;
                        if (mxItem.isEmpty() && it.contains("$MX$")
                            && it.endsWith("$mag$f"))
                            mxItem = it;
                    }
                    if (stValItem.isEmpty()) {
                        logToFile("FAIL: 域内未找到 ST stVal 叶子");
                        stepFail = 5;
                        return false;
                    }
                    stage = 4;
                    logToFile("Read ST 目标: " + names.first() + "/" + stValItem);
                    const QByteArray rd = buildSessionData(
                        buildCoppData(buildRead(names.first().toUtf8(),
                                                stValItem.toUtf8(), 3)));
                    logToFile("TX Read: " + rd.toHex(' '));
                    sock.write(tpktData(rd));
                    return true;
                }
                logToFile("FAIL: 域 GetNameList 响应异常: " + payload.toHex(' '));
                stepFail = 5;
                return false;
            }
            if (stage == 4) {
                // Read 成功响应：confirmed-ResponsePDU(A1) 内嵌 Read-Response(A4，MMSLite 用 A4 而非 ISO A6)。
                // 失败形态：confirmed-ErrorPDU(A2) 或 reject（A4 且无 A1 包裹）。
                if (payload.contains(QByteArray::fromHex("a1"))
                    && payload.contains(QByteArray::fromHex("a4"))) {
                    readStOk = true;
                    readRespSt = payload;
                    logToFile("OK: MMS Read(ST) 成功（确认响应含 Read-Response A4）");
                    if (mxItem.isEmpty()) {
                        logToFile("NOTE: 域内无 MX mag.f 叶子，跳过 MX 读");
                        stage = 6;
                        // 跨 IED GetNameList：请求其它 IED（或未知域）应返回空
                        const QByteArray gnl = buildSessionData(buildCoppData(
                            buildGetNameListDom(QByteArray("CMB0001BLD0"), svcInvoke++)));
                        logToFile("TX GetNameList(跨IED域): " + gnl.toHex(' '));
                        sock.write(tpktData(gnl));
                        return true;
                    }
                    stage = 5;
                    logToFile("Read MX 目标: " + names.first() + "/" + mxItem);
                    const QByteArray rd = buildSessionData(
                        buildCoppData(buildRead(names.first().toUtf8(),
                                                mxItem.toUtf8(), 4)));
                    logToFile("TX Read: " + rd.toHex(' '));
                    sock.write(tpktData(rd));
                    return true;
                }
                logToFile("FAIL: MMS Read(ST) 响应异常（confirmed-ErrorPDU 或 reject）: "
                          + payload.toHex(' '));
                stepFail = 6;
                return false;
            }
            if (stage == 5) {
                if (payload.contains(QByteArray::fromHex("a1"))
                    && payload.contains(QByteArray::fromHex("a4"))) {
                    readMxOk = true;
                    readRespMx = payload;
                    stage = 6;
                    logToFile("OK: MMS Read(MX) 成功（确认响应含 Read-Response A4）");
                    // 跨 IED 隔离：请求其它 IED（CMB0001B）的域，应返回空列表
                    const QByteArray gnl = buildSessionData(buildCoppData(
                        buildGetNameListDom(QByteArray("CMB0001BLD0"), 5)));
                    logToFile("TX GetNameList(跨IED域): " + gnl.toHex(' '));
                    sock.write(tpktData(gnl));
                    return true;
                }
                logToFile("FAIL: MMS Read(MX) 响应异常（confirmed-ErrorPDU 或 reject）: "
                          + payload.toHex(' '));
                stepFail = 6;
                return false;
            }
            if (stage == 6) {
                // 跨 IED GetNameList 必须为空（不允许枚举其它 IED 的变量）
                if (payload.contains(QByteArray::fromHex("a1"))) {
                    const QStringList cross = extractNames(payload);
                    if (!cross.isEmpty()) {
                        logToFile("FAIL: 跨 IED GetNameList 泄露变量: " + cross.join(","));
                        stepFail = 7;
                        return false;
                    }
                    logToFile("OK: 跨 IED GetNameList 返回空（隔离生效）");
                    stage = 7;
                    // 跨 IED Read：读其它 IED 域内的 stVal，应返回错误而非数据
                    const QByteArray rd = buildSessionData(buildCoppData(
                        buildRead(QByteArray("CMB0001BLD0"),
                                  QByteArray("LLN0$ST$Mod$stVal"), 6)));
                    logToFile("TX Read(跨IED): " + rd.toHex(' '));
                    sock.write(tpktData(rd));
                    return true;
                }
                logToFile("FAIL: 跨 IED GetNameList 响应异常: " + payload.toHex(' '));
                stepFail = 7;
                return false;
            }
            if (stage == 7) {
                // 跨 IED Read 必须返回 access-failure：
                // Read-Response(A4) 内 access-result 为 [0] failure（80 01 0a = object-nonexistent），
                // 而不是成功数据标签（85/87/...）。
                if (payload.contains(QByteArray::fromHex("a1"))
                    && payload.contains(QByteArray::fromHex("a4"))) {
                    if (payload.contains(QByteArray::fromHex("80 01 0a"))) {
                        logToFile("OK: 跨 IED Read 被拒（object-nonexistent）: "
                                  + payload.toHex(' '));
                        // 报告链路：找到 RCB RptEna 引用并写入 true
                        for (const QString &it : items) {
                            if ((it.contains("$BR$") || it.contains("$RP$"))
                                && it.endsWith("$RptEna")) {
                                rptEnaRef = it;
                                break;
                            }
                        }
                        if (rptEnaRef.isEmpty()) {
                            logToFile("FAIL: 未找到 RCB RptEna 引用");
                            stepFail = 8;
                            return false;
                        }
                        stage = 8;
                        const QByteArray wr = buildSessionData(buildCoppData(
                            buildWrite(names.first().toUtf8(), rptEnaRef.toUtf8(),
                                       QByteArray::fromHex("83 01 01"), svcInvoke++)));
                        logToFile("TX Write(RptEna=true): " + wr.toHex(' '));
                        sock.write(tpktData(wr));
                        return true;
                    }
                    logToFile("FAIL: 跨 IED Read 返回了非预期的访问结果: "
                              + payload.toHex(' '));
                    stepFail = 7;
                    return false;
                }
                logToFile("FAIL: 跨 IED Read 响应异常: " + payload.toHex(' '));
                stepFail = 7;
                return false;
            }
            if (stage == 8) {
                // RptEna 写成功：confirmed-ResponsePDU 内含 Write-Response(A5)
                if (payload.contains(QByteArray::fromHex("a5"))) {
                    logToFile("OK: MMS Write(RptEna) 成功");
                    stage = 9;
                    const QByteArray rd = buildSessionData(buildCoppData(
                        buildRead(names.first().toUtf8(), rptEnaRef.toUtf8(),
                                  svcInvoke++)));
                    logToFile("TX Read(RptEna): " + rd.toHex(' '));
                    sock.write(tpktData(rd));
                    return true;
                }
                logToFile("FAIL: MMS Write(RptEna) 响应异常: " + payload.toHex(' '));
                stepFail = 8;
                return false;
            }
            if (stage == 9) {
                // 回读 RptEna 应为 true（SISCO boolean Data [3] = 83 01 01）
                if (payload.contains(QByteArray::fromHex("a1"))
                    && payload.contains(QByteArray::fromHex("a4"))
                    && payload.contains(QByteArray::fromHex("83 01 01"))) {
                    logToFile("OK: RptEna 回读=true（写读一致）");
                    stage = 10;
                    const QString giRef =
                        rptEnaRef.left(rptEnaRef.size() - 6) + "GI";
                    const QByteArray wr = buildSessionData(buildCoppData(
                        buildWrite(names.first().toUtf8(), giRef.toUtf8(),
                                   QByteArray::fromHex("83 01 01"), svcInvoke++)));
                    logToFile("TX Write(GI=true): " + wr.toHex(' '));
                    sock.write(tpktData(wr));
                    return true;
                }
                logToFile("FAIL: RptEna 回读异常: " + payload.toHex(' '));
                stepFail = 9;
                return false;
            }
            if (stage == 10) {
                if (payload.contains(QByteArray::fromHex("a5"))) {
                    logToFile("OK: MMS Write(GI) 成功，等待 InformationReport...");
                    stage = 11;
                    continue;   // 报告可能与响应同段到达，继续处理已缓冲帧
                }
                logToFile("FAIL: MMS Write(GI) 响应异常: " + payload.toHex(' '));
                stepFail = 10;
                return false;
            }
            if (stage == 11) {
                // 未确认 PDU：MMSpdu 标签 A3（unconfirmed）内含 InformationReport
                if (payload.contains(QByteArray::fromHex("a3"))) {
                    logToFile("OK: 收到 InformationReport（A3 未确认帧）: "
                              + payload.toHex(' '));
                    // 文件服务：先在 dat 目录准备测试文件
                    QDir datDir(QCoreApplication::applicationDirPath() + "/../dat");
                    datDir.mkpath(".");
                    QFile f(datDir.filePath("pmg_61850_smoke_file.txt"));
                    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                        logToFile("FAIL: 无法创建文件服务测试文件");
                        stepFail = 12;
                        return false;
                    }
                    f.write("PMG61850-FILE-TEST");
                    f.close();
                    stage = 12;
                    const QByteArray fo = buildSessionData(buildCoppData(
                        buildFileOpen(QByteArray("pmg_61850_smoke_file.txt"),
                                      svcInvoke++)));
                    logToFile("TX FileOpen: " + fo.toHex(' '));
                    sock.write(tpktData(fo));
                    return true;
                }
                logToFile("FAIL: 未收到 InformationReport: " + payload.toHex(' '));
                stepFail = 11;
                return false;
            }
            if (stage == 12) {
                // FileOpen 成功：响应含 FileOpen-Response(BF 48) 与 frsmid(80 04)
                if (payload.contains(QByteArray::fromHex("bf 48"))) {
                    // frsmid 为响应内第一个 [0] 原始元素：80 <len> <值>
                    const int p0 = payload.indexOf(QByteArray::fromHex("bf 48"));
                    int i = p0 >= 0 ? p0 + 2 : -1;
                    while (i >= 0 && i + 1 < payload.size()
                           && quint8(payload.at(i)) != 0x80)
                        ++i;
                    if (i >= 0 && i + 1 < payload.size()) {
                        const int len = quint8(payload.at(i + 1));
                        frsmid = 0;
                        for (int b = 0; b < len && b < 4 && i + 2 + b < payload.size(); ++b)
                            frsmid = (frsmid << 8) | quint8(payload.at(i + 2 + b));
                    }
                    logToFile(QString("OK: FileOpen 成功 frsmid=%1").arg(frsmid));
                    if (frsmid == 0) {
                        logToFile("FAIL: FileOpen 未返回有效 frsmid");
                        stepFail = 12;
                        return false;
                    }
                    stage = 13;
                    const QByteArray fr = buildSessionData(buildCoppData(
                        buildFileRead(frsmid, svcInvoke++)));
                    logToFile("TX FileRead: " + fr.toHex(' '));
                    sock.write(tpktData(fr));
                    return true;
                }
                logToFile("FAIL: FileOpen 响应异常: " + payload.toHex(' '));
                stepFail = 12;
                return false;
            }
            if (stage == 13) {
                // FileRead 成功：响应含 FileRead-Response(BF 49) 与文件内容
                if (payload.contains(QByteArray::fromHex("bf 49"))
                    && payload.contains("PMG61850-FILE-TEST")) {
                    logToFile("OK: FileRead 内容校验通过");
                    stage = 14;
                    const QByteArray fc = buildSessionData(buildCoppData(
                        buildFileClose(frsmid, svcInvoke++)));
                    logToFile("TX FileClose: " + fc.toHex(' '));
                    sock.write(tpktData(fc));
                    return true;
                }
                logToFile("FAIL: FileRead 响应异常: " + payload.toHex(' '));
                stepFail = 13;
                return false;
            }
            if (stage == 14) {
                // FileClose-Response 是原始长格式标签 9F 4A（空内容）
                if (payload.contains(QByteArray::fromHex("9f 4a"))) {
                    logToFile("OK: FileClose 成功");
                    stage = 15;
                    // 路径穿越防护：FOpen "../.." 越界必须被拒
                    const QByteArray fo = buildSessionData(buildCoppData(
                        buildFileOpen(QByteArray("../../etc/p61850.ini"),
                                      svcInvoke++)));
                    logToFile("TX FileOpen(越界): " + fo.toHex(' '));
                    sock.write(tpktData(fo));
                    return true;
                }
                logToFile("FAIL: FileClose 响应异常: " + payload.toHex(' '));
                stepFail = 14;
                return false;
            }
            if (stage == 15) {
                // 越界 FOpen 应返回 confirmed-ErrorPDU(A2)
                if (payload.contains(QByteArray::fromHex("a2"))) {
                    logToFile("OK: 越界 FileOpen 被拒（confirmed-ErrorPDU）: "
                              + payload.toHex(' '));
                    // 遥调复现：从模型找 SP 定值 setMag 叶子（跨域），
                    // RptEna 已启用，连续写 5 次浮点值（每次值变化），
                    // 并模拟 APP 落地（onDataChanged→报告路径），复现"几次后闪退"
                    QString ytFullRef;
                    for (P6IED *ied : server.getP61850Handler()->m_lstIED) {
                        const auto datas = ied->findChildren<P6Data *>();
                        for (P6Data *d : datas) {
                            if (!d->children().isEmpty())
                                continue;
                            const QString r = d->GetFullRef();
                            if (r.contains("$SP$") && r.endsWith("$setMag$f")) {
                                ytFullRef = r;
                                break;
                            }
                        }
                        if (!ytFullRef.isEmpty())
                            break;
                    }
                    if (ytFullRef.isEmpty()) {
                        logToFile("FAIL: 未找到 SP setMag 叶子");
                        stepFail = 16;
                        return false;
                    }
                    const int slash = ytFullRef.indexOf('/');
                    ytDomain = slash > 0 ? ytFullRef.left(slash) : ytFullRef;
                    ytItem = slash > 0 ? ytFullRef.mid(slash + 1) : QString();
                    ytFull = ytFullRef;
                    // 收集 setMag 所在域内的 RCB RptEna（启用后写 setMag 才会触发报告编码）
                    ytRcbs.clear();
                    for (P6IED *ied : server.getP61850Handler()->m_lstIED) {
                        const auto datas = ied->findChildren<P6Data *>();
                        for (P6Data *d : datas) {
                            if (!d->children().isEmpty())
                                continue;
                            const QString r = d->GetFullRef();
                            if (r.startsWith(ytDomain + "/")
                                && (r.contains("$BR$") || r.contains("$RP$"))
                                && r.endsWith("$RptEna")) {
                                ytRcbs.append(r);
                            }
                        }
                    }
                    logToFile(QString("遥调域 %1 内 RCB RptEna 数量=%2")
                                  .arg(ytDomain).arg(ytRcbs.size()));
                    stage = 16;
                    ytWrite = -1;   // 先启用 RCB
                    ytRcbIdx = 0;
                    if (!ytRcbs.isEmpty()) {
                        const QString rr = ytRcbs.first();
                        const int rs = rr.indexOf('/');
                        const QByteArray wr = buildSessionData(buildCoppData(
                            buildWrite(rr.left(rs).toUtf8(), rr.mid(rs + 1).toUtf8(),
                                       QByteArray::fromHex("83 01 01"), svcInvoke++)));
                        logToFile("TX 启用 RCB " + rr);
                        sock.write(tpktData(wr));
                    } else {
                        ytWrite = 0;
                        const QByteArray wr = buildSessionData(buildCoppData(
                            buildWrite(ytDomain.toUtf8(), ytItem.toUtf8(),
                                       buildFloatData(float(ytWrite + 1)), svcInvoke++)));
                        logToFile(QString("TX 遥调 Write #%1 (%2)")
                                      .arg(ytWrite + 1).arg(ytFullRef));
                        sock.write(tpktData(wr));
                    }
                    return true;
                }
                logToFile("FAIL: 越界 FileOpen 未被拒绝: " + payload.toHex(' '));
                stepFail = 15;
                return false;
            }
            if (stage == 16) {
                if (payload.contains(QByteArray::fromHex("a3"))) {
                    // 落地触发的 InformationReport 可能先于下一个写响应到达
                    logToFile("OK: 遥调落地后收到 InformationReport（A3）");
                    return true;
                }
                if (!payload.contains(QByteArray::fromHex("a5"))) {
                    logToFile("FAIL: 遥调 Write 响应异常: " + payload.toHex(' '));
                    stepFail = 16;
                    return false;
                }
                // ---- 阶段 A：逐个启用 setMag 域内的 RCB ----
                if (ytWrite < 0) {
                    ++ytRcbIdx;
                    logToFile(QString("OK: 启用 RCB #%1").arg(ytRcbIdx));
                    if (ytRcbIdx < ytRcbs.size()) {
                        const QString rr = ytRcbs.at(ytRcbIdx);
                        const int rs = rr.indexOf('/');
                        const QByteArray wr = buildSessionData(buildCoppData(
                            buildWrite(rr.left(rs).toUtf8(), rr.mid(rs + 1).toUtf8(),
                                       QByteArray::fromHex("83 01 01"), svcInvoke++)));
                        logToFile("TX 启用 RCB " + rr);
                        sock.write(tpktData(wr));
                        return true;
                    }
                    ytWrite = 0;   // RCB 全部启用，开始连续写 setMag
                }
                // ---- 阶段 B：连续写 setMag，模拟 APP 落地触发报告 ----
                ++ytWrite;
                logToFile(QString("OK: 遥调 Write #%1 成功").arg(ytWrite));
                // 模拟 APP 落地：协议栈写成功后主线程回写 P6 触发 RCB 报告
                server.onDataChanged(QString(), ytFull,
                                     double(ytWrite), 0);
                if (ytWrite < 5) {
                    const QByteArray wr = buildSessionData(buildCoppData(
                        buildWrite(ytDomain.toUtf8(), ytItem.toUtf8(),
                                   buildFloatData(float(ytWrite + 1)), svcInvoke++)));
                    logToFile(QString("TX 遥调 Write #%1").arg(ytWrite + 1));
                    sock.write(tpktData(wr));
                    return true;
                }
                // 5 次写入完成，回读最后一次值（应为 5.0）
                stage = 17;
                const QByteArray rd = buildSessionData(buildCoppData(
                    buildRead(ytDomain.toUtf8(), ytItem.toUtf8(), svcInvoke++)));
                logToFile("TX 遥调 Read 回读: " + rd.toHex(' '));
                sock.write(tpktData(rd));
                return true;
            }
            if (stage == 17) {
                // 回读应返回浮点值（SISCO float 87 05 08 ...）
                if (payload.contains(QByteArray::fromHex("a1"))
                    && payload.contains(QByteArray::fromHex("a4"))
                    && payload.contains(QByteArray::fromHex("87 05 08"))) {
                    logToFile("OK: 遥调回读为浮点值（5 次连续写入未崩溃）: "
                              + payload.toHex(' '));
                    stage = 18;
                    return false;
                }
                logToFile("FAIL: 遥调回读异常: " + payload.toHex(' '));
                stepFail = 17;
                return false;
            }
        }
        return true;
    };

    QObject::connect(&sock, &QTcpSocket::connected, &sock, [&sock]() {
        // COTP CR：DST-REF=0、SRC-REF=0001、class=0、TPDU-size=0x0D(8192)、
        // calling-TSAP(0xC1)=00 01、called-TSAP(0xC2)=00 01（对齐 MMSLite TP0 校验）
        sock.write(QByteArray::fromHex(
            "0300001611e00000000100c0010dc1020001c2020001"));
    });
    QObject::connect(&sock, &QTcpSocket::readyRead, &sock, [&]() {
        rx += sock.readAll();
        if (!processFrames() || stage == 18)
            app.exit(stepFail ? stepFail : (stage == 18 ? 0 : 1));
    });
    QObject::connect(&sock, &QTcpSocket::disconnected, &sock, [&]() {
        if (stage != 18)
            app.exit(1);
    });
    QObject::connect(&sock, &QTcpSocket::errorOccurred, &sock,
                     [&](QAbstractSocket::SocketError) {
        if (stage != 18)
            app.exit(1);
    });

    sock.connectToHost("127.0.0.1", port);

    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &app, [&]() {
        if (stage == 18) {
            app.exit(0);
        } else {
            logToFile(QString("FAIL: 超时，当前阶段=%1").arg(stage));
            app.exit(1);
        }
    });
    // 真实最小样本仍可能包含数千变量和数十个 RCB；域分页枚举及逐个启用
    // 在 Windows Release 环境通常超过 10 秒。外层 CTest 另有 240 秒硬上限，
    // 此处给完整协议流程 60 秒，避免把样本规模误判为协议失败。
    timer.start(60000);

    const int rc = app.exec();

    if (rc == 0) {
        for (const QString &n : items)
            logToFile("   变量: " + n);
        if (!readStOk || (!mxItem.isEmpty() && !readMxOk)) {
            logToFile(QString("FAIL: Read 未全部返回确认响应（ST=%1, MX=%2）")
                          .arg(readStOk).arg(readMxOk));
            return 6;
        }
        logToFile("OK: Read(ST) 响应: " + readRespSt.toHex(' '));
        if (!mxItem.isEmpty())
            logToFile("OK: Read(MX) 响应: " + readRespMx.toHex(' '));

        // ============ Iec61850Client 复用类验证 ============
        logToFile("== Iec61850Client 类验证 ==");
        {
            Iec61850Client client;
            bool cliFailed = false;
            bool cliReadOk = false;
            bool cliRefreshRequested = false;
            bool cliRefreshOk = false;
            QString cliDomain;
            QVariant cliReadVal;
            QEventLoop loop2;
            QTimer cliTimeout;
            cliTimeout.setSingleShot(true);
            QObject::connect(&client, &Iec61850Client::eventOccurred, &loop2,
                             [&](const QString &e) {
                logToFile("CLIENT event: " + e);
            });
            QObject::connect(&client, &Iec61850Client::reportReceived, &loop2,
                             [&](const QString &dataset,
                                 const QVector<Iec61850ReportItem> &items) {
                logToFile(QString("CLIENT report: %1 (%2 items)")
                              .arg(dataset.isEmpty() ? QStringLiteral("-") : dataset)
                              .arg(items.size()));
                for (const Iec61850ReportItem &item : items) {
                    if (item.ref.isEmpty())
                        continue;
                    logToFile(QString("CLIENT report item: %1 = %2").arg(
                        item.ref,
                        item.ok ? item.value.toString() : QStringLiteral("?")));
                }
            });
            QObject::connect(&client, &Iec61850Client::stateChanged, &loop2,
                             [&](Iec61850Client::State s) {
                logToFile(QString("CLIENT state=%1").arg(int(s)));
                if (s == Iec61850Client::Associated)
                    client.requestNameList(QString());   // VMD 域
                else if (s == Iec61850Client::Disconnected && !cliReadOk) {
                    // 读取成功前断线才算失败（收尾主动断开不判失败）
                    cliFailed = true;
                    loop2.quit();
                }
            });
            QObject::connect(&client, &Iec61850Client::nameListReceived, &loop2,
                             [&](const QString &domain, const QStringList &names, bool) {
                if (domain.isEmpty()) {
                    logToFile(QString("CLIENT 域列表=%1").arg(names.size()));
                    if (names.isEmpty()) { cliFailed = true; loop2.quit(); return; }
                    client.requestNameList(names.first());
                } else {
                    logToFile(QString("CLIENT 域 %1 变量=%2").arg(domain).arg(names.size()));
                    if (cliRefreshRequested) {
                        cliRefreshOk = !names.isEmpty();
                        if (!cliRefreshOk)
                            cliFailed = true;
                        loop2.quit();
                        return;
                    }
                    cliDomain = domain;
                    QString stItem;
                    for (const QString &v : names)
                        if (stItem.isEmpty() && v.endsWith("$stVal"))
                            stItem = v;
                    if (stItem.isEmpty()) { cliFailed = true; loop2.quit(); return; }
                    client.readVariable(domain, stItem);
                }
            });
            QObject::connect(&client, &Iec61850Client::valueRead, &loop2,
                             [&](const QString &, const QString &, bool ok,
                                  const QVariant &v, const QString &) {
                cliReadOk = ok;
                cliReadVal = v;
                if (!ok || cliDomain.isEmpty()) {
                    cliFailed = true;
                    loop2.quit();
                    return;
                }
                // 回归：Read 完成后再次 GetNameList，不能沿用旧 item 误判响应类型。
                cliRefreshRequested = true;
                if (!client.requestNameList(cliDomain)) {
                    cliFailed = true;
                    loop2.quit();
                }
            });
            QObject::connect(&cliTimeout, &QTimer::timeout, &loop2,
                             [&]() { cliFailed = true; loop2.quit(); });
            client.connectTo("127.0.0.1", port);
            cliTimeout.start(15000);
            loop2.exec();
            client.disconnect();
            if (cliFailed || !cliReadOk || !cliRefreshOk) {
                logToFile("FAIL: Iec61850Client 验证失败");
                return 6;
            }
            logToFile(QString("OK: Iec61850Client 关联/域/变量/读取/再次枚举验证通过（值=%1）")
                          .arg(cliReadVal.toString()));
        }

        logToFile("RESULT: PASS");
        return 0;
    }
    if (stepFail)
        logToFile(QString("FAIL: 阶段%1失败").arg(stepFail));
    return rc;
}
