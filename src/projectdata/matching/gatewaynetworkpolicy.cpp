#include "gatewaynetworkpolicy.h"

#include <QRegularExpression>

bool GatewayNetworkTarget::isValid() const
{
    return !iedName.isEmpty()
        && (networkLeg == QLatin1String("A") || networkLeg == QLatin1String("B"));
}

GatewayNetworkTarget gatewayNetworkTarget(const QString &reference)
{
    // Reference 是业务身份，点号和数据库主键都可能随 RCD 版本变化。
    static const QRegularExpression pattern(
        QStringLiteral("^Gate\\.LD0\\.([A-Za-z0-9_]+)\\.net([AB]?)Err$"));
    const QRegularExpressionMatch match = pattern.match(reference.trimmed());
    return {match.captured(1), match.hasMatch() && match.captured(2).isEmpty()
                ? QStringLiteral("A") : match.captured(2)};
}
