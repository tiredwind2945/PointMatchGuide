#include <QtTest>

#include "platform/network/common/iec61850dualnetworkpolicy.h"

class Iec61850DualNetworkPolicyTest : public QObject
{
    Q_OBJECT
private slots:
    void acceptsCompleteDualNetwork();
    void rejectsMissingAndDuplicateNetworkConfig();
    void acceptsDistinctAbBindings();
    void rejectsBindingConflicts();
    void rejectsIncompleteDualBindings();
    void resolvesSavedIedSelection();
    void choosesFirstUnusedNetworkCard();
};

void Iec61850DualNetworkPolicyTest::acceptsCompleteDualNetwork()
{
    Protocol61850Config config;
    config.dualNetworkEnabled = true;
    config.netcard = "eth0";
    config.localIp = "192.168.1.10";
    config.localMask = "255.255.255.0";
    config.netcardB = "eth1";
    config.localIpB = "192.168.2.10";
    config.localMaskB = "255.255.255.0";
    QVERIFY(Iec61850DualNetworkPolicy::validateConfig(config).isEmpty());
}

void Iec61850DualNetworkPolicyTest::rejectsMissingAndDuplicateNetworkConfig()
{
    Protocol61850Config config;
    config.dualNetworkEnabled = true;
    QVERIFY(!Iec61850DualNetworkPolicy::validateConfig(config).isEmpty());

    config.netcard = config.netcardB = "eth0";
    config.localIp = "192.168.1.10";
    config.localIpB = "192.168.2.10";
    config.localMask = config.localMaskB = "255.255.255.0";
    QVERIFY(!Iec61850DualNetworkPolicy::validateConfig(config).isEmpty());

    config.netcardB = "eth1";
    config.localMaskB = "invalid";
    QVERIFY(!Iec61850DualNetworkPolicy::validateConfig(config).isEmpty());

    config.localMaskB = "255.0.255.0";
    QVERIFY(!Iec61850DualNetworkPolicy::validateConfig(config).isEmpty());

    config.localMaskB = "255.255.255.255";
    config.localIpB = "0.0.0.0";
    QVERIFY(!Iec61850DualNetworkPolicy::validateConfig(config).isEmpty());
}

void Iec61850DualNetworkPolicyTest::acceptsDistinctAbBindings()
{
    const QVector<Iec61850ServiceEndpoint> endpoints{
        {"IED1", "192.168.1.101", "A"},
        {"IED1", "192.168.2.101", "B"},
        {"IED2", "192.168.1.102", "A"},
        {"IED2", "192.168.2.102", "B"}};
    QVERIFY(Iec61850DualNetworkPolicy::validateBindings(endpoints, true).isEmpty());
}

void Iec61850DualNetworkPolicyTest::rejectsBindingConflicts()
{
    QVector<Iec61850ServiceEndpoint> endpoints{
        {"IED1", "192.168.1.101", "A"},
        {"IED2", "192.168.1.101", "A"}};
    QVERIFY(!Iec61850DualNetworkPolicy::validateBindings(endpoints, true).isEmpty());

    endpoints = {{"IED1", "192.168.1.101", "A"},
                 {"IED1", "192.168.1.101", "B"}};
    // 即使独立工具处于兼容单网模式，跨网络腿的相同目标 IP 也不能消歧。
    QVERIFY(!Iec61850DualNetworkPolicy::validateBindings(endpoints, false).isEmpty());
}

void Iec61850DualNetworkPolicyTest::rejectsIncompleteDualBindings()
{
    QVector<Iec61850ServiceEndpoint> endpoints{
        {"IED1", "192.168.1.101", "A"}};
    QVERIFY(!Iec61850DualNetworkPolicy::validateBindings(endpoints, true).isEmpty());

    endpoints.clear();
    QVERIFY(!Iec61850DualNetworkPolicy::validateBindings(endpoints, true).isEmpty());
}

void Iec61850DualNetworkPolicyTest::resolvesSavedIedSelection()
{
    const QStringList all{QStringLiteral("IED1"), QStringLiteral("IED2"),
                          QStringLiteral("IED3"), QStringLiteral("IED2")};
    QCOMPARE(Iec61850DualNetworkPolicy::resolveSelectedIeds(all, {}),
             QStringList({QStringLiteral("IED1"), QStringLiteral("IED2"),
                          QStringLiteral("IED3")}));
    QCOMPARE(Iec61850DualNetworkPolicy::resolveSelectedIeds(
                 all, {QStringLiteral("IED3"), QStringLiteral("IED1"),
                       QStringLiteral("IED3"), QStringLiteral("UNKNOWN")}),
             QStringList({QStringLiteral("IED1"), QStringLiteral("IED3")}));
    QCOMPARE(Iec61850DualNetworkPolicy::resolveSelectedIeds(
                 all, {Iec61850DualNetworkPolicy::noIedSelectedSentinel()}),
             QStringList());
}

void Iec61850DualNetworkPolicyTest::choosesFirstUnusedNetworkCard()
{
    const QStringList cards{QStringLiteral("Card A"), QStringLiteral("Card B"),
                            QStringLiteral("Card C")};
    QCOMPARE(Iec61850DualNetworkPolicy::firstUnusedNetworkCard(
                 cards, QStringLiteral("card a")),
             QStringLiteral("Card B"));
    QVERIFY(Iec61850DualNetworkPolicy::firstUnusedNetworkCard(
                {QStringLiteral("Card A")}, QStringLiteral("Card A")).isEmpty());
}

QTEST_APPLESS_MAIN(Iec61850DualNetworkPolicyTest)
#include "iec61850dualnetworkpolicytest.moc"
