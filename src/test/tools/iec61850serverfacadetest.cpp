// IEC 61850 Server 公共门面回归：总召批量摘要必须对上层稳定可见。

#include <powercomm/iec61850/iec61850server.h>

#include <QMetaMethod>
#include <QtTest>

namespace {
bool hasSignal(const QMetaObject &metaObject, const char *name)
{
    for (int index = metaObject.methodOffset(); index < metaObject.methodCount(); ++index) {
        const QMetaMethod method = metaObject.method(index);
        if (method.methodType() == QMetaMethod::Signal && method.name() == name)
            return true;
    }
    return false;
}
} // namespace

class Iec61850ServerFacadeTest : public QObject
{
    Q_OBJECT

private slots:
    void generalInterrogationSummarySignalsArePublic();
    void perAssociationReportSignalsArePublic();
    void asyncShutdownIsPublic();
    void asyncUpdateReturnsOneActualResult();
    void asyncIedNetworkUpdateValidatesAndRejectsWhileStopped();
};

void Iec61850ServerFacadeTest::generalInterrogationSummarySignalsArePublic()
{
    const QMetaObject &metaObject = PowerComm::Iec61850::Iec61850Server::staticMetaObject;
    QVERIFY(hasSignal(metaObject, "generalInterrogationStarted"));
    QVERIFY(hasSignal(metaObject, "generalInterrogationFinished"));
}

void Iec61850ServerFacadeTest::perAssociationReportSignalsArePublic()
{
    const QMetaObject &metaObject = PowerComm::Iec61850::Iec61850Server::staticMetaObject;
    QVERIFY(hasSignal(metaObject, "associationConnected"));
    QVERIFY(hasSignal(metaObject, "associationDisconnected"));
    QVERIFY(hasSignal(metaObject, "reportControlStateChanged"));
    QVERIFY(hasSignal(metaObject, "reportSubmitted"));
}

void Iec61850ServerFacadeTest::asyncShutdownIsPublic()
{
    using Server = PowerComm::Iec61850::Iec61850Server;
    QVERIFY(hasSignal(Server::staticMetaObject, "shutdownFinished"));
    // 追加状态不能改变既有值；上层以此区分协议停止与线程退出。
    QCOMPARE(int(Server::Stopped), 0);
    QCOMPARE(int(Server::Starting), 1);
    QCOMPARE(int(Server::Running), 2);
    QVERIFY(Server::Stopping != Server::Stopped);
}

void Iec61850ServerFacadeTest::asyncUpdateReturnsOneActualResult()
{
    using Server = PowerComm::Iec61850::Iec61850Server;
    Server server;
    QSignalSpy finished(&server, &Server::dataUpdateFinished);
    QVERIFY(finished.isValid());
    QVERIFY(hasSignal(Server::staticMetaObject, "dataUpdateDelayed"));
    QCOMPARE(server.requestDataUpdate({}, {}, 1, 0, {}), quint64(0));
    const quint64 id = server.requestDataUpdate("IED", "IED/invalid", 1, 0, {}, 100);
    QVERIFY(id != 0);
    QCOMPARE(finished.size(), 0); // requestUpdate 永不等待 Worker，也不能同步回调。
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(finished.first().at(0).toULongLong(), id);
    QCOMPARE(qvariant_cast<Server::DataUpdateResult>(finished.first().at(1)), Server::DataUpdateResult::Rejected);
    server.cancelDataUpdate(id); // 完成后取消不能再通知一次。
    QTest::qWait(130);
    QCOMPARE(finished.size(), 1);
    QVERIFY(server.shutdownAndWait(2000));
}

void Iec61850ServerFacadeTest::asyncIedNetworkUpdateValidatesAndRejectsWhileStopped()
{
    using Server = PowerComm::Iec61850::Iec61850Server;
    Server server;
    QSignalSpy finished(&server, &Server::dataUpdateFinished);
    QCOMPARE(server.requestIedNetworkUpdate({}, "A", false), quint64(0));
    QCOMPARE(server.requestIedNetworkUpdate("IED", "C", false), quint64(0));

    const quint64 id = server.requestIedNetworkUpdate("IED", "a", false, 100);
    QVERIFY(id != 0);
    QCOMPARE(finished.size(), 0);
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(finished.first().at(0).toULongLong(), id);
    QCOMPARE(qvariant_cast<Server::DataUpdateResult>(finished.first().at(1)),
             Server::DataUpdateResult::Rejected);
    QVERIFY(server.shutdownAndWait(2000));
}

QTEST_GUILESS_MAIN(Iec61850ServerFacadeTest)
#include "iec61850serverfacadetest.moc"
