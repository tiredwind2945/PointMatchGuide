#include "platform/network/common/iec61850networkhealth.h"

#include <QtTest>

class Iec61850NetworkHealthTest : public QObject
{
    Q_OBJECT
private slots:
    void healthyDualNetwork();
    void reportsDegradedAndDisconnected();
    void detectsMissingServiceAddressAndAlias();
};

void Iec61850NetworkHealthTest::healthyDualNetwork()
{
    const QVector<Iec61850NetworkMonitorTarget> targets{
        {"A", "eth0", "172.16.0.254"},
        {"B", "eth1", "172.17.0.254"}};
    const QVector<Iec61850NetworkInterfaceSnapshot> interfaces{
        {{"eth0", "A card"}, true, true, {"172.16.0.254"}},
        {{"eth1", "B card"}, true, true, {"172.17.0.254"}}};
    const auto health = Iec61850NetworkHealthPolicy::evaluate(targets, interfaces);
    QCOMPARE(health.state, Iec61850NetworkHealthState::Healthy);
    QVERIFY(health.unavailableLegs.isEmpty());
}

void Iec61850NetworkHealthTest::reportsDegradedAndDisconnected()
{
    const QVector<Iec61850NetworkMonitorTarget> targets{
        {"A", "eth0", "172.16.0.254"},
        {"B", "eth1", "172.17.0.254"}};
    QVector<Iec61850NetworkInterfaceSnapshot> interfaces{
        {{"eth0"}, true, true, {"172.16.0.254"}},
        {{"eth1"}, true, false, {"172.17.0.254"}}};
    auto health = Iec61850NetworkHealthPolicy::evaluate(targets, interfaces);
    QCOMPARE(health.state, Iec61850NetworkHealthState::Degraded);
    QCOMPARE(health.unavailableLegs, QStringList{"B"});
    QVERIFY(health.summary.contains(QStringLiteral("B网")));

    interfaces[0].administrativelyUp = false;
    health = Iec61850NetworkHealthPolicy::evaluate(targets, interfaces);
    QCOMPARE(health.state, Iec61850NetworkHealthState::Disconnected);
    QCOMPARE(health.unavailableLegs, QStringList({"A", "B"}));
}

void Iec61850NetworkHealthTest::detectsMissingServiceAddressAndAlias()
{
    const QVector<Iec61850NetworkMonitorTarget> targets{
        {"A", QStringLiteral("以太网 A"), "172.16.0.254"}};
    const QVector<Iec61850NetworkInterfaceSnapshot> interfaces{
        {{QStringLiteral("{GUID}"), QStringLiteral("以太网 A")},
         true, true, {"172.16.0.1"}}};
    const auto health = Iec61850NetworkHealthPolicy::evaluate(targets, interfaces);
    QCOMPARE(health.state, Iec61850NetworkHealthState::Disconnected);
    QVERIFY(health.summary.contains(QStringLiteral("缺少服务IP")));
}

QTEST_APPLESS_MAIN(Iec61850NetworkHealthTest)
#include "iec61850networkhealthtest.moc"
