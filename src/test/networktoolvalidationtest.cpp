#include "core/networktool/networktoolvalidation.h"

#include <QtTest>

class NetworkToolValidationTest : public QObject
{
    Q_OBJECT
private slots:
    void acceptsIpv4AndDomain();
    void rejectsUnsafeOrUnsupportedTargets();
    void createsCaptureFilters();
};

void NetworkToolValidationTest::acceptsIpv4AndDomain()
{
    QVERIFY(NetworkTool::isValidTarget(QStringLiteral("192.168.1.10")));
    QVERIFY(NetworkTool::isValidTarget(QStringLiteral("ied-01.station.local")));
    QVERIFY(NetworkTool::isValidTarget(QStringLiteral(" localhost ")));
}

void NetworkToolValidationTest::rejectsUnsafeOrUnsupportedTargets()
{
    QVERIFY(!NetworkTool::isValidTarget(QString()));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("2001:db8::1")));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("127.0.0.1 && shutdown")));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("-invalid.example")));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("invalid-.example")));
}

void NetworkToolValidationTest::createsCaptureFilters()
{
    QCOMPARE(NetworkTool::captureFilter(QString(), 2404), QStringLiteral("tcp port 2404"));
    QCOMPARE(NetworkTool::captureFilter(QStringLiteral("192.168.1.10"), 102),
             QStringLiteral("host 192.168.1.10 and tcp port 102"));
}

QTEST_APPLESS_MAIN(NetworkToolValidationTest)
#include "networktoolvalidationtest.moc"
