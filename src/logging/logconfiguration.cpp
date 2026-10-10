#include "logconfiguration.h"
#include <QSettings>
#include <QStandardPaths>

PowerComm::Logging::LogManagerConfig pointMatchLogConfiguration(const QString &settingsPath)
{
    PowerComm::Logging::LogManagerConfig config;
    config.publishAllStreams = true;
    config.prefixPacketEntries = true;
    config.globalRetentionDays = 30;
    const QString path = settingsPath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/logging.ini" : settingsPath;
    const QSettings settings(path, QSettings::IniFormat);
    bool valid = false;
    const int days = settings.value("storage/retentionDays", 30).toInt(&valid);
    if (valid && days >= 0 && days <= 3650) config.globalRetentionDays = days;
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
