#include "iec61850networkhealth.h"

namespace {

const Iec61850NetworkInterfaceSnapshot *findInterface(
    const QString &card,
    const QVector<Iec61850NetworkInterfaceSnapshot> &interfaces)
{
    for (const Iec61850NetworkInterfaceSnapshot &interface : interfaces) {
        for (const QString &name : interface.names) {
            if (name.compare(card, Qt::CaseInsensitive) == 0)
                return &interface;
        }
    }
    return nullptr;
}

} // namespace

bool Iec61850NetworkHealth::operator==(
    const Iec61850NetworkHealth &other) const
{
    return state == other.state && unavailableLegs == other.unavailableLegs
        && summary == other.summary;
}

Iec61850NetworkHealth Iec61850NetworkHealthPolicy::evaluate(
    const QVector<Iec61850NetworkMonitorTarget> &targets,
    const QVector<Iec61850NetworkInterfaceSnapshot> &interfaces)
{
    if (targets.isEmpty())
        return {};

    QStringList failures;
    QStringList unavailable;
    for (const Iec61850NetworkMonitorTarget &target : targets) {
        const QString leg = target.leg.trimmed().toUpper();
        const auto *interface = findInterface(target.netcard.trimmed(), interfaces);
        QString reason;
        if (!interface) {
            reason = QStringLiteral("%1网网卡“%2”不存在")
                         .arg(leg, target.netcard);
        } else if (!interface->administrativelyUp
                   || !interface->carrierRunning) {
            reason = QStringLiteral("%1网网卡“%2”链路已断开")
                         .arg(leg, target.netcard);
        } else if (!interface->ipv4Addresses.contains(target.localIp.trimmed())) {
            reason = QStringLiteral("%1网网卡“%2”缺少服务IP %3")
                         .arg(leg, target.netcard, target.localIp);
        }
        if (!reason.isEmpty()) {
            unavailable.append(leg);
            failures.append(reason);
        }
    }

    Iec61850NetworkHealth result;
    result.unavailableLegs = unavailable;
    if (failures.isEmpty()) {
        result.state = Iec61850NetworkHealthState::Healthy;
        QStringList legs;
        for (const auto &target : targets)
            legs.append(target.leg.trimmed().toUpper() + QStringLiteral("网"));
        result.summary = QStringLiteral("网络正常：%1可用").arg(legs.join('/'));
    } else if (failures.size() == targets.size()) {
        result.state = Iec61850NetworkHealthState::Disconnected;
        result.summary = QStringLiteral("网络中断：") + failures.join(QStringLiteral("；"));
    } else {
        result.state = Iec61850NetworkHealthState::Degraded;
        result.summary = QStringLiteral("网络降级：") + failures.join(QStringLiteral("；"));
    }
    return result;
}
