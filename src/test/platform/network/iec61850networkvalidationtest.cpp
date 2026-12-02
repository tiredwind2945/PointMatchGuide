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

    const QString addressLabel = QStringLiteral("测试 IP");
    for (const QString &ip : QStringList{"0.0.0.0", "0.1.2.3", "127.0.0.1", "192.168.1.10",
                                       "224.0.0.1", "255.255.255.255", " 192.168.1.10 "}) {
        check(Iec61850NetworkValidation::validateIpv4Address(ip, addressLabel).isEmpty(),
              qPrintable("valid IPv4 syntax without address-role restrictions: " + ip));
    }
    const QStringList invalidAddresses{
        "", "  ", "192.168.1", "192.168.1.", "192.168.1.256", "256.0.0.1",
        "192.168.001.10", "192.168.1.00", "00.1.2.3", "192.168..10", "192.168.1.10.1",
        "192.168. 1.10", "192.168.1.-1", "+192.168.1.10", "192.168.1.10\n/24",
        "1", "3232235786", "0xc0a8010a", "::1", "::ffff:192.168.1.10",
        "192.168.1.10/24", "192.168.1.10:102", "host.local"};
    for (const QString &ip : invalidAddresses) {
        const QString error = Iec61850NetworkValidation::validateIpv4Address(ip, addressLabel);
        check(!error.isEmpty() && error.startsWith(addressLabel),
              qPrintable("reject invalid IPv4 syntax with field label: " + ip));
    }
    check(Iec61850NetworkValidation::validateIpv4Address("", addressLabel)
              == addressLabel + QStringLiteral("不能为空。"), "required IPv4 uses generic empty error");
    check(Iec61850NetworkValidation::validateIpv4Address("  ", addressLabel, false).isEmpty(),
          "optional IPv4 can be empty");
    check(!Iec61850NetworkValidation::validateIpv4Address("192.168.1.", addressLabel, false).isEmpty(),
          "optional non-empty IPv4 still needs complete syntax");
    check(Iec61850NetworkValidation::validateClientAddress("", addressLabel, true)
              == addressLabel + QStringLiteral("不能为空。"),
          "required client address uses generic empty error");

    const QString maskLabel = QStringLiteral("测试掩码");
    for (int prefix = 1; prefix <= 32; ++prefix) {
        const quint32 mask = 0xffffffffU << (32 - prefix);
        const QString text = QStringLiteral("%1.%2.%3.%4")
            .arg(mask >> 24).arg((mask >> 16) & 0xffU).arg((mask >> 8) & 0xffU).arg(mask & 0xffU);
        check(Iec61850NetworkValidation::validateSubnetMask(text, maskLabel).isEmpty(),
              qPrintable("accept contiguous non-zero subnet mask: " + text));
    }
    for (const QString &mask : QStringList{"", "0.0.0.0", "255.0.255.0", "0.255.255.255",
                                         "255.255.255.1", "255.255.255.256", "255.255.255",
                                         "4294967040", "0xffffff00", "255.255.255.000",
                                         "255.255.255.0/24", "/24", "not-a-mask"}) {
        const QString error = Iec61850NetworkValidation::validateSubnetMask(mask, maskLabel);
        check(!error.isEmpty() && error.startsWith(maskLabel),
              qPrintable("reject invalid subnet mask with field label: " + mask));
    }
    check(Iec61850NetworkValidation::validateSubnetMask(" 255.255.255.0 ", maskLabel).isEmpty(),
          "subnet mask permits surrounding whitespace");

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
    for (const QString &mask : QStringList{"4294967040", "0xffffff00", "255.255.255.000"}) {
        invalidMask.mask = mask;
        check(Iec61850NetworkValidation::validate(invalidMask)
                  == QStringLiteral("请输入合法且连续的子网掩码。"),
              qPrintable("static settings use strict subnet-mask syntax and keep error text: " + mask));
    }
    auto singleHost = noGateway;
    singleHost.mask = QStringLiteral("255.255.255.255");
    check(Iec61850NetworkValidation::validate(singleHost).isEmpty(),
          "single-host /32 mask remains supported");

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
    check(Iec61850NetworkValidation::validateDualNetwork(valid, networkB).isEmpty(),
          "same A/B network card is accepted");

    check(Iec61850NetworkValidation::isSameSubnet(
              QStringLiteral("10.1.2.3"), QStringLiteral("10.1.2.200"),
              QStringLiteral("255.255.255.0")),
          "same subnet is recognized");
    check(!Iec61850NetworkValidation::isSameSubnet(
              QStringLiteral("10.1.2.3"), QStringLiteral("10.1.3.3"),
              QStringLiteral("255.255.255.0")),
          "different subnet is rejected");
    check(Iec61850NetworkValidation::isSubnetBroadcast("192.0.2.11", "192.0.2.9", "255.255.255.252"),
          "broadcast of the selected /30 is rejected");
    check(!Iec61850NetworkValidation::isSubnetBroadcast("192.0.3.255", "192.0.2.9", "255.255.255.0"),
          "the local prefix does not classify addresses in another subnet");
    check(!Iec61850NetworkValidation::isSubnetBroadcast("192.0.2.9", "192.0.2.8", "255.255.255.254"),
          "both endpoints of a /31 can be used");
    check(!Iec61850NetworkValidation::isSubnetBroadcast("192.0.2.9", "192.0.2.9", "255.255.255.255"),
          "a /32 host route has no directed broadcast");

    return failures == 0 ? 0 : 1;
}
