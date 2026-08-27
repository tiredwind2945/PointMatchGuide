#include "networktoolvalidation.h"
#include <QHostAddress>
#include <QRegularExpression>
namespace NetworkTool {
bool isValidTarget(const QString &target)
{
    const QString value = target.trimmed();
    if (value.isEmpty() || value.size() > 253) return false;
    QHostAddress address;
    if (address.setAddress(value)) return address.protocol() == QAbstractSocket::IPv4Protocol;
    static const QRegularExpression pattern(QStringLiteral(
        R"(^(?=.{1,253}$)(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\.)*[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?$)"));
    return pattern.match(value).hasMatch();
}
QString captureFilter(const QString &target, quint16 port)
{
    return target.trimmed().isEmpty() ? QStringLiteral("tcp port %1").arg(port)
        : QStringLiteral("host %1 and tcp port %2").arg(target.trimmed()).arg(port);
}
} // namespace NetworkTool
