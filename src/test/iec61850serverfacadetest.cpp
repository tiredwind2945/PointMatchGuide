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

QTEST_APPLESS_MAIN(Iec61850ServerFacadeTest)
#include "iec61850serverfacadetest.moc"
