#include "projectdata/pointtypes.h"
#include "backendverifier.h"

#include "projectdata/matching/powerdictmanager.h"
#include "projectdata/matching/powerpointenginepro.h"
#include "stationremotecheckpolicy.h"

#include <QSet>
#include <QHash>
#include <QJsonArray>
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

QVector<BackendVerifyResult> BackendVerifier::verifySoe(
    const QVector<MasterStationYxEvent> &masterEvents,
    const QVector<HistoryEvent> &backendEvents,
    const BackendVerificationContext &context,
    double nameThreshold, int timeWindowSec, int toleranceMs)
{
    PowerDictManager::instance().loadFromResources();
    const auto nameScore=[](const QString &expected,const QString &actual) {
        const auto left=expected.trimmed(),right=actual.trimmed();
        return !left.isEmpty() && left==right ? 1.0 : qMin(0.999999,PowerPointEnginePro::match(left,right));
    };
    QVector<BackendVerifyResult> results;
    QHash<int, QSet<int>> used;
    QHash<QString, int> lastBackend;
    QHash<QString, QDateTime> lastSource;
    QHash<int, QSet<quint32>> observed;
    auto copyBackend = [](BackendVerifyResult &r, const HistoryEvent &b, int index) {
        r.backendEventIndex=index; r.backendTime=b.time; r.backendStation=b.station;
        r.backendBay=b.bay; r.backendDevice=b.device; r.backendObject=b.object; r.backendAction=b.action;
    };
    auto mapping = [&](quint32 ioa, QString *reason) {
        MasterStationYxEvent event; event.ioa=ioa;
        return mappingForEvent(event, context.mappings, reason);
    };
    for (int i=0; i<masterEvents.size(); ++i) {
        const auto &m=masterEvents[i]; BackendVerifyResult r;
        r.masterEventIndex=i; r.ioa=int(m.ioa); r.channel=m.channel; r.stage=m.stage;
        r.sent=m.value?QStringLiteral("合"):QStringLiteral("分");
        r.sourceTime=m.sourceTime; r.receivedTime=m.receivedTime;
        QStringList issues;
        const bool sourceValid=m.hasFullTimestamp && m.sourceTime.isValid() && (m.typeId==30 || m.typeId==31);
        r.timeQuality=sourceValid?QStringLiteral("CP56"):QStringLiteral("NO_SOURCE_TIME");
        if (!sourceValid) issues << QStringLiteral("缺少有效的完整 CP56 源端时标，接收时刻不能替代 SOE 时标");
        if(sourceValid && m.captureStartedAt.isValid()) {
            const qint64 allowance=qMax(qint64(0),context.basis.value("sourceTimeAllowanceMs").toInteger());
            if(m.sourceTime<m.captureStartedAt.addMSecs(-allowance)
                || !m.receivedTime.isValid() || m.sourceTime>m.receivedTime.addMSecs(allowance))
                issues << QStringLiteral("源端 SOE 时标超出本次采集/继验会话窗口，迟到旧事件不能作为新轮证据");
        }
        if (m.cause!=3) issues << QStringLiteral("非自发变位，不能作为 SOE 验收证据");
        if (m.quality!=0) issues << QStringLiteral("104 遥信品质无效");
        if (!context.channels.contains(m.channel) || !context.expectedIoas.contains(m.ioa)) {
            r.status=QStringLiteral("UNMAPPED"); r.note=QStringLiteral("事件不在冻结点集或参与通道内");
            results.append(r); continue;
        }
        observed[m.channel].insert(m.ioa);
        QString reason; const auto *point=mapping(m.ioa,&reason);
        if (!point || point->masterPointId<=0 || point->masterPointName.trimmed().isEmpty()) {
            r.status=QStringLiteral("UNMAPPED"); r.note=reason; results.append(r); continue;
        }
        r.mappingId=point->id; r.name=point->masterPointName.trimmed();
        for(quint32 other:context.expectedIoas) {
            if(other==m.ioa)continue;QString why;const auto *duplicate=mapping(other,&why);
            if(duplicate && qFuzzyCompare(nameScore(r.name,duplicate->masterPointName),1.0))
                {issues << QStringLiteral("冻结任务有多个同名点，后台对象无法唯一识别点身份");break;}
        }
        const QString key=QString::number(m.channel)+QLatin1Char('/')+QString::number(m.ioa);
        if (sourceValid && lastSource.contains(key) && m.sourceTime<lastSource.value(key))
            issues << QStringLiteral("同点源端 SOE 时标逆序");
        if (sourceValid) lastSource[key]=m.sourceTime;
        // 接收时刻仅用于查找可疑日志；完整源时标缺失时始终禁止 PASS。
        const auto compare=sourceValid?m.sourceTime:m.receivedTime;
        int chosen=-1; bool ambiguous=false; double best=-1; qint64 bestDelta=std::numeric_limits<qint64>::max();
        for (int j=0; j<backendEvents.size(); ++j) {
            const auto &b=backendEvents[j];
            if (used[m.channel].contains(j) || !compare.isValid() || !b.time.isValid()) continue;
            const qint64 delta=qAbs(compare.msecsTo(b.time));
            if (delta>qint64(timeWindowSec)*1000) continue;
            const double score=nameScore(r.name,b.object);
            if (score<nameThreshold) continue;
            if (score>best || (qFuzzyCompare(score,best) && delta<bestDelta)) {chosen=j;best=score;bestDelta=delta;ambiguous=false;}
            else if(qFuzzyCompare(score,best) && delta==bestDelta)ambiguous=true;
        }
        if (chosen<0) {
            r.status=issues.isEmpty()?QStringLiteral("NOT_FOUND"):QStringLiteral("SUSPECT");
            issues << QStringLiteral("匹配时间窗内未找到本条 SOE 对应后台记录");
        } else {
            if(ambiguous)issues << QStringLiteral("多条后台记录名称得分与时差相同，无法唯一对应本条 SOE");
            used[m.channel].insert(chosen); copyBackend(r,backendEvents[chosen],chosen);
            if (lastBackend.contains(key) && chosen<=lastBackend.value(key))
                issues << QStringLiteral("同点后台记录顺序与 104 SOE 顺序不一致");
            lastBackend[key]=chosen;
            if (sourceValid) {
                r.hasDelta=true; r.deltaMs=m.sourceTime.msecsTo(r.backendTime);
                if (qAbs(r.deltaMs)>toleranceMs) issues << QStringLiteral("SOE 时标超差：后台减源端 %1 ms，容差 %2 ms").arg(r.deltaMs).arg(toleranceMs);
            }
            if (finalYxState(r.backendAction)!=r.sent) issues << QStringLiteral("后台最终状态与 104 SOE 状态不一致");
            r.status=issues.isEmpty()?QStringLiteral("PASS"):QStringLiteral("SUSPECT");
        }
        r.note=issues.join(QStringLiteral("；")); results.append(r);
    }
    for (int channel:context.channels) {
        for (quint32 ioa:context.expectedIoas) {
            if (observed[channel].contains(ioa)) continue;
            BackendVerifyResult r; r.channel=channel; r.ioa=int(ioa); r.status=QStringLiteral("NOT_FOUND");
            r.timeQuality=QStringLiteral("NO_EVENT"); QString reason; const auto *point=mapping(ioa,&reason);
            if (point) {r.mappingId=point->id;r.name=point->masterPointName;}
            r.note=QStringLiteral("冻结任务点在本参与通道未收到 SOE 事件");
            if (!reason.isEmpty()) r.note+=QStringLiteral("；")+reason;
            results.append(r);
        }
        for(const auto &v:context.basis.value("points").toArray()) {
            const auto point=v.toObject();const quint32 ioa=quint32(point.value("ioa").toInteger());
            if(!context.expectedIoas.contains(ioa) || !point.value("composite").toObject().isEmpty())continue;
            const bool action=!point.value("inverted").toBool();bool sawAction=false,sawReset=false;
            for(const auto &event:masterEvents) {
                if(event.channel!=channel || event.ioa!=ioa || event.cause!=3)continue;
                if(!sawAction && event.value==action)sawAction=true;
                else if(sawAction && event.value!=action){sawReset=true;break;}
            }
            if(sawAction && sawReset)continue;
            BackendVerifyResult r;r.channel=channel;r.ioa=int(ioa);r.status=QStringLiteral("NOT_FOUND");
            r.timeQuality=QStringLiteral("INCOMPLETE_TRANSITIONS");QString reason;const auto *p=mapping(ioa,&reason);
            if(p){r.mappingId=p->id;r.name=p->masterPointName;}
            r.note=sawAction?QStringLiteral("缺少动作之后的复归 SOE，不能确认动作/复归完整性")
                            :QStringLiteral("缺少任务动作 SOE，不能确认动作/复归完整性");
            results.append(r);
        }
        // 只审计能对应冻结任务点名的未消费后台行；背景告警不计多报。
        for (int j=0; j<backendEvents.size(); ++j) {
            if (used[channel].contains(j)) continue;
            const auto &b=backendEvents[j]; const PointMappingRecord *chosen=nullptr; double best=-1;
            for (quint32 ioa:context.expectedIoas) {
                QString reason; const auto *point=mapping(ioa,&reason);
                if (!point || point->masterPointId<=0 || point->masterPointName.trimmed().isEmpty()) continue;
                const double score=nameScore(point->masterPointName,b.object);
                if (score>=nameThreshold && score>best) {chosen=point;best=score;}
            }
            if (!chosen) continue;
            BackendVerifyResult r; r.mappingId=chosen->id; r.ioa=StationRemoteCheckPolicy::protocolIoa(*chosen);
            r.name=chosen->masterPointName; r.channel=channel; r.status=QStringLiteral("EXTRA");
            r.timeQuality=QStringLiteral("BACKEND_ONLY"); copyBackend(r,b,j);
            r.note=QStringLiteral("本轮后台存在未与该通道任何 104 SOE 一对一对应的任务记录"); results.append(r);
        }
    }
    return results;
}
