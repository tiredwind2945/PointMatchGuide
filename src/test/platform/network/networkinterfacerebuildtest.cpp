#include "platform/network/common/networkinterfacerebuild.h"
#include "platform/network/common/receivernetworkplan.h"
#include <QJsonArray>
#include <QMap>
#include <QtTest>

namespace {
struct Fake {
    QMap<QString, QString> cards{{"eth0", "old0"}, {"eth1", "old1"}};
    QJsonObject journal;
    QStringList restored;
    QString failSnapshot, failApply, failRestore, failVerify;
    bool failFirstPersist = false;
    bool failClearAfterWriting = false;
    NetworkInterfaceRebuild::Backend backend()
    {
        return {
            [this](const auto &target, QJsonObject *snapshot) {
                if (target.interfaceName == failSnapshot) return QStringLiteral("snapshot error");
                *snapshot = {{"identity", target.interfaceName}, {"value", cards.value(target.interfaceName)}};
                return QString();
            },
            [this](const auto &target, const auto &) {
                cards[target.interfaceName] = target.configuration.value("value").toString();
                return target.interfaceName == failApply ? QStringLiteral("apply error") : QString();
            },
            [this](const auto &target, const auto &snapshot) {
                restored.append(target.interfaceName);
                if (target.interfaceName == failRestore || snapshot.value("identity") != target.interfaceName)
                    return QStringLiteral("restore error");
                cards[target.interfaceName] = snapshot.value("value").toString();
                return QString();
            },
            [this](const auto &target, const auto &) {
                return target.interfaceName == failVerify ? QStringLiteral("verify error") : QString();
            },
            [this](const auto &state) {
                if (failFirstPersist) { failFirstPersist = false; return QStringLiteral("persist error"); }
                journal = state;
                if (state.isEmpty() && failClearAfterWriting) {
                    failClearAfterWriting = false;
                    return QStringLiteral("uncertain commit");
                }
                return QString();
            }
        };
    }
};
QVector<NetworkInterfaceRebuild::Target> targets()
{
    return {{"eth0", {{"value", "new0"}}}, {"eth1", {{"value", "new1"}}}};
}
}

class NetworkInterfaceRebuildTest : public QObject {
    Q_OBJECT
private slots:
    void success();
    void snapshotAndJournalFailure();
    void partialFailureAndRecovery();
    void verifyFailureAndInvalidJournal();
    void finalizationFailure();
    void uncertainCommitKeepsRecoveryRecord();
    void stagedMigrationAndRecovery();
    void stagedCleanupReadbackPreventsPartialActivation();
    void forgetsOldReplacementJournalsWithoutReplay_data();
    void forgetsOldReplacementJournalsWithoutReplay();
    void planTargets();
    void static104BatchRollback();
};
void NetworkInterfaceRebuildTest::static104BatchRollback()
{
    QVector<NetworkInterfaceRebuild::Target> batch;
    const QVector<NetworkStaticConfiguration::Settings> settings{
        {"eth0", "192.0.2.10", "255.255.255.0", "192.0.2.1"},
        {"eth1", "198.51.100.10", "255.255.255.0", "198.51.100.1"}};
    QVERIFY(NetworkInterfaceRebuild::targetsForStatic104(settings, &batch).isEmpty());
    QCOMPARE(batch.size(), 2);
    QCOMPARE(batch[1].configuration.value("gateway").toString(), QString("198.51.100.1"));
    Fake fake;
    auto backend = fake.backend();
    QStringList steps;
    backend.prepare = [&fake, &steps](const auto &target, const auto &) {
        steps.append("prepare " + target.interfaceName);
        fake.cards[target.interfaceName].clear();
        return QString();
    };
    backend.clearForRestore = [&fake, &steps](const auto &target, const auto &) {
        steps.append("clear " + target.interfaceName);
        fake.cards[target.interfaceName].clear();
        return QString();
    };
    backend.apply = [&fake](const auto &target, const auto &) {
        fake.cards[target.interfaceName] = target.configuration.value("ip").toString();
        return target.interfaceName == "eth1" ? QStringLiteral("injected") : QString();
    };
    QVERIFY(!NetworkInterfaceRebuild::apply(batch, fake.journal, backend).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
    QCOMPARE(steps, QStringList({"prepare eth0", "prepare eth1", "clear eth1", "clear eth0"}));
    QVERIFY(fake.journal.isEmpty());
    auto duplicate = settings;
    duplicate[1].netcard = duplicate[0].netcard;
    QVERIFY(!NetworkInterfaceRebuild::targetsForStatic104(duplicate, &batch).isEmpty());
}
void NetworkInterfaceRebuildTest::stagedMigrationAndRecovery()
{
    Fake fake;
    auto backend = fake.backend();
    QStringList operations;
    bool failClear = false;
    backend.prepare = [&](const auto &target, const auto &) {
        operations << "clear " + target.interfaceName;
        fake.cards[target.interfaceName].clear();
        return QString();
    };
    backend.apply = [&](const auto &target, const auto &) {
        operations << "apply " + target.interfaceName;
        if (!fake.cards.value(target.interfaceName).isEmpty()) return QStringLiteral("not cleared");
        fake.cards[target.interfaceName] = target.configuration.value("value").toString();
        return target.interfaceName == fake.failApply ? QStringLiteral("injected") : QString();
    };
    backend.clearForRestore = [&](const auto &target, const auto &) {
        operations << "reset " + target.interfaceName;
        if (failClear) return QStringLiteral("injected recovery interruption");
        fake.cards[target.interfaceName].clear(); return QString();
    };
    fake.failApply = "eth1"; failClear = true;
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, backend).isEmpty());
    QCOMPARE(operations.mid(0, 4), QStringList({"clear eth0", "clear eth1", "apply eth0", "apply eth1"}));
    QVERIFY(fake.journal.value("staged").toBool());
    failClear = false;
    QVERIFY(NetworkInterfaceRebuild::recover(fake.journal, backend).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
    QVERIFY(fake.journal.isEmpty());
}
void NetworkInterfaceRebuildTest::stagedCleanupReadbackPreventsPartialActivation()
{
    Fake fake;
    auto backend = fake.backend();
    QStringList operations;
    backend.prepare = [&](const auto &target, const auto &) {
        operations << "clear " + target.interfaceName;
        fake.cards[target.interfaceName].clear();
        return QString();
    };
    backend.verifyCleared = [&](const auto &target, const auto &) {
        operations << "read " + target.interfaceName;
        return target.interfaceName == "eth1" ? QStringLiteral("residual addresses") : QString();
    };
    backend.apply = [&](const auto &target, const auto &) {
        operations << "activate " + target.interfaceName;
        return QString();
    };
    backend.clearForRestore = [](const auto &, const auto &) { return QString(); };
    const auto error = NetworkInterfaceRebuild::apply(targets(), {}, backend);
    QVERIFY2(error.contains("eth1") && error.contains("residual addresses"), qPrintable(error));
    QCOMPARE(operations, QStringList({"clear eth0", "clear eth1", "read eth0", "read eth1"}));
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
    QVERIFY(fake.journal.isEmpty());
}
void NetworkInterfaceRebuildTest::forgetsOldReplacementJournalsWithoutReplay_data()
{
    QTest::addColumn<QJsonObject>("config");
    QTest::newRow("direct61850") << QJsonObject{{"direct", true}, {"directIedOnly", true}};
    QTest::newRow("static104") << QJsonObject{{"kind", "static104"}, {"direct", false}};
}
void NetworkInterfaceRebuildTest::forgetsOldReplacementJournalsWithoutReplay()
{
    QFETCH(QJsonObject, config);
    Fake fake;
    const auto original = fake.cards;
    const QJsonArray entries{QJsonObject{{"interface", "eth0"}, {"configuration", config},
        {"snapshot", QJsonObject{{"identity", "eth0"}}}}};
    fake.journal = {{"version", 1}, {"phase", "pending"}, {"staged", true}, {"started", 1}, {"entries", entries}};
    auto backend = fake.backend();
    bool forgotten = false;
    QVERIFY(!NetworkInterfaceRebuild::recover(fake.journal, backend).isEmpty());
    QVERIFY(fake.restored.isEmpty());
    auto mixed = fake.journal;
    auto both = entries;
    both.append(QJsonObject{{"interface", "eth1"}, {"configuration", QJsonObject{{"direct", false}}},
        {"snapshot", QJsonObject{{"identity", "eth1"}}}});
    mixed.insert("entries", both);
    QVERIFY(!NetworkInterfaceRebuild::forgetReplacementJournal(mixed, backend.persist, &forgotten).isEmpty());
    QVERIFY(!forgotten);
    fake.failFirstPersist = true;
    QVERIFY(!NetworkInterfaceRebuild::forgetReplacementJournal(fake.journal, backend.persist, &forgotten).isEmpty());
    QVERIFY(!forgotten && !fake.journal.isEmpty());
    const auto error = NetworkInterfaceRebuild::forgetReplacementJournal(fake.journal, backend.persist, &forgotten);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(forgotten && fake.journal.isEmpty());
    QCOMPARE(fake.cards, original);
    QVERIFY(fake.restored.isEmpty());
}
void NetworkInterfaceRebuildTest::success()
{
    Fake fake;
    QVERIFY(NetworkInterfaceRebuild::apply(targets(), fake.journal, fake.backend()).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("new0"));
    QCOMPARE(fake.cards.value("eth1"), QString("new1"));
    QVERIFY(fake.journal.isEmpty());
}
void NetworkInterfaceRebuildTest::snapshotAndJournalFailure()
{
    Fake fake;
    fake.failSnapshot = "eth1";
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, fake.backend()).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QVERIFY(fake.journal.isEmpty());
    fake.failSnapshot.clear();
    fake.failFirstPersist = true;
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, fake.backend()).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    auto duplicated = targets();
    duplicated[1].interfaceName = "eth0";
    QVERIFY(!NetworkInterfaceRebuild::apply(duplicated, fake.journal, fake.backend()).isEmpty());
    auto shared = fake.backend();
    const auto readSnapshot = shared.snapshot;
    shared.snapshot = [readSnapshot](const auto &target, QJsonObject *snapshot) {
        const auto error = readSnapshot(target, snapshot);
        snapshot->insert("uuid", "same-profile"); return error;
    };
    shared.prepare = [](const auto &, const auto &) { return QString(); };
    shared.clearForRestore = shared.prepare;
    QVERIFY(NetworkInterfaceRebuild::apply(targets(), fake.journal, shared).contains("同一活动连接"));
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QVERIFY(fake.journal.isEmpty());
}
void NetworkInterfaceRebuildTest::partialFailureAndRecovery()
{
    Fake fake;
    fake.failApply = "eth1";
    fake.failRestore = "eth0";
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, fake.backend()).isEmpty());
    QCOMPARE(fake.restored, QStringList({"eth1", "eth0"}));
    QCOMPARE(fake.cards.value("eth0"), QString("new0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
    QVERIFY(!fake.journal.isEmpty());
    const auto pending = fake.journal;
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, fake.backend()).isEmpty());
    QCOMPARE(fake.journal, pending);
    fake.failRestore.clear();
    QVERIFY(NetworkInterfaceRebuild::recover(fake.journal, fake.backend()).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
    QVERIFY(fake.journal.isEmpty());
}
void NetworkInterfaceRebuildTest::verifyFailureAndInvalidJournal()
{
    Fake fake;
    fake.failVerify = "eth0";
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, fake.backend()).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
    QVERIFY(fake.journal.isEmpty());
    QVERIFY(!NetworkInterfaceRebuild::recover({{"version", 1}, {"phase", "pending"},
        {"started", 3}, {"entries", QJsonArray{QJsonObject{}}}}, fake.backend()).isEmpty());
}
void NetworkInterfaceRebuildTest::finalizationFailure()
{
    Fake fake;
    auto backend = fake.backend();
    backend.finalize = [] { return QStringLiteral("finalize error"); };
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, backend).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
    QVERIFY(fake.journal.isEmpty());
}
void NetworkInterfaceRebuildTest::uncertainCommitKeepsRecoveryRecord()
{
    Fake fake;
    fake.failClearAfterWriting = true;
    fake.failRestore = "eth0";
    bool commitReady = false;
    auto backend = fake.backend();
    backend.finalize = [&commitReady] { commitReady = true; return QString(); };
    backend.beginRollback = [&commitReady] { commitReady = false; };
    QVERIFY(!NetworkInterfaceRebuild::apply(targets(), fake.journal, backend).isEmpty());
    QVERIFY(!commitReady);
    QVERIFY(!fake.journal.isEmpty());
    fake.failRestore.clear();
    QVERIFY(NetworkInterfaceRebuild::recover(fake.journal, backend).isEmpty());
    QCOMPARE(fake.cards.value("eth0"), QString("old0"));
    QCOMPARE(fake.cards.value("eth1"), QString("old1"));
}
void NetworkInterfaceRebuildTest::planTargets()
{
    ReceiverNetworkPlan plan;
    plan.directLink = true;
    plan.rebuildInterfaces = true;
    ReceiverNetworkLeg leg{"A", "eth0", "255.255.255.0", {"192.0.2.100", "192.0.2.101"},
        {{"192.0.2.1", "eth0", "192.0.2.100", "255.255.255.0"},
         {"198.51.100.1", "eth1", "198.51.100.100", "255.255.255.0"}}};
    plan.legs.append(leg);
    QVector<NetworkInterfaceRebuild::Target> result;
    QVERIFY(NetworkInterfaceRebuild::targetsForPlan(plan, &result).isEmpty());
    QCOMPARE(result.size(), 2);
    QCOMPARE(result[0].interfaceName, QString("eth0"));
    QCOMPARE(result[0].configuration.value("addresses").toArray(), QJsonArray({"192.0.2.100", "192.0.2.101"}));
    QCOMPARE(result[1].configuration.value("addresses").toArray(), QJsonArray({"198.51.100.100"}));
    QCOMPARE(result[1].configuration.value("peers").toArray(), QJsonArray({"198.51.100.1"}));
    plan.legs[0].peers[1].localGateway = "198.51.100.254";
    QVERIFY(NetworkInterfaceRebuild::targetsForPlan(plan, &result).isEmpty());
    QCOMPARE(result[1].configuration.value("gateway").toString(), QString("198.51.100.254"));
    plan.legs[0].peers.append({"198.51.100.2", "eth1", "198.51.100.100", "255.255.255.0", "198.51.100.254"});
    QVERIFY(NetworkInterfaceRebuild::targetsForPlan(plan, &result).isEmpty());
    QCOMPARE(result.size(), 2);
    QCOMPARE(result[1].configuration.value("peers").toArray(), QJsonArray({"198.51.100.1", "198.51.100.2"}));
    plan.legs[0].peers.swapItemsAt(0, 1);
    QVERIFY(!NetworkInterfaceRebuild::targetsForPlan(plan, &result).isEmpty());
    plan.legs[0].peers.swapItemsAt(0, 1);
    plan.reserved104Interface = "eth1";
    QVERIFY(!NetworkInterfaceRebuild::targetsForPlan(plan, &result).isEmpty());
    QVERIFY(result.isEmpty());

    ReceiverNetworkPlan dual;
    dual.rebuildInterfaces = true;
    dual.legs = {{"A", "eth0", "255.255.255.0", {"192.0.2.100", "192.0.2.101"}, {{"192.0.2.1", "eth0"}}},
                 {"B", "eth0", "255.255.255.0", {"198.51.100.100", "198.51.100.101"}, {{"198.51.100.1", "eth0"}}}};
    QVERIFY(NetworkInterfaceRebuild::targetsForPlan(dual, &result).isEmpty());
    QCOMPARE(result.size(), 1);
    QCOMPARE(result[0].configuration.value("addresses").toArray(), QJsonArray({"192.0.2.100", "192.0.2.101", "198.51.100.100", "198.51.100.101"}));
    QCOMPARE(result[0].configuration.value("peers").toArray(), QJsonArray({"192.0.2.1", "198.51.100.1"}));
    dual.legs[1].gateway = "198.51.100.254";
    dual.legs[1].routeViaGateway = true;
    QVERIFY(NetworkInterfaceRebuild::targetsForPlan(dual, &result).isEmpty());
    QCOMPARE(result[0].configuration.value("gateway").toString(), QString("198.51.100.254"));
    QCOMPARE(result[0].configuration.value("gatewayIp").toString(), QString("198.51.100.100"));
    QCOMPARE(result[0].configuration.value("peerGateways").toObject().value("198.51.100.1").toString(), QString("198.51.100.254"));
    ReceiverNetworkPlan decoded;
    QVERIFY(ReceiverNetworkPlanPolicy::decode(ReceiverNetworkPlanPolicy::encode(dual), &decoded));
    QCOMPARE(decoded.legs[1].gateway, dual.legs[1].gateway);
    dual.legs[0].gateway = "192.0.2.254";
    QVERIFY(!NetworkInterfaceRebuild::targetsForPlan(dual, &result).isEmpty());
}
QTEST_MAIN(NetworkInterfaceRebuildTest)
#include "networkinterfacerebuildtest.moc"
