#include "pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h"

#include "projectdata/pointtypes.h"

#include <QHash>
#include <QJsonDocument>
#include <QMap>
#include <QSet>

namespace {
QString localTime(const QDateTime &time, bool milliseconds = false)
{
    return time.isValid() ? time.toLocalTime().toString(milliseconds
        ? QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")
        : QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString();
}

QString qualityText(quint8 quality)
{
    return QStringLiteral("0x%1").arg(
        QString::number(quality, 16).rightJustified(2, QLatin1Char('0')).toUpper());
}

quint64 sourceKey(int type, quint32 ioa)
{
    return (quint64(quint32(type)) << 32)
        | quint32(normalize104Ioa(type, int(ioa)));
}

bool unexecuted(const QString &status)
{
    return status == QLatin1String("PAUSED") || status == QLatin1String("CANCELLED")
        || status == QLatin1String("PENDING") || status == QLatin1String("NOT_RECEIVED");
}

ReportRow resultRow(const MasterStationPointMatchResult &result)
{
    ReportRow row;
    row.status = result.status;
    row.name = result.pointName;
    row.ioa = int(result.ioa);
    row.ref = result.reference;
    row.type = pointTypeName(result.pointType);
    row.recv = result.receivedValue;
    row.converted = result.convertedValue;
    row.quality = qualityText(result.quality);
    row.ied = result.iedName;
    row.reason = result.reason;
    row.testTime = localTime(result.timestamp, true);
    return row;
}
}

namespace PointMatchReport {

ReportData buildMasterStation(const ReportData &base,
                              const MasterStationPointMatchRunRecord &run,
                              const QVector<MasterStationPointMatchResult> &results,
                              const QVector<MasterStationTaskEvent> &events)
{
    ReportData data = base;
    data.rows.clear();
    data.typeStats.clear();
    data.auditRows.clear();
    data.lifecycleRows.clear();
    data.total = data.executed = data.pass = data.fail = data.paused = data.unexecuted = 0;
    data.rate = 0.0;
    data.runId = run.id;
    data.taskId = run.taskId;
    data.operatorName = run.operatorName;
    data.taskBasis = run.basis.isEmpty() ? QString()
        : QString::fromUtf8(QJsonDocument(run.basis).toJson(QJsonDocument::Indented));
    const auto project = run.basis.value(QStringLiteral("project")).toObject();
    if (project.contains(QStringLiteral("name"))) data.projectName = project.value(QStringLiteral("name")).toString();
    if (project.contains(QStringLiteral("createdAt"))) data.createTime = project.value(QStringLiteral("createdAt")).toString();
    data.runState = run.state;
    data.runStartTime = localTime(run.startedAt);
    data.runFinishTime = localTime(run.finishedAt);
    data.elapsed.clear();
    if (run.startedAt.isValid() && (run.finishedAt.isValid() || run.state == QLatin1String("RUNNING"))) {
        const QDateTime end = run.finishedAt.isValid()
            ? run.finishedAt : QDateTime::currentDateTime();
        data.elapsed = QStringLiteral("%1s").arg(qMax<qint64>(0, run.startedAt.secsTo(end)));
    }
    if (run.startedAt.isValid() && !run.finishedAt.isValid() && run.state == QLatin1String("INTERRUPTED"))
        data.contextNotes.append(QStringLiteral("实际中断时间未知，恢复检测事件的时间不作为运行结束时间或耗时。"));
    data.contextNotes.append(QStringLiteral("厂站侧本地模型更新结果；主站验收结论未提供。UPDATED 仅表示本地模型更新成功，不表示网关机或主站已接收、验收通过。"));

    QMap<int, ReportTypeStat> typeMap;
    for (int type : {PointType::YX, PointType::YC})
        typeMap[type].type = pointTypeName(type);
    auto appendRow = [&](const ReportRow &row, int type) {
        data.rows.append(row);
        ReportTypeStat &stat = typeMap[type];
        if (stat.type.isEmpty()) stat.type = pointTypeName(type);
        ++stat.total;
        if (row.status == QLatin1String("UPDATED")) {
            ++data.pass;
            ++stat.pass;
        } else if (unexecuted(row.status)) {
            if (row.status == QLatin1String("PAUSED")) ++data.paused;
        } else {
            ++data.fail;
            ++stat.fail;
        }
    };

    QVector<MasterStationTaskPoint> points;
    QHash<int, int> pointById;
    QHash<quint64, int> pointBySource;
    QSet<quint64> ambiguousSources;
    for (const auto &point : run.points) {
        if (pointById.contains(point.masterPointId)) continue;
        const int index = points.size();
        pointById.insert(point.masterPointId, index);
        points.append(point);
        const auto key = sourceKey(point.pointType, point.ioa);
        if (pointBySource.contains(key)) ambiguousSources.insert(key);
        else pointBySource.insert(key, index);
    }
    auto taskIndex = [&](const MasterStationPointMatchResult &result) {
        const auto key = sourceKey(result.pointType, result.ioa);
        if (result.masterPointId > 0) {
            const int index = pointById.value(result.masterPointId, -1);
            return index >= 0 && sourceKey(points[index].pointType, points[index].ioa) == key
                ? index : -1;
        }
        // 历史事件没有主站 ID 时只允许唯一源地址兜底，歧义不能归到任意任务点。
        return ambiguousSources.contains(key) ? -1 : pointBySource.value(key, -1);
    };

    QVector<const MasterStationPointMatchResult *> latest(points.size(), nullptr);
    data.auditHeaders = {QStringLiteral("接收序号"), QStringLiteral("重试源序号"), QStringLiteral("任务范围"),
        QStringLiteral("主站点ID"), QStringLiteral("子信号ID"), QStringLiteral("IOA"), QStringLiteral("类型"),
        QStringLiteral("主站点名"), QStringLiteral("接收值"), QStringLiteral("转换值"), QStringLiteral("104品质"),
        QStringLiteral("IED"), QStringLiteral("Reference"), QStringLiteral("状态"), QStringLiteral("时标"), QStringLiteral("说明")};
    int outside = 0;
    for (const auto &result : results) {
        const int index = points.isEmpty() ? -1 : taskIndex(result);
        if (!points.isEmpty()) {
            if (index < 0) ++outside;
            else if (!latest[index] || result.sequence > latest[index]->sequence) latest[index] = &result;
        }
        data.auditRows.append({QString::number(result.sequence),
            result.retryOfSequence ? QString::number(result.retryOfSequence) : QString(),
            points.isEmpty() ? QStringLiteral("原运行记录") : index < 0 ? QStringLiteral("任务范围外") : QStringLiteral("任务内"),
            QString::number(result.masterPointId), QString::number(result.childMemberId), QString::number(result.ioa),
            pointTypeName(result.pointType), result.pointName, result.receivedValue, result.convertedValue,
            qualityText(result.quality), result.iedName, result.reference, result.status,
            localTime(result.timestamp, true), result.reason});
    }
    if (points.isEmpty()) {
        // 保留原无冻结点集运行的报告语义；新任务由 Store 强制保存完整冻结点集。
        for (const auto &result : results) appendRow(resultRow(result), result.pointType);
    } else {
        for (int i = 0; i < points.size(); ++i) {
            const auto &point = points[i];
            ReportRow row;
            if (latest[i]) row = resultRow(*latest[i]);
            else {
                row.status = QStringLiteral("NOT_RECEIVED");
                row.reason = QStringLiteral("本任务尚未收到该点的数据。");
                if (!point.diagnostic.isEmpty()) row.reason += QLatin1Char(' ') + point.diagnostic;
            }
            // 行身份与映射以冻结任务为准，事件仍完整保留其实际处理目标。
            row.name = point.pointName;
            row.ioa = int(point.ioa);
            row.type = pointTypeName(point.pointType);
            row.ied = point.iedName;
            row.ref = point.reference;
            appendRow(row, point.pointType);
        }
        data.contextNotes.append(QStringLiteral("统计范围为创建任务时冻结的 %1 个主站点，每点按最后一条处理记录计一次；完整接收/重试记录 %2 条，其中范围外 %3 条不计入任务分母。")
            .arg(points.size()).arg(results.size()).arg(outside));
    }
    data.total = data.rows.size();
    data.executed = data.pass + data.fail;
    data.unexecuted = data.total - data.executed;
    data.rate = data.executed > 0 ? 100.0 * data.pass / data.executed : 0.0;
    for (auto it = typeMap.begin(); it != typeMap.end(); ++it) {
        it.value().executed = it.value().pass + it.value().fail;
        it.value().unexecuted = it.value().total - it.value().executed;
        it.value().rate = it.value().executed > 0
            ? 100.0 * it.value().pass / it.value().executed : 0.0;
        data.typeStats.append(it.value());
    }
    data.lifecycleHeaders = {QStringLiteral("操作"), QStringLiteral("操作员"), QStringLiteral("关联接收序号"), QStringLiteral("时间"), QStringLiteral("说明")};
    for (const auto &event : events)
        data.lifecycleRows.append({event.action, event.operatorName, QString::number(event.sequence),
                                   localTime(event.timestamp, true), event.reason});
    return data;
}

}  // namespace PointMatchReport
