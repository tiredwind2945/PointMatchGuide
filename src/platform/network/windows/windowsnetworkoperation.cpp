#include "platform/network/common/qmlnetworkoperation.h"

namespace {
QString unsupported()
{
    return QStringLiteral("Windows 演示版不支持网络配置、系统对时和真实通信。");
}
}

QmlNetworkOperation::QmlNetworkOperation(QObject *parent, Launcher launcher)
    : QObject(parent), m_launcher(std::move(launcher)) {}
QmlNetworkOperation::~QmlNetworkOperation() = default;

void QmlNetworkOperation::start(const ReceiverNetworkPlan &, const Iec61850TimeSyncConfig &, quint16, bool)
{ emit finished(false, -1, unsupported()); }
void QmlNetworkOperation::startStatic104(const NetworkStaticConfiguration::Settings &)
{ emit finished(false, -1, unsupported()); }
void QmlNetworkOperation::startStatic104Batch(const QVector<NetworkStaticConfiguration::Settings> &)
{ emit finished(false, -1, unsupported()); }
void QmlNetworkOperation::startCombined(const QVector<NetworkStaticConfiguration::Settings> &,
                                         const ReceiverNetworkPlan &, const Iec61850TimeSyncConfig &,
                                         const Iec61850TimeSyncConfig &, quint16)
{ emit finished(false, -1, unsupported()); }
void QmlNetworkOperation::startCombined104(const QVector<NetworkStaticConfiguration::Settings> &,
                                            const Iec61850TimeSyncConfig &)
{ emit finished(false, -1, unsupported()); }
void QmlNetworkOperation::startTimeSync(const Iec61850TimeSyncConfig &)
{ emit finished(false, -1, unsupported()); }
void QmlNetworkOperation::continueCombined(bool) {}
void QmlNetworkOperation::stopTimeSync() {}
