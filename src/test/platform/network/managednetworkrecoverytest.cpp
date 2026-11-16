#include "platform/network/common/managednetworkrecovery.h"
#include <QJsonArray>
#include <QtTest>

class ManagedNetworkRecoveryTest : public QObject {
    Q_OBJECT
private slots:
    void rebuildSummary()
    {
        QVERIFY(!ManagedNetworkRecovery::fromRebuildState({}).needsRecovery());
        const QJsonObject valid{{"version", 1}, {"phase", "pending"}, {"started", 1},
            {"entries", QJsonArray{QJsonObject{{"interface", "eth1"}}, QJsonObject{{"interface", "eth2"}}}}};
        const auto pending = ManagedNetworkRecovery::fromRebuildState(valid);
        QVERIFY(pending.known); QVERIFY(pending.needsRecovery()); QCOMPARE(pending.resources.size(), 2);
        auto invalid = valid; invalid.insert("started", 3);
        QVERIFY(!ManagedNetworkRecovery::fromRebuildState(invalid).known);
        invalid = valid; invalid.insert("started", 0.5);
        QVERIFY(!ManagedNetworkRecovery::fromRebuildState(invalid).known);
        invalid = valid; invalid.insert("entries", QJsonArray{QJsonObject{{"interface", "bad/name"}}});
        QVERIFY(!ManagedNetworkRecovery::fromRebuildState(invalid).known);
    }
    void separate104Card()
    {
        const QJsonObject address{{"kind", "address"}, {"key", "192.0.2.101"},
            {"original", QJsonValue(QJsonValue::Null)}, {"applied", QJsonObject{{"dev", "eth0"}}}};
        const QJsonObject global{{"kind", "sysctl"}, {"key", "net.ipv4.conf.all.arp_ignore"},
            {"original", 1}, {"applied", 0}};
        const QJsonObject state{{"version", 1}, {"phase", "committed"}, {"resources", QJsonArray{address, global}}};
        QVERIFY(ManagedNetworkRecovery::validate104CardState(state, "eth9").isEmpty());
        QVERIFY(!ManagedNetworkRecovery::validate104CardState(state, "eth0").isEmpty());
        auto pending = state; pending.insert("phase", "pending");
        QVERIFY(!ManagedNetworkRecovery::validate104CardState(pending, "eth9").isEmpty());
    }
};
QTEST_GUILESS_MAIN(ManagedNetworkRecoveryTest)
#include "managednetworkrecoverytest.moc"
