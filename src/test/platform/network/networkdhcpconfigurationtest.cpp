#include "platform/network/common/networkdhcpconfiguration.h"
#include <QtTest>

using namespace NetworkDhcpConfiguration;

class NetworkDhcpConfigurationTest : public QObject {
    Q_OBJECT
private slots:
    void rejectsInvalidInput()
    {
        int calls = 0;
        const Runner runner = [&](const QString &, const QStringList &) {
            ++calls;
            return Result{true, {}, {}};
        };
        for (const auto backend : {Backend::Windows, Backend::NetworkManager}) {
            for (const QString &name : {QString(), QString("  "), QString("eth\n0"),
                                       QString(257, 'x'), QString(QChar(0))})
                QVERIFY(!apply(name, backend, runner).success);
            QVERIFY(!apply("eth0", backend, {}).success);
        }
        QCOMPARE(calls, 0);
        QVERIFY(validateInterface(QString(256, 'x')).isEmpty());
    }

    void windowsTargetsOnlySelectedInterface()
    {
        int calls = 0;
        const auto result = apply("  以太网 2  ", Backend::Windows,
            [&](const QString &program, const QStringList &args) {
                ++calls;
                const bool correct = program == "netsh" && args == QStringList{
                    "interface", "ipv4", "set", "address", "name=以太网 2", "source=dhcp"};
                return Result{correct, correct ? QString() : QString("wrong target"), {}};
            });
        QVERIFY(result.success);
        QCOMPARE(calls, 1);
        const auto failure = apply("Ethernet", Backend::Windows,
            [](const QString &, const QStringList &) { return Result{false, "access denied", {}}; });
        QVERIFY(!failure.success);
        QCOMPARE(failure.error, QString("access denied"));
    }

    void networkManagerSuccessAndFailures_data()
    {
        QTest::addColumn<int>("failAt");
        QTest::addColumn<QString>("uuid");
        QTest::addColumn<int>("callsExpected");
        const QString uuid("11111111-2222-3333-4444-555555555555");
        QTest::newRow("normal") << 0 << uuid << 3;
        QTest::newRow("query failed") << 1 << uuid << 1;
        QTest::newRow("no active profile") << 0 << QString("--") << 1;
        QTest::newRow("ambiguous profiles") << 0 << (uuid + '\n' + uuid) << 1;
        QTest::newRow("modify failed") << 2 << uuid << 2;
        QTest::newRow("activation failed after save") << 3 << uuid << 3;
    }
    void networkManagerSuccessAndFailures()
    {
        QFETCH(int, failAt);
        QFETCH(QString, uuid);
        QFETCH(int, callsExpected);
        int calls = 0;
        bool correct = true;
        const auto result = apply("eth2", Backend::NetworkManager,
            [&](const QString &program, const QStringList &args) {
                ++calls;
                correct &= program == "nmcli";
                if (calls == 1) correct &= args == QStringList{"-g", "GENERAL.CON-UUID", "device", "show", "eth2"};
                if (calls == 2) correct &= args == QStringList{"connection", "modify", "uuid", uuid,
                    "ipv4.method", "auto", "ipv4.addresses", "", "ipv4.gateway", ""};
                if (calls == 3) correct &= args == QStringList{"--wait", "15", "connection", "up", "uuid", uuid, "ifname", "eth2"};
                return calls == failAt ? Result{false, "injected failure", {}}
                                      : Result{true, {}, calls == 1 ? uuid : QString()};
            });
        QVERIFY(correct);
        QCOMPARE(calls, callsExpected);
        QCOMPARE(result.success, failAt == 0 && callsExpected == 3);
        if (!result.success) QVERIFY(!result.error.isEmpty());
        if (failAt == 3) QVERIFY(result.error.contains("已保存 DHCP 配置"));
    }
};
QTEST_GUILESS_MAIN(NetworkDhcpConfigurationTest)
#include "networkdhcpconfigurationtest.moc"
