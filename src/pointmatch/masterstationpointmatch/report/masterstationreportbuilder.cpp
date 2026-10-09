#include "pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h"

#include "projectdata/pointtypes.h"

#include <QMap>

namespace PointMatchReport {

ReportData buildMasterStation(const ReportData &base,
                              const MasterStationPointMatchRunRecord &run,
                              const QVector<MasterStationPointMatchResult> &results)
{
    ReportData data = base;
    data.runState = run.state;
    data.runStartTime = run.startedAt.isValid()
        ? run.startedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString();
    data.runFinishTime = run.finishedAt.isValid()
        ? run.finishedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString();
    if (run.startedAt.isValid()) {
        const QDateTime end = run.finishedAt.isValid()
            ? run.finishedAt : QDateTime::currentDateTime();
        data.elapsed = QStringLiteral("%1s").arg(qMax<qint64>(0, run.startedAt.secsTo(end)));
    }

    QMap<int, ReportTypeStat> typeMap;
    for (int type : {PointType::YX, PointType::YC})
        typeMap[type].type = pointTypeName(type);

    for (const MasterStationPointMatchResult &result : results) {
        ReportRow row;
        row.status = result.status;
        row.name = result.pointName;
        row.ioa = static_cast<int>(result.ioa);
        row.ref = result.reference;
        row.type = pointTypeName(result.pointType);
        row.recv = result.receivedValue;
        row.converted = result.convertedValue;
        // 保留常用的小写 0x 前缀，仅将十六进制品质码转换为大写。
        row.quality = QStringLiteral("0x%1").arg(
            QString::number(result.quality, 16).rightJustified(2, QLatin1Char('0')).toUpper());
        row.ied = result.iedName;
        row.reason = result.reason;
        row.testTime = result.timestamp.isValid()
            ? result.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
            : QString();
        data.rows.append(row);

        ReportTypeStat &typeStat = typeMap[result.pointType];
        if (typeStat.type.isEmpty())
            typeStat.type = pointTypeName(result.pointType);
        ++typeStat.total;
        if (result.status == QLatin1String("UPDATED")) {
            ++data.pass;
            ++typeStat.pass;
        } else if (result.status == QLatin1String("PAUSED")) {
            ++data.paused;
        } else {
            ++data.fail;
            ++typeStat.fail;
        }
    }
    data.total = data.rows.size();
    data.executed = data.pass + data.fail;
    data.unexecuted = data.paused;
    data.rate = data.executed > 0 ? 100.0 * data.pass / data.executed : 0.0;
    for (auto it = typeMap.begin(); it != typeMap.end(); ++it) {
        it.value().executed = it.value().pass + it.value().fail;
        it.value().unexecuted = it.value().total - it.value().executed;
        it.value().rate = it.value().executed > 0
            ? 100.0 * it.value().pass / it.value().executed : 0.0;
        data.typeStats.append(it.value());
    }
    return data;
}

}  // namespace PointMatchReport
