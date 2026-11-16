#include "platform/network/common/networkstaticconfiguration.h"
#include <QtTest>
using namespace NetworkStaticConfiguration;
class NetworkStaticConfigurationTest : public QObject {
    Q_OBJECT
private slots:
    void validationAndSerialization()
    {
        const Settings valid{"eth0", "192.0.2.10", "255.255.255.0", "192.0.2.1"};
        QVERIFY(validate(valid).isEmpty());
        Settings decoded;
        QVERIFY(decode(encode(valid), &decoded));
        QCOMPARE(decoded.ip, valid.ip); QCOMPARE(decoded.gateway, valid.gateway);
        NetworkInterfaceInfo actual; actual.name = valid.netcard; actual.ip = valid.ip;
        actual.netmask = valid.mask; actual.gateway = valid.gateway; actual.valid = true;
        QVERIFY(verify(valid, actual).isEmpty());
        actual.gateway.clear(); QVERIFY(!verify(valid, actual).isEmpty());
        actual.gateway = valid.gateway; actual.netmask = "255.255.0.0"; QVERIFY(!verify(valid, actual).isEmpty());
        actual.ipv4Entries.append({valid.ip, valid.mask}); QVERIFY(verify(valid, actual).isEmpty());
        actual.ipv4Addresses = {valid.ip, "192.0.2.11"}; QVERIFY(!verify(valid, actual).isEmpty());
        auto invalid = valid; invalid.mask = "255.0.255.0"; QVERIFY(!validate(invalid).isEmpty());
        invalid = valid; invalid.gateway = "198.51.100.1"; QVERIFY(!validate(invalid).isEmpty());
        invalid = valid; invalid.gateway = invalid.ip; QVERIFY(!validate(invalid).isEmpty());
        invalid = valid; invalid.gateway = "192.0.2.255"; QVERIFY(!validate(invalid).isEmpty());
        invalid = valid; invalid.netcard = "eth\n0"; QVERIFY(!validate(invalid).isEmpty());
        auto json = encode(valid); json.remove("gateway"); QVERIFY(!decode(json, &decoded));
        int calls = 0;
        QVERIFY(!apply(invalid, [&](const QString &, const QStringList &) {
            ++calls; return Result{true, {}, {}};
        }).success);
        QCOMPARE(calls, 0);
    }
    void networkManagerRollback_data()
    {
        QTest::addColumn<int>("failAt"); QTest::addColumn<int>("count");
        QTest::newRow("success") << 0 << 7;
        QTest::newRow("profile read") << 2 << 2;
        QTest::newRow("modify") << 6 << 6;
        QTest::newRow("activation restores profile") << 7 << 9;
        QTest::newRow("rollback fails") << 8 << 8;
        QTest::newRow("restore activation fails") << 9 << 9;
    }
    void networkManagerRollback()
    {
        QFETCH(int, failAt); QFETCH(int, count);
        const Settings settings{"eth2", "192.0.2.10", "255.255.255.0", "192.0.2.1"};
        const QString uuid("11111111-2222-3333-4444-555555555555");
        int calls = 0; QStringList rollback;
        const auto result = apply(settings, [&](const QString &, const QStringList &args) {
            ++calls;
            if (calls == 8) rollback = args;
            if (calls == failAt || (failAt >= 8 && calls == 7)) return Result{false, "failed", {}};
            if (calls == 1) return Result{true, {}, uuid};
            if (calls == 2) return Result{true, {}, "auto"};
            if (calls == 3 || calls == 4) return Result{true, {}, ""};
            if (calls == 5) return Result{true, {}, "no"};
            if (calls == 6 && !args.contains("192.0.2.10/24")) return Result{false, "wrong mask", {}};
            return Result{true, {}, {}};
        });
        QCOMPARE(calls, count); QCOMPARE(result.success, failAt == 0);
        if (calls >= 8) QVERIFY(rollback.contains("auto"));
        if (failAt == 7) QVERIFY(result.error.contains("已恢复原配置"));
        if (failAt == 8) QVERIFY(result.error.contains("恢复原配置也失败"));
    }
};
QTEST_GUILESS_MAIN(NetworkStaticConfigurationTest)
#include "networkstaticconfigurationtest.moc"
