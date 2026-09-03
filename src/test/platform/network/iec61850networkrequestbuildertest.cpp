#include "platform/network/common/iec61850networkrequestbuilder.h"

#include <QtTest>

namespace {

const Iec61850NetworkSettings kNetworkA{
    QStringLiteral("网卡A"), QStringLiteral("192.168.1.10"),
    QStringLiteral("255.255.255.0"), QStringLiteral("192.168.1.1")};
const Iec61850NetworkSettings kNetworkB{
    QStringLiteral("网卡B"), QStringLiteral("192.168.2.10"),
    QStringLiteral("255.255.255.0"), QStringLiteral("192.168.2.1")};

/// 常规样例：AB 两侧齐全、单侧缺地址、重复地址与未选中项并存。
QVector<Iec61850IedAddressRow> sampleRows()
{
    return {
        {QStringLiteral("IED_AB"), QStringLiteral("192.168.1.101"),
         QStringLiteral("192.168.2.101"), true},
        {QStringLiteral("IED_DUP"), QStringLiteral("192.168.1.101"),
         QStringLiteral("192.168.2.107"), true},
        {QStringLiteral("IED_BONLY"), {}, QStringLiteral("192.168.2.106"), true},
        {QStringLiteral("IED_AONLY"), QStringLiteral("192.168.1.105"), {}, true},
        {QStringLiteral("IED_UNSEL"), QStringLiteral("192.168.1.108"),
         QStringLiteral("192.168.2.108"), false},
    };
}

} // namespace

/// 验证主页面与独立工具共用的 61850 网络请求构建规则：
/// 主 IP 取网络设置界面填写值，所选 IED 的对应侧 IP 作为副 IP。
class Iec61850NetworkRequestBuilderTest : public QObject
{
    Q_OBJECT
private slots:
    void singleNetworkACarriesMainAndSecondaryIps()
    {
        const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
            kNetworkA, kNetworkB, false, false, sampleRows());
        QCOMPARE(request.legs.size(), 1);
        const Iec61850NetworkApplyLeg &leg = request.legs.at(0);
        QCOMPARE(leg.name, QStringLiteral("A网"));
        QCOMPARE(leg.network.netcard, kNetworkA.netcard);
        QCOMPARE(leg.network.ip, kNetworkA.ip);
        QCOMPARE(leg.network.mask, kNetworkA.mask);
        QCOMPARE(leg.network.gateway, kNetworkA.gateway);
        QCOMPARE(leg.iedIps,
                 QStringList({QStringLiteral("192.168.1.101"),
                              QStringLiteral("192.168.1.105")}));
    }

    void singleNetworkBUsesSideBFields()
    {
        const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
            kNetworkA, kNetworkB, true, false, sampleRows());
        QCOMPARE(request.legs.size(), 1);
        const Iec61850NetworkApplyLeg &leg = request.legs.at(0);
        QCOMPARE(leg.name, QStringLiteral("B网"));
        QCOMPARE(leg.network.netcard, kNetworkB.netcard);
        QCOMPARE(leg.network.ip, kNetworkB.ip);
        QCOMPARE(leg.iedIps,
                 QStringList({QStringLiteral("192.168.2.101"),
                              QStringLiteral("192.168.2.107"),
                              QStringLiteral("192.168.2.106")}));
    }

    void dualNetworkBuildsBothLegs()
    {
        const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
            kNetworkA, kNetworkB, false, true, sampleRows());
        QCOMPARE(request.legs.size(), 2);
        QCOMPARE(request.legs.at(0).name, QStringLiteral("A网"));
        QCOMPARE(request.legs.at(0).network.ip, kNetworkA.ip);
        QCOMPARE(request.legs.at(0).iedIps,
                 QStringList({QStringLiteral("192.168.1.101"),
                              QStringLiteral("192.168.1.105")}));
        QCOMPARE(request.legs.at(1).name, QStringLiteral("B网"));
        QCOMPARE(request.legs.at(1).network.ip, kNetworkB.ip);
        QCOMPARE(request.legs.at(1).iedIps,
                 QStringList({QStringLiteral("192.168.2.101"),
                              QStringLiteral("192.168.2.107"),
                              QStringLiteral("192.168.2.106")}));
        QCOMPARE(request.listenPort, quint16(102));
    }

    void listenPortPropagates()
    {
        const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
            kNetworkA, kNetworkB, false, true, sampleRows(), 5001);
        QCOMPARE(request.listenPort, quint16(5001));
    }

    void unselectedAndEmptySideIpsAreExcluded()
    {
        const QVector<Iec61850IedAddressRow> rows{
            {QStringLiteral("IED_UNSEL"), QStringLiteral("192.168.1.108"),
             QStringLiteral("192.168.2.108"), false},
            {QStringLiteral("IED_NOIP"), {}, {}, true},
        };
        const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
            kNetworkA, kNetworkB, false, false, rows);
        QCOMPARE(request.legs.size(), 1);
        QVERIFY(request.legs.at(0).iedIps.isEmpty());
    }

    void emptyRowsStillProduceLegs()
    {
        const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
            kNetworkA, kNetworkB, false, true, {});
        QCOMPARE(request.legs.size(), 2);
        QVERIFY(request.legs.at(0).iedIps.isEmpty());
        QVERIFY(request.legs.at(1).iedIps.isEmpty());
    }

    void dualNetworkSkipsIedMissingOnSide()
    {
        const QVector<Iec61850IedAddressRow> rows{
            {QStringLiteral("IED_A"), QStringLiteral("192.168.1.120"), {}, true},
        };
        const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
            kNetworkA, kNetworkB, false, true, rows);
        QCOMPARE(request.legs.size(), 2);
        QCOMPARE(request.legs.at(0).iedIps,
                 QStringList({QStringLiteral("192.168.1.120")}));
        QVERIFY(request.legs.at(1).iedIps.isEmpty());
    }
};

QTEST_MAIN(Iec61850NetworkRequestBuilderTest)
#include "iec61850networkrequestbuildertest.moc"