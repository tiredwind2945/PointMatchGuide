#include "integration/powercomm/communicationfacades.h"

#include <QtTest>
#include <QDateTime>

namespace {

// 真实服务端抓包帧（pmg_smoke.log：BRCB GI 报告，数据集 dsAlarm，
// 含 6 个 GGIO1$ST$Alm 成员；前缀为 COSP GIVE-TOKEN + COPP 包装）
QByteArray realCapturedPayload()
{
    return QByteArray::fromHex(
        "010001006182019a30820196020103a082018f"
        "a382018ba0820187a1058003525054a082017c"
        "8a1b504c313130314c44302f4c4c4e302442522462726362416c61726d"
        "8403067d808601008c0601bd72a83cd4"
        "8a16504c313130314c44302f4c4c4e30246473416c61726d"
        "89080100000000000000860101840202fc"
        "8a17504c313130314c44302f4747494f3124535424416c6d31"
        "8a17504c313130314c44302f4747494f3124535424416c6d32"
        "8a17504c313130314c44302f4747494f3124535424416c6d33"
        "8a17504c313130314c44302f4747494f3124535424416c6d34"
        "8a17504c313130314c44302f4747494f3124535424416c6d35"
        "8a17504c313130314c44302f4747494f3124535424416c6d36"
        "a212830100840303000091086a86b552eb84580a"
        "a212830100840303000091086a86b552ec8a7c0a"
        "a212830100840303000091086a86b552ed4f170a"
        "a212830100840303000091086a86b552ee13b20a"
        "a212830100840303000091086a86b552ef19d60a"
        "a212830100840303000091086a86b552efde710a"
        "840202048402020484020204840202048402020484020204");
}

// 测试本地 BER TLV 构造（短格式长度足够）
QByteArray tlv(quint8 tag, const QByteArray &content)
{
    QByteArray out;
    out.append(char(tag));
    out.append(char(content.size()));
    out.append(content);
    return out;
}

QByteArray vstr(const QString &text)
{
    return tlv(0x1A, text.toUtf8());
}

} // namespace

/// InformationReport 解码单元测试：
/// 以真实服务端抓包帧为基准，覆盖 BRCB 数据集报告、命名列表简单报告、
/// 域限定变量列表报告与异常输入。
class Iec61850ReportDecoderTest : public QObject
{
    Q_OBJECT

private slots:
    void realBrcbFrameDecodesDatasetAndMembers();
    void simpleNamedListWithoutRefsKeepsValues();
    void domainSpecificListPairsRefsWithValues();
    void invalidInputRejected();
};

void Iec61850ReportDecoderTest::realBrcbFrameDecodesDatasetAndMembers()
{
    // 从完整抓包帧中截取 MMS PDU（A3 起始）
    const QByteArray raw = realCapturedPayload();
    const int a3 = raw.indexOf(QByteArray::fromHex("a382018b"));
    QVERIFY(a3 >= 0);

    QString dataset;
    QVector<Iec61850ReportItem> items;
    QVERIFY(Iec61850Client::decodeInformationReport(raw.mid(a3), &dataset, &items));

    // 数据集标识来自 OptFlds 声明的 DataSet 字段
    QCOMPARE(dataset, QStringLiteral("PL1101LD0/LLN0$dsAlarm"));
    // inclusion 的 6 项与 DataRef、结构值一一配对
    QCOMPARE(items.size(), 6);
    for (int k = 0; k < 6; ++k) {
        QCOMPARE(items.at(k).ref,
                 QStringLiteral("PL1101LD0/GGIO1$ST$Alm%1").arg(k + 1));
        QVERIFY(items.at(k).ok);
        // 报告不得再用首个布尔值替代整个结构；品质和时标必须保留。
        QCOMPARE(items.at(k).value.type(), QVariant::List);
        const QVariantList members = items.at(k).value.toList();
        QCOMPARE(members.size(), 3);
        QCOMPARE(members.at(0).toBool(), false);
        QCOMPARE(members.at(1).toString(), QStringLiteral("03 00 00"));
        QVERIFY(members.at(2).toDateTime().isValid());
        // 抓包内的小数秒不同，不能全部截断为同一秒。
        const int expectedMs[] = {919, 923, 926, 929, 933, 936};
        QCOMPARE(members.at(2).toDateTime().time().msec(), expectedMs[k]);
    }
}

void Iec61850ReportDecoderTest::simpleNamedListWithoutRefsKeepsValues()
{
    // 命名列表 "RPT" + 单个布尔值（无成员引用可配对，值保留、ref 为空）
    const QByteArray pdu = tlv(0xA3, tlv(0xA0,
        tlv(0xA1, tlv(0x80, QByteArray("RPT")))
        + tlv(0xA0, QByteArray::fromHex("830101"))));

    QString dataset;
    QVector<Iec61850ReportItem> items;
    QVERIFY(Iec61850Client::decodeInformationReport(pdu, &dataset, &items));

    QCOMPARE(dataset, QStringLiteral("RPT"));
    QCOMPARE(items.size(), 1);
    QVERIFY(items.at(0).ref.isEmpty());
    QVERIFY(items.at(0).ok);
    QCOMPARE(items.at(0).value.toBool(), true);
}

void Iec61850ReportDecoderTest::domainSpecificListPairsRefsWithValues()
{
    // listOfVariable：SEQUENCE → name [0] → domain-specific [1] → 两个 Identifier
    const auto objName = [](const QString &dom, const QString &item) {
        return tlv(0xA0, tlv(0xA1, vstr(dom) + vstr(item)));
    };
    const QByteArray vaSpec =
        tlv(0xA0, tlv(0x30, objName(QStringLiteral("PL1101LD0"),
                                    QStringLiteral("GGIO1$ST$Alm1")))
                  + tlv(0x30, objName(QStringLiteral("PL1101LD0"),
                                      QStringLiteral("GGIO1$ST$Alm2"))));
    const QByteArray values = tlv(0xA0, QByteArray::fromHex("830100")   // false
                                              + QByteArray::fromHex("830101")); // true
    const QByteArray pdu = tlv(0xA3, tlv(0xA0, vaSpec + values));

    QString dataset;
    QVector<Iec61850ReportItem> items;
    QVERIFY(Iec61850Client::decodeInformationReport(pdu, &dataset, &items));

    QCOMPARE(items.size(), 2);
    QCOMPARE(items.at(0).ref, QStringLiteral("PL1101LD0/GGIO1$ST$Alm1"));
    QCOMPARE(items.at(0).value.toBool(), false);
    QCOMPARE(items.at(1).ref, QStringLiteral("PL1101LD0/GGIO1$ST$Alm2"));
    QCOMPARE(items.at(1).value.toBool(), true);
}

void Iec61850ReportDecoderTest::invalidInputRejected()
{
    QString dataset;
    QVector<Iec61850ReportItem> items;

    // 空输入 / 非 A3 PDU
    QVERIFY(!Iec61850Client::decodeInformationReport(QByteArray(), &dataset, &items));
    QVERIFY(!Iec61850Client::decodeInformationReport(
        QByteArray::fromHex("a10500"), &dataset, &items));
    // A3 头声明长度超出实际数据（截断帧）
    QVERIFY(!Iec61850Client::decodeInformationReport(
        QByteArray::fromHex("a382018b00"), &dataset, &items));
    // 结构不完整：informationReport 内缺 listOfAccessResult
    QVERIFY(!Iec61850Client::decodeInformationReport(
        tlv(0xA3, tlv(0xA0, tlv(0xA1, tlv(0x80, QByteArray("RPT"))))),
        &dataset, &items));
    QVERIFY(dataset.isEmpty());
    QVERIFY(items.isEmpty());
}

QTEST_MAIN(Iec61850ReportDecoderTest)
#include "iec61850reportdecodertest.moc"
