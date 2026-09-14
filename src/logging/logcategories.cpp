#include "logcategories.h"

namespace PointMatchGuide::Logging {

Q_LOGGING_CATEGORY(appCategory, "log.app")
Q_LOGGING_CATEGORY(projectCategory, "log.project")
Q_LOGGING_CATEGORY(databaseCategory, "log.db")
Q_LOGGING_CATEGORY(importCategory, "log.import")
Q_LOGGING_CATEGORY(validationCategory, "log.validate")
Q_LOGGING_CATEGORY(communicationCategory, "log.comm")
Q_LOGGING_CATEGORY(iec104PacketCategory, "log.comm.packet.104")
Q_LOGGING_CATEGORY(iec103PacketCategory, "log.comm.packet.103")
Q_LOGGING_CATEGORY(mmsPacketCategory, "log.comm.packet.mms")
Q_LOGGING_CATEGORY(ntpPacketCategory, "log.comm.packet.ntp")
Q_LOGGING_CATEGORY(simulationCategory, "log.sim")
Q_LOGGING_CATEGORY(pointMatchCategory, "log.ptm")
Q_LOGGING_CATEGORY(fileCategory, "log.file")
Q_LOGGING_CATEGORY(userCategory, "log.user")
Q_LOGGING_CATEGORY(runtimePerformanceCategory, "log.performance.runtime")
Q_LOGGING_CATEGORY(runtimePerformanceSummaryCategory, "log.performance.runtime.summary")
Q_LOGGING_CATEGORY(iec61850PerformanceCategory, "log.performance.iec61850")

} // namespace PointMatchGuide::Logging
