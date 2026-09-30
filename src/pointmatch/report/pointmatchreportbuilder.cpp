#include "pointmatch/report/pointmatchreportbuilder.h"

#include "projectdata/pointtypes.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "pointmatch/common/core/projectmode.h"
#include "store/facade/dbmanager.h"
#include "pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h"

#include <QSettings>
#include <QDateTime>
#include <QFileInfo>
#include <QMap>

ReportData PointMatchReportBuilder::build(const QString &projectDir, int projectId,
                                          const QVector<HistoryEvent> &events,
                                          double nameThreshold, int timeWindowSec,
                                          const QString &mode,
                                          const QVector<BackendVerifyResult> &backendResults)
{
    ReportData d;
    d.mode = ProjectMode::normalize(mode);
    if (d.mode == QLatin1String(ProjectMode::kMasterStationSimulation))
        d.title = QStringLiteral("模拟主站预验收报告");
    else if (d.mode == QLatin1String(ProjectMode::kMasterStationPointMatch))
        d.title = QStringLiteral("主厂站自动对点厂站侧执行报告");
    else
        d.title = QStringLiteral("站内远动校核验收报告");
    d.generatedTime = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");

    // 工程信息
    if (!projectDir.isEmpty()) {
        QSettings info(projectDir + "/project_info.ini", QSettings::IniFormat);
        d.projectName   = info.value("Info/name").toString();
        d.station       = info.value("Info/stationName").toString();
        d.manufacturer  = info.value("Info/manufacturer").toString();
        d.createTime    = info.value("Info/createTime").toString();
    }
    // 电压等级从 SCD 文件名提取（简化：由主窗口传入显示名，这里留空亦可）
    d.voltage = QString();

    if (d.mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        return PointMatchReport::buildMasterStation(d,
            DBManager::instance().loadLatestMasterStationPointMatchRun(projectId),
            DBManager::instance().loadLatestMasterStationPointMatchResults(projectId));
    }

    Q_UNUSED(events)
    Q_UNUSED(nameThreshold)
    Q_UNUSED(timeWindowSec)
    return buildSnapshot(d, DBManager::instance().loadPointMappings(projectId), backendResults);
}
