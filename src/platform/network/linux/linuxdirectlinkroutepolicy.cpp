#include "linuxdirectlinkroutepolicy.h"
#include "platform/network/common/iec61850networkvalidation.h"

#include <QRegularExpression>

namespace {

bool isSafeInterfaceName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_.:-]+$"));
    return pattern.match(name.trimmed()).hasMatch();
}

} // namespace

QString LinuxDirectLinkRoutePolicy::validate(const LinuxDirectLinkRouteConfig &config)
{
    const QString addressError = Iec61850NetworkValidation::validateClientReceivers(
        config.remoteDeviceIp, config.monitoringBackendIp, true);
    if (!addressError.isEmpty())
        return addressError;
    if (!isSafeInterfaceName(config.remoteDeviceInterface))
        return QStringLiteral("远动机对应网卡名称为空或包含不安全字符");
    if (!isSafeInterfaceName(config.monitoringBackendInterface))
        return QStringLiteral("监控后台对应网卡名称为空或包含不安全字符");
    if (config.remoteDeviceInterface.trimmed() == config.monitoringBackendInterface.trimmed())
        return QStringLiteral("双直连需要两张不同的物理网卡");
    return {};
}
