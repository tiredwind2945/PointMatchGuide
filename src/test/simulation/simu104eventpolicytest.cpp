#include "simulation/core/simu104eventpolicy.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition) qCritical() << message;
    return condition;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (!check(shouldSuppressSimu104ProtocolEvent(QStringLiteral("收到总召激活确认")),
               "GI protocol events must be suppressed")) return 1;
    if (!check(!shouldSuppressSimu104ProtocolEvent(QStringLiteral("TCP 已连接")),
               "ordinary communication events must remain visible")) return 1;
    if (!check(!shouldSuppressSimu104ProtocolEvent(QString()),
               "empty event must not be treated as a GI event")) return 1;
    if (!check(!shouldDisplaySimu104ReceivedData(true)
               && shouldDisplaySimu104ReceivedData(false),
               "received data must only be displayed outside GI")) return 1;
    return 0;
}
