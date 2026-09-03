#include "projectdata/pointtypes.h"
#include "backendverifier.h"

#include "projectdata/matching/powerdictmanager.h"
#include "projectdata/matching/powerpointenginepro.h"
#include "stationremotecheckpolicy.h"

#include <QSet>
#include <limits>

namespace {

/// 将现场常见 SOE 文本归一化为变位后的最终状态，避免“由合到分”同时命中合和分。
QString finalYxState(QString action)
{
    action.remove(QLatin1Char(' '));
    if (action.contains(QStringLiteral("由分到合"))
        || action.contains(QStringLiteral("分到合"))
        || action.contains(QStringLiteral("合闸")))
        return QStringLiteral("合");
    if (action.contains(QStringLiteral("由合到分"))
        || action.contains(QStringLiteral("合到分"))
        || action.contains(QStringLiteral("分闸")))
        return QStringLiteral("分");
    if (action.endsWith(QStringLiteral("合")))
        return QStringLiteral("合");
    if (action.endsWith(QStringLiteral("分")))
        return QStringLiteral("分");
    return {};
}

const PointMappingRecord *mappingForEvent(
    const MasterStationYxEvent &event,
    const QVector<PointMappingRecord> &mappings,
    QString *reason)
{
    const PointMappingRecord *found = nullptr;
    for (const auto &mapping : mappings) {
        if (mapping.rcdPointType != PointType::YX
            || StationRemoteCheckPolicy::protocolIoa(mapping) != static_cast<int>(event.ioa))
            continue;
        // 同一 RCD 遥信地址若关联不唯一，不猜测主站点名称。
        if (found) {
            if (reason) *reason = QStringLiteral("同一RCD遥信地址关联了多个点，无法确定主站点名称");
            return nullptr;
        }
        found = &mapping;
    }
    if (!found && reason)
        *reason = QStringLiteral("104遥信地址在RCD点位中不存在");
    else if (found->masterPointId <= 0 && reason)
        *reason = QStringLiteral("RCD点位尚未关联主站点表");
    else if (found->masterPointName.trimmed().isEmpty() && reason)
        *reason = QStringLiteral("关联的主站点表名称为空");
    return found;
}

} // namespace

QVector<BackendVerifyResult> BackendVerifier::verify(
    const QVector<MasterStationYxEvent> &masterEvents,
    const QVector<HistoryEvent> &backendEvents,
    const QVector<PointMappingRecord> &mappings,
    double nameThreshold, int timeWindowSec)
{
    PowerDictManager::instance().loadFromResources();
    PowerPointEnginePro::init();

    QVector<BackendVerifyResult> results;
    QSet<int> usedBackendRows;
    for (int masterIndex = 0; masterIndex < masterEvents.size(); ++masterIndex) {
        const auto &master = masterEvents.at(masterIndex);
        BackendVerifyResult result;
        result.masterEventIndex = masterIndex;
        result.ioa = static_cast<int>(master.ioa);
        result.sent = master.value ? QStringLiteral("合") : QStringLiteral("分");
        result.sourceTime = master.sourceTime;
        result.receivedTime = master.receivedTime.isValid()
            ? master.receivedTime : QDateTime::currentDateTime();
        const QDateTime compareTime = result.sourceTime.isValid()
            ? result.sourceTime : result.receivedTime;

        QString mappingReason;
        const PointMappingRecord *mapping = mappingForEvent(master, mappings, &mappingReason);
        if (!mapping || mapping->masterPointId <= 0
            || mapping->masterPointName.trimmed().isEmpty()) {
            result.status = QStringLiteral("UNMAPPED");
            result.note = mappingReason;
            results.append(result);
            continue;
        }
        result.mappingId = mapping->id;
        result.name = mapping->masterPointName.trimmed();

        int bestAnyState = -1;
        double bestAnyScore = -1.0;
        qint64 bestAnyDelta = std::numeric_limits<qint64>::max();

        for (int index = 0; index < backendEvents.size(); ++index) {
            if (usedBackendRows.contains(index))
                continue;
            const HistoryEvent &event = backendEvents.at(index);
            const qint64 delta = qAbs(compareTime.msecsTo(event.time));
            if (!event.time.isValid() || delta > qMax(1, timeWindowSec) * 1000LL)
                continue;
            const double score = PowerPointEnginePro::match(result.name, event.object);
            if (score < nameThreshold)
                continue;

            if (score > bestAnyScore || (qFuzzyCompare(score, bestAnyScore) && delta < bestAnyDelta)) {
                bestAnyState = index;
                bestAnyScore = score;
                bestAnyDelta = delta;
            }
        }

        // 主站点表名称是首要依据；同名候选再选时间最近者，不能为了得到 PASS
        // 而跳到名称更差的同状态记录。
        const int chosen = bestAnyState;
        if (chosen < 0) {
            result.status = QStringLiteral("NOT_FOUND");
            result.note = QStringLiteral("时间窗内未找到名称匹配的后台遥信");
            results.append(result);
            continue;
        }

        usedBackendRows.insert(chosen);
        result.backendEventIndex = chosen;
        const HistoryEvent &backend = backendEvents.at(chosen);
        result.backendTime = backend.time;
        result.backendStation = backend.station;
        result.backendBay = backend.bay;
        result.backendDevice = backend.device;
        result.backendObject = backend.object;
        result.backendAction = backend.action;
        if (finalYxState(backend.action) == result.sent && master.quality == 0) {
            result.status = QStringLiteral("PASS");
        } else {
            result.status = QStringLiteral("SUSPECT");
            result.note = master.quality == 0
                ? QStringLiteral("后台最终状态与模拟主站接收状态不一致")
                : QStringLiteral("模拟主站收到的遥信品质无效");
        }
        results.append(result);
    }
    return results;
}
