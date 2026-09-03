#include "platform/network/common/networkconfigurationexecutor.h"

#include <QAbstractSocket>
#include <QHostAddress>

namespace {

bool isIpv4(const QString &text)
{
    QHostAddress address;
    return address.setAddress(text.trimmed())
        && address.protocol() == QAbstractSocket::IPv4Protocol;
}

bool isContiguousNetmask(const QString &text)
{
    bool ok = false;
    const quint32 mask = QHostAddress(text.trimmed()).toIPv4Address(&ok);
    if (!ok)
        return false;
    const quint32 inverted = ~mask;
    return mask != 0 && (inverted & (inverted + 1u)) == 0;
}

} // namespace

namespace NetworkConfigurationExecutor {

QString validate(const NetworkConfigurationRequest &request)
{
    if (request.interfaceName.trimmed().isEmpty())
        return QStringLiteral("网卡名不能为空");
    if (!isIpv4(request.ip))
        return QStringLiteral("IP 地址不合法");
    if (!isIpv4(request.netmask) || !isContiguousNetmask(request.netmask))
        return QStringLiteral("子网掩码不合法");
    if (!request.gateway.trimmed().isEmpty() && !isIpv4(request.gateway))
        return QStringLiteral("网关地址不合法");
    return {};
}

} // namespace NetworkConfigurationExecutor
