#include "logconfiguration.h"

PowerComm::Logging::LogManagerConfig pointMatchLogConfiguration()
{
    PowerComm::Logging::LogManagerConfig config;
    config.publishAllStreams = true;
    config.contextCategoryPrefixes = QStringList{
        QStringLiteral("log.project"), QStringLiteral("log.import"),
        QStringLiteral("log.validate"), QStringLiteral("log.comm"),
        QStringLiteral("log.sim"), QStringLiteral("log.ptm"),
        QStringLiteral("log.file"), QStringLiteral("powercomm.import"),
        QStringLiteral("powercomm.validate"), QStringLiteral("powercomm.comm"),
        QStringLiteral("powercomm.sim"), QStringLiteral("powercomm.file")};
    config.packetCategorySuffixes = {
        {QStringLiteral("log.comm.packet.103"), QStringLiteral("103")},
        {QStringLiteral("log.comm.packet.104"), QStringLiteral("104")},
        {QStringLiteral("log.comm.packet.mms"), QStringLiteral("mms")},
        {QStringLiteral("log.comm.packet.ntp"), QStringLiteral("ntp")},
        {QStringLiteral("powercomm.comm.packet.103"), QStringLiteral("103")},
        {QStringLiteral("powercomm.comm.packet.104"), QStringLiteral("104")},
        {QStringLiteral("powercomm.comm.packet.mms"), QStringLiteral("mms")},
        {QStringLiteral("powercomm.comm.packet.ntp"), QStringLiteral("ntp")}};
    config.performanceCategoryPrefixes = QStringList{
        QStringLiteral("log.performance"),
        QStringLiteral("powercomm.performance")};
    config.globalOnlyPerformanceCategoryPrefixes = QStringList{
        QStringLiteral("log.performance.runtime.summary")};
    config.releaseFilterRules = QStringList{
        QStringLiteral("log.*.debug=false"),
        QStringLiteral("powercomm.*.debug=false"),
        QStringLiteral("default.debug=false")};
    return config;
}
