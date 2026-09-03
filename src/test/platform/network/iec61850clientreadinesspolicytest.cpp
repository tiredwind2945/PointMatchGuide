#include "platform/network/common/iec61850clientreadinesspolicy.h"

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
        QStringLiteral("192.168.10.10"), QStringLiteral("192.168.10.20")};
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
                "one or more connected associations must be ready");

    ok &= check(!Iec61850ClientReadinessPolicy::isForwardingReady(
                    QStringLiteral("IED_B"), ready, config),
                "readiness must be isolated by IED");

    // 就绪只要求连接：RptEna 状态不影响转发准入。
    QVector<Iec61850ClientReceiverSession> noRptEna = ready;
    noRptEna[0].reportEnabled = false;
    noRptEna[1].reportEnabled = false;
    ok &= check(Iec61850ClientReadinessPolicy::isForwardingReady(
                    QStringLiteral("IED_A"), noRptEna, config),
                "connected client without RptEna must still allow forwarding");

    // 未连接（即使 RptEna 曾启用）仍不得转发。
    QVector<Iec61850ClientReceiverSession> disconnected = ready;
    disconnected[0].connected = false;
    disconnected[1].connected = false;
    ok &= check(!Iec61850ClientReadinessPolicy::isForwardingReady(
                    QStringLiteral("IED_A"), disconnected, config),
                "disconnected association must block forwarding");

    // isRoleReady 同样只要求该角色至少一个已连接 association。
    QVector<Iec61850ClientReceiverSession> roleWithoutRptEna = ready;
    roleWithoutRptEna[0].reportEnabled = false;
    roleWithoutRptEna[1].reportEnabled = false;
    ok &= check(Iec61850ClientReadinessPolicy::isRoleReady(
                    Iec61850ClientRole::RemoteDevice, QStringLiteral("IED_A"),
                    roleWithoutRptEna, config),
                "role ready relies on connected association only");
    QVector<Iec61850ClientReceiverSession> roleDisconnected = disconnected;
    ok &= check(!Iec61850ClientReadinessPolicy::isRoleReady(
                    Iec61850ClientRole::MonitoringBackend, QStringLiteral("IED_A"),
                    roleDisconnected, config),
                "role with no connected association is not ready");

    ok &= check(Iec61850ClientReadinessPolicy::readinessError(
                    QStringLiteral("IED_B"), ready, config)
                    .contains(QStringLiteral("已连接")),
                "readiness error mentions connected client requirement");
    return ok ? 0 : 1;
}
