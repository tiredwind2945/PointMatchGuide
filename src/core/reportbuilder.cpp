#include "reportbuilder.h"

#include "dbmanager.h"
#include "backendverifier.h"
#include "projectmode.h"

#include <QSettings>
#include <QDateTime>
#include <QFileInfo>
#include <QMap>

ReportData ReportBuilder::build(const QString &projectDir, int projectId,
                                const QVector<HistoryEvent> &events,
                                double nameThreshold, int timeWindowSec,
                                const QString &mode)
{
    ReportData d;
    d.mode = ProjectMode::normalize(mode);
    if (d.mode == QLatin1String(ProjectMode::kMasterSim))
        d.title = QStringLiteral("模拟主站预验收报告");
    else if (d.mode == QLatin1String(ProjectMode::kFormal))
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

    // 正式模式只能统计外部任务的厂站侧执行记录。该记录模型和通信协议尚未
    // 建立时返回空报告，禁止复用本地闭环结果冒充主厂站联调结果。
    if (d.mode == QLatin1String(ProjectMode::kFormal))
        return d;

    const auto mappings = DBManager::instance().loadPointMappings(projectId);
    const auto backend = d.mode == QLatin1String(ProjectMode::kStation)
        ? BackendVerifier::verify(events, mappings, nameThreshold, timeWindowSec)
        : QVector<BackendVerifyResult>();
    QMap<int, BackendVerifyResult> backendByMapping;
    for (const auto &b : backend)
        backendByMapping.insert(b.mappingId, b);

    QMap<int, ReportTypeStat> typeMap;
    for (int t = PointType::YX; t <= PointType::YT; ++t)
        typeMap[t].type = pointTypeName(t);

    QDateTime firstTime, lastTime;
    for (const auto &m : mappings) {
        // 只统计已测点
        if (m.checkStatus == "UNTESTED" || m.lastTestTime.isEmpty())
            continue;

        const int type = m.masterPointType != 0 ? m.masterPointType : m.scdPointType;
        ReportTypeStat &ts = typeMap[type];
        ts.total++;

        ReportRow row;
        row.status = m.checkStatus;
        row.name   = !m.masterPointName.isEmpty() ? m.masterPointName : m.rcdPointName;
        row.ioa    = m.masterIoa;
        row.ref    = m.scdReference;
        row.type   = pointTypeName(type);
        row.sent   = m.testValueSent;
        row.recv   = m.testValueRecv;
        row.error  = m.testError;
        row.testTime = m.lastTestTime;

        if (m.checkStatus == "PASS") {
            d.pass++; ts.pass++;
        } else {
            d.fail++; ts.fail++;
            row.reason = m.checkStatus == "TIMEOUT"
                ? "等待接收超时" : "值/品质/时标不通过";
        }

        // 后台验证结果
        if (backendByMapping.contains(m.id)) {
            const auto &b = backendByMapping.value(m.id);
            row.backendStatus = b.status;
            row.backendObject = b.backendObject;
            row.backendAction = b.backendAction;
            row.backendTime   = b.backendTime.isValid()
                ? b.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz") : QString();
            if (b.status == "PASS") d.backendPass++;
            else if (b.status == "SUSPECT") d.backendSuspect++;
            else d.backendNotFound++;
            if (row.reason.isEmpty() && b.status == "SUSPECT")
                row.reason = b.note;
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

    d.total = d.pass + d.fail;
    d.rate = d.total > 0 ? 100.0 * d.pass / d.total : 0.0;
    for (auto &ts : typeMap) {
        ts.rate = ts.total > 0 ? 100.0 * ts.pass / ts.total : 0.0;
        d.typeStats.append(ts);
    }
    return d;
}
