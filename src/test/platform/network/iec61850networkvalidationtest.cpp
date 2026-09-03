#include "platform/network/common/iec61850networkvalidation.h"

#include <QCoreApplication>
#include <QDebug>
#include <QStringList>

namespace {
int failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        qCritical() << "FAIL:" << message;
        ++failures;
    }
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // 已有 DHCP/主地址排在前面时，辅助本机 IP 和 IED IP 齐全即可启动。
    const QStringList bound{"10.1.1.50", "172.16.0.100", "172.16.0.101"};
    check(Iec61850NetworkValidation::validateBoundServiceAddresses(
        "172.16.0.100", {"172.16.0.101"}, bound).isEmpty(), "secondary local IP is accepted");
    check(!Iec61850NetworkValidation::validateBoundServiceAddresses(
        "172.16.0.102", {"172.16.0.101"}, bound).isEmpty(), "missing local address blocks startup");
    check(!Iec61850NetworkValidation::validateBoundServiceAddresses(
        "172.16.0.100", {"172.16.0.102"}, bound).isEmpty(), "missing IED address blocks startup");
    check(!Iec61850NetworkValidation::validateBoundServiceAddresses(
        "", {}, bound).isEmpty(), "empty local address blocks startup");
    check(!Iec61850NetworkValidation::validateBoundServiceAddresses(
        "172.16.0.100", {"172.16.0.101"}, {}).isEmpty(), "empty actual address set blocks startup");

    // 接收方输入必须保持四段 IPv4 语义，不能被宽松解析器补全成其他地址。
    const QStringList invalidClients{
        "192.168.1", "192.168.1.", "192.168.1.256", "1", "3232235786",
        "192.168.001.10", "0xc0a8010a", "::1", "::ffff:192.168.1.10",
        "192.168.1.10/24", "192.168.1.10:102", "host.local", "192.168. 1.10",
        "0.0.0.0", "0.1.2.3", "127.0.0.1", "224.0.0.1", "239.1.1.1",
        "240.0.0.1", "255.255.255.255"};
    for (const QString &ip : invalidClients) {
        check(!Iec61850NetworkValidation::validateClientReceivers(ip, "10.1.1.2").isEmpty(),
              qPrintable("reject invalid remote: " + ip));
        check(!Iec61850NetworkValidation::validateClientReceivers("10.1.1.2", ip).isEmpty(),
              qPrintable("reject invalid backend: " + ip));
    }
    check(Iec61850NetworkValidation::validateClientReceivers("", "").isEmpty(),
          "role identification remains optional without direct link");
    check(Iec61850NetworkValidation::validateClientReceivers("", "192.168.1.11").isEmpty(),
          "one identified receiver remains supported");
    check(!Iec61850NetworkValidation::validateClientReceivers("", "192.168.1.11", true).isEmpty(),
          "direct link requires remote address");
    check(!Iec61850NetworkValidation::validateClientReceivers("192.168.1.10", "  ", true).isEmpty(),
          "direct link requires backend address");
    check(!Iec61850NetworkValidation::validateClientReceivers(
              " 192.168.1.10 ", "192.168.1.10").isEmpty(), "duplicate addresses rejected");
    check(Iec61850NetworkValidation::validateClientReceivers(
              " 192.168.1.10 ", "192.168.1.11", true).isEmpty(), "valid pair trims whitespace");
    check(Iec61850NetworkValidation::validateClientReceivers(
              "1.0.0.1", "223.255.255.254", true).isEmpty(), "valid unicast boundaries");
    check(Iec61850NetworkValidation::validateClientReceivers(
              "10.1.1.0", "10.1.1.255", true).isEmpty(),
          "do not assume a subnet mask from the last octet");

    Iec61850NetworkSettings valid{
        QStringLiteral("Ethernet 1"), QStringLiteral("192.168.10.20"),
        QStringLiteral("255.255.255.0"), QStringLiteral("192.168.10.1")};
    check(Iec61850NetworkValidation::validate(valid).isEmpty(),
          "valid static network settings");

    for (const QString &ip : QStringList{"0.0.0.0", "127.0.0.1", "224.0.0.1"}) {
        auto invalidLocal = valid;
        invalidLocal.ip = ip;
        check(!Iec61850NetworkValidation::validate(invalidLocal).isEmpty(),
              qPrintable("reject invalid local service address: " + ip));
    }

    Iec61850NetworkSettings noGateway = valid;
    noGateway.gateway.clear();
    check(Iec61850NetworkValidation::validate(noGateway).isEmpty(),
          "empty gateway is allowed");

    // 独立网络工具仍会应用网关，不能因接收方方案忽略网关而放宽这里的校验。
    for (const QString &gateway : QStringList{"192.168.20.1", "not-an-ip"}) {
        auto invalidGateway = valid;
        invalidGateway.gateway = gateway;
        check(!Iec61850NetworkValidation::validate(invalidGateway).isEmpty(),
              "standalone network settings still reject invalid or off-subnet gateway");
    }

    Iec61850NetworkSettings invalidIp = valid;
    invalidIp.ip = QStringLiteral("192.168.10.999");
    check(!Iec61850NetworkValidation::validate(invalidIp).isEmpty(),
          "invalid IPv4 is rejected");

    Iec61850NetworkSettings invalidMask = valid;
    invalidMask.mask = QStringLiteral("255.0.255.0");
    check(!Iec61850NetworkValidation::validate(invalidMask).isEmpty(),
          "non-contiguous mask is rejected");

    Iec61850NetworkSettings broadcast = valid;
    broadcast.ip = QStringLiteral("192.168.10.255");
    check(!Iec61850NetworkValidation::validate(broadcast).isEmpty(),
          "broadcast address is rejected");

    Iec61850NetworkSettings networkB{
        QStringLiteral("Ethernet 2"), QStringLiteral("192.168.20.20"),
        QStringLiteral("255.255.255.0"), QStringLiteral("192.168.20.1")};
    check(Iec61850NetworkValidation::validateDualNetwork(valid, networkB).isEmpty(),
          "independent A/B networks are accepted");
    networkB.netcard = valid.netcard;
    check(!Iec61850NetworkValidation::validateDualNetwork(valid, networkB).isEmpty(),
          "same A/B network card is rejected");

    check(Iec61850NetworkValidation::isSameSubnet(
              QStringLiteral("10.1.2.3"), QStringLiteral("10.1.2.200"),
              QStringLiteral("255.255.255.0")),
          "same subnet is recognized");
    check(!Iec61850NetworkValidation::isSameSubnet(
              QStringLiteral("10.1.2.3"), QStringLiteral("10.1.3.3"),
              QStringLiteral("255.255.255.0")),
          "different subnet is rejected");

    return failures == 0 ? 0 : 1;
}
