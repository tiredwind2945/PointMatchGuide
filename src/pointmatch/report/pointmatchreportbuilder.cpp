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

namespace {

/// 将点匹配模块的后台验证结果精简为报告层通用值对象。
ReportBackendResult toReportBackendResult(const BackendVerifyResult &src)
{
    ReportBackendResult out;
    out.name = src.name;
    out.ioa = src.ioa;
    out.backendObject = src.backendObject;
    out.backendAction = src.backendAction;
    out.backendTime = src.backendTime;
    out.status = src.status;
    out.note = src.note;
    return out;
}

} // namespace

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

    const bool stationMode = d.mode == QLatin1String(ProjectMode::kStationRemoteCheck);
    const auto mappings = DBManager::instance().loadPointMappings(projectId);
    Q_UNUSED(events)
    Q_UNUSED(nameThreshold)
    Q_UNUSED(timeWindowSec)
    // 后台验证必须复用页面基于“模拟主站实收事件”的结果，报告不得再从点表测试值推演。
    const auto backend = stationMode ? backendResults : QVector<BackendVerifyResult>();
    for (const auto &b : backend)
        d.backendResults.append(toReportBackendResult(b));
    for (const auto &b : d.backendResults) {
        if (b.status == QLatin1String("PASS")) d.backendPass++;
        else if (b.status == QLatin1String("SUSPECT")) d.backendSuspect++;
        else d.backendNotFound++;
    }

    QMap<int, ReportTypeStat> typeMap;
    for (int t = PointType::YX; t <= PointType::YT; ++t)
        typeMap[t].type = pointTypeName(t);

    QDateTime firstTime, lastTime;
    for (const auto &m : mappings) {
        const int type = stationMode ? StationRemoteCheckPolicy::pointType(m)
            : (m.rcdPointType != 0 ? m.rcdPointType
                                   : (m.masterPointType != 0 ? m.masterPointType
                                                            : m.scdPointType));
        // 报告总数采用与自动对点页一致的“可测试点”口径。
        const bool testable = stationMode
            ? StationRemoteCheckPolicy::hasRcdScdMapping(m)
            : (m.id > 0 && m.mappingStatus != QLatin1String("UNMAPPED")
               && type >= PointType::YX && type <= PointType::YT
               && m.masterPointType == type && m.scdPointType == type
               && m.masterIoa > 0 && !m.scdReference.isEmpty());
        if (!testable)
            continue;

        const bool executed = m.checkStatus != QLatin1String("UNTESTED")
            && !m.lastTestTime.isEmpty();
        // 其他模式保持原有“只报告已执行记录”的语义，避免站内口径影响其它流程。
        if (!stationMode && !executed)
            continue;

        ReportTypeStat &ts = typeMap[type];
        ts.total++;
        d.total++;
        if (!executed) {
            ts.unexecuted++;
            d.unexecuted++;
            continue;
        }
        ts.executed++;
        d.executed++;

        ReportRow row;
        row.status = m.checkStatus;
        row.name   = stationMode ? m.rcdPointName
                                 : (!m.masterPointName.isEmpty() ? m.masterPointName
                                                                : m.rcdPointName);
        row.ioa    = stationMode ? StationRemoteCheckPolicy::protocolIoa(m) : m.masterIoa;
        row.ref    = m.scdReference;
        row.type   = pointTypeName(type);
        row.sent   = m.testValueSent;
        row.recv   = m.testValueRecv;
        row.error  = m.testError;
        row.testTime = m.lastTestTime;
        row.actionTime = m.actionTime;
        row.resetTime = m.resetTime;
        row.acceptanceTime = m.acceptanceTime;
        row.acceptorName = m.acceptorName;
        row.channelResults = m.channelResults;

        if (m.checkStatus == QLatin1String("PASS")) {
            d.pass++; ts.pass++;
        } else {
            d.fail++; ts.fail++;
            // 优先展示执行引擎持久化的真实原因，兼容异常空值时再回退。
            row.reason = m.testReason;
            if (row.reason.isEmpty()) {
                row.reason = m.checkStatus == QLatin1String("TIMEOUT")
                    ? QStringLiteral("等待接收超时")
                    : QStringLiteral("值/品质/时标不通过");
            }
        }

        // 后台验证结果：以同名同 IOA 回查后台验证记录，避免向报告层泄漏映射主键类型。
        for (const auto &b : d.backendResults) {
            if (!b.name.isEmpty() && b.name == row.name && b.ioa == row.ioa) {
                row.backendStatus = b.status;
                row.backendPointName = b.name;
                row.backendObject = b.backendObject;
                row.backendAction = b.backendAction;
                row.backendTime   = b.backendTime.isValid()
                    ? b.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz") : QString();
                if (row.reason.isEmpty() && b.status == "SUSPECT")
                    row.reason = b.note;
                break;
            }
        }
        d.rows.append(row);

        const QDateTime t = QDateTime::fromString(m.lastTestTime, "yyyy-MM-dd HH:mm:ss");
        if (t.isValid()) {
            if (!firstTime.isValid() || t < firstTime) firstTime = t;
            if (!lastTime.isValid() || t > lastTime) lastTime = t;
        }
    }

    // 耗时 = 首个已测点到最后已测点的跨度
    if (firstTime.isValid() && lastTime.isValid())
        d.elapsed = QString::number(firstTime.secsTo(lastTime)) + "s";

    d.rate = d.executed > 0 ? 100.0 * d.pass / d.executed : 0.0;
    for (auto &ts : typeMap) {
        ts.rate = ts.executed > 0 ? 100.0 * ts.pass / ts.executed : 0.0;
        d.typeStats.append(ts);
    }
    return d;
}
