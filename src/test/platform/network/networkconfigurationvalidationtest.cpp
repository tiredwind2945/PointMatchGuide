#include "platform/network/common/networkconfigurationexecutor.h"

#include <QtTest>

Q_DECLARE_METATYPE(NetworkConfigurationRequest)

class NetworkConfigurationValidationTest : public QObject
{
    Q_OBJECT

private slots:
    void acceptsValidStaticConfiguration();
    void acceptsBoundaryHostMask();
    void rejectsInvalidInputs_data();
    void rejectsInvalidInputs();
};

void NetworkConfigurationValidationTest::acceptsValidStaticConfiguration()
{
    const NetworkConfigurationRequest request{
        QStringLiteral("eth0"), QStringLiteral("192.168.10.2"),
        QStringLiteral("255.255.255.0"), QStringLiteral("192.168.10.1")};
    QVERIFY(NetworkConfigurationExecutor::validate(request).isEmpty());

    NetworkConfigurationRequest withoutGateway = request;
    withoutGateway.gateway.clear();
    QVERIFY(NetworkConfigurationExecutor::validate(withoutGateway).isEmpty());
}

void NetworkConfigurationValidationTest::acceptsBoundaryHostMask()
{
    const NetworkConfigurationRequest request{
        QStringLiteral("eth0"), QStringLiteral("10.0.0.8"),
        QStringLiteral("255.255.255.255"), {}};
    QVERIFY(NetworkConfigurationExecutor::validate(request).isEmpty());
}

void NetworkConfigurationValidationTest::rejectsInvalidInputs_data()
{
    QTest::addColumn<NetworkConfigurationRequest>("request");
    QTest::addColumn<QString>("expectedError");

    QTest::newRow("empty-interface")
        << NetworkConfigurationRequest{
               {}, QStringLiteral("192.168.1.2"),
               QStringLiteral("255.255.255.0"), {}}
        << QStringLiteral("网卡名不能为空");
    QTest::newRow("invalid-ip")
        << NetworkConfigurationRequest{
               QStringLiteral("eth0"), QStringLiteral("300.1.1.1"),
               QStringLiteral("255.255.255.0"), {}}
        << QStringLiteral("IP 地址不合法");
    QTest::newRow("ipv6")
        << NetworkConfigurationRequest{
               QStringLiteral("eth0"), QStringLiteral("::1"),
               QStringLiteral("255.255.255.0"), {}}
        << QStringLiteral("IP 地址不合法");
    QTest::newRow("non-contiguous-mask")
        << NetworkConfigurationRequest{
               QStringLiteral("eth0"), QStringLiteral("192.168.1.2"),
               QStringLiteral("255.0.255.0"), {}}
        << QStringLiteral("子网掩码不合法");
    QTest::newRow("zero-mask")
        << NetworkConfigurationRequest{
               QStringLiteral("eth0"), QStringLiteral("192.168.1.2"),
               QStringLiteral("0.0.0.0"), {}}
        << QStringLiteral("子网掩码不合法");
    QTest::newRow("invalid-gateway")
        << NetworkConfigurationRequest{
               QStringLiteral("eth0"), QStringLiteral("192.168.1.2"),
               QStringLiteral("255.255.255.0"), QStringLiteral("gateway")}
        << QStringLiteral("网关地址不合法");
}

void NetworkConfigurationValidationTest::rejectsInvalidInputs()
{
    QFETCH(NetworkConfigurationRequest, request);
    QFETCH(QString, expectedError);
    QCOMPARE(NetworkConfigurationExecutor::validate(request), expectedError);
}

QTEST_APPLESS_MAIN(NetworkConfigurationValidationTest)

#include "networkconfigurationvalidationtest.moc"
