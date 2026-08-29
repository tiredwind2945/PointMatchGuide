#include "core/iec61850clientreadinesspolicy.h"

#include <QCoreApplication>
#include <QDebug>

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
    const Iec61850ClientReadinessConfig config{
        QStringLiteral("192.168.10.10"), QStringLiteral("192.168.10.20"), true};
    const QVector<Iec61850ClientReceiverSession> ready{
        {1, QStringLiteral("192.168.10.10"), QStringLiteral("IED_A"), true, true},
        {2, QStringLiteral("192.168.10.20"), QStringLiteral("IED_A"), true, true}};

    bool ok = true;
    ok &= check(Iec61850ClientReadinessPolicy::roleForRemoteIp(
                    QStringLiteral("192.168.10.10"), config)
                    == Iec61850ClientRole::RemoteDevice,
                "remote device IP role");
    ok &= check(Iec61850ClientReadinessPolicy::isForwardingReady(
                    QStringLiteral("IED_A"), ready, config),
                "both clients with enabled reports must be ready");

    ok &= check(!Iec61850ClientReadinessPolicy::isForwardingReady(
                    QStringLiteral("IED_B"), ready, config),
                "report readiness must be isolated by IED");

    QVector<Iec61850ClientReceiverSession> backendDisabled = ready;
    backendDisabled[1].reportEnabled = false;
    ok &= check(!Iec61850ClientReadinessPolicy::isForwardingReady(
                    QStringLiteral("IED_A"), backendDisabled, config),
                "disabled backend report must block dual client forwarding");

    Iec61850ClientReadinessConfig compatibility = config;
    compatibility.requireDualClientReport = false;
    ok &= check(Iec61850ClientReadinessPolicy::isForwardingReady(
                    QStringLiteral("IED_A"), backendDisabled, compatibility),
                "compatibility policy accepts one report-enabled client");
    return ok ? 0 : 1;
}
