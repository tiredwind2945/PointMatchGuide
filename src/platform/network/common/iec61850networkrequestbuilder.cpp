#include "platform/network/common/iec61850networkrequestbuilder.h"

namespace {

/// 组装单条网腿：主 IP 取字段填写值，所选 IED 的当前侧 IP 作为副 IP。
Iec61850NetworkApplyLeg makeLeg(const QString &name,
                                const Iec61850NetworkSettings &network,
                                bool useB,
                                const QVector<Iec61850IedAddressRow> &iedRows)
{
    Iec61850NetworkApplyLeg leg;
    leg.name = name;
    leg.network = network;
    for (const Iec61850IedAddressRow &row : iedRows) {
        if (!row.selected)
            continue;
        const QString ip = useB ? row.ipB.trimmed() : row.ipA.trimmed();
        if (!ip.isEmpty() && !leg.iedIps.contains(ip))
            leg.iedIps.append(ip);
    }
    return leg;
}

} // namespace

Iec61850NetworkApplyRequest buildIec61850NetworkApplyRequest(
    const Iec61850NetworkSettings &networkA,
    const Iec61850NetworkSettings &networkB,
    bool useBNetwork,
    bool dualNetworkEnabled,
    const QVector<Iec61850IedAddressRow> &iedRows,
    quint16 listenPort)
{
    Iec61850NetworkApplyRequest request;
    request.listenPort = listenPort;
    if (dualNetworkEnabled) {
        request.legs.append(makeLeg(QStringLiteral("A网"), networkA, false, iedRows));
        request.legs.append(makeLeg(QStringLiteral("B网"), networkB, true, iedRows));
    } else {
        const bool useB = useBNetwork;
        request.legs.append(makeLeg(useB ? QStringLiteral("B网") : QStringLiteral("A网"),
                                    useB ? networkB : networkA, useB, iedRows));
    }
    return request;
}