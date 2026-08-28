#include "core/iec61850networkvalidation.h"

#include <QCoreApplication>
#include <QDebug>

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

    Iec61850NetworkSettings valid{
        QStringLiteral("Ethernet 1"), QStringLiteral("192.168.10.20"),
        QStringLiteral("255.255.255.0"), QStringLiteral("192.168.10.1")};
    check(Iec61850NetworkValidation::validate(valid).isEmpty(),
          "valid static network settings");

    Iec61850NetworkSettings noGateway = valid;
    noGateway.gateway.clear();
    check(Iec61850NetworkValidation::validate(noGateway).isEmpty(),
          "empty gateway is allowed");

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
