#include "platform/network/linux/linuxdirectlinkroutepolicy.h"

#include <QCoreApplication>
#include <QDebug>
#include <QStringList>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const LinuxDirectLinkRouteConfig valid{
        QStringLiteral("192.168.1.10"), QStringLiteral("enp3s0"),
        QStringLiteral("192.168.1.11"), QStringLiteral("enp4s0")};
    bool ok = true;
    // 路由入口复用页面规则，包括必填及宽松解析器曾接受的 IPv4 缩写。
    for (const QString &ip : QStringList{"", "192.168.1", "3232235786", "192.168.1.256",
                                         "192.168.001.10", "127.0.0.1", "240.1.1.1"}) {
        auto invalid = valid;
        invalid.remoteDeviceIp = ip;
        ok &= check(!LinuxDirectLinkRoutePolicy::validate(invalid).isEmpty(),
                    "invalid remote cannot reach route application");
        invalid = valid;
        invalid.monitoringBackendIp = ip;
        ok &= check(!LinuxDirectLinkRoutePolicy::validate(invalid).isEmpty(),
                    "invalid backend cannot reach route application");
    }
    ok &= check(LinuxDirectLinkRoutePolicy::validate(valid).isEmpty(),
                "valid direct-link route configuration");

    auto sameIp = valid;
    sameIp.monitoringBackendIp = sameIp.remoteDeviceIp;
    ok &= check(!LinuxDirectLinkRoutePolicy::validate(sameIp).isEmpty(),
                "same remote IP must be rejected");

    auto sameInterface = valid;
    sameInterface.monitoringBackendInterface = sameInterface.remoteDeviceInterface;
    ok &= check(!LinuxDirectLinkRoutePolicy::validate(sameInterface).isEmpty(),
                "same interface must be rejected");

    auto unsafeInterface = valid;
    unsafeInterface.remoteDeviceInterface = QStringLiteral("enp3s0; rm -rf /");
    ok &= check(!LinuxDirectLinkRoutePolicy::validate(unsafeInterface).isEmpty(),
                "unsafe interface characters must be rejected");

    auto nonIpv4 = valid;
    nonIpv4.remoteDeviceIp = QStringLiteral("2001:db8::1");
    ok &= check(!LinuxDirectLinkRoutePolicy::validate(nonIpv4).isEmpty(),
                "IPv6 endpoint must be rejected");

    auto multicast = valid;
    multicast.monitoringBackendIp = QStringLiteral("239.1.1.1");
    ok &= check(!LinuxDirectLinkRoutePolicy::validate(multicast).isEmpty(),
                "multicast endpoint must be rejected");
    return ok ? 0 : 1;
}
